"""Train and decode the composed-recipe model.

A phrase goes through the same small Transformer the token model uses; its pooled vector feeds five
closed heads (element, delivery, shape, form, support) plus a multi-label over the nine effect atoms.

Four choices carry that shape:

* **Closed heads.** Every label comes from `recipe_schema`, so a head cannot invent a delivery the
  parser rejects -- the failure mode is a refusal.
* **Atoms, not a sequence.** Two effects are a set (the C++ compares them as a multiset), so an order
  would teach the model to care about something the game throws away.
* **A support head, not a confidence threshold.** "make me a pizza" must be refused, and that is
  learned from generated nonsense rather than inferred from a distance.
* **Compound splitting on.** "fireknife" becomes "fire" + "knife".

`load_checkpoint` and `decode_row` are the two names `serve.py` imports; their signatures are the
contract.

Usage:
    python train_recipes.py
    python train_recipes.py --epochs 30 --out model_recipes.pt
"""

from __future__ import annotations

import argparse
import json
import random
from pathlib import Path

import torch
import torch.nn as nn
import torch.nn.functional as F

from recipe_schema import (
    ATOMS,
    DELIVERIES,
    EFFECT_TYPES,
    ELEMENTS,
    FORMS,
    SHAPES,
    SPACE,
    STATUS_TEMPLATES,
    assemble,
    canonical,
)
from train import Encoder, Vocab, normalise

HERE = Path(__file__).parent
NGRAM_BUCKETS = 2048  # must agree with train.py, which owns the trigram bank

# The words the game itself names, lowercased to match `normalise`: what an unspaced phrase is cut on.
SEGMENT_TERMS = tuple(
    sorted(
        {
            word.lower()
            for word in {
                *ELEMENTS,
                *DELIVERIES,
                *SHAPES,
                *(form for form in FORMS if form),
                *EFFECT_TYPES,
                *STATUS_TEMPLATES,
            }
        },
        key=len,
        reverse=True,
    )
)


def segment_known_words(text: str, known) -> str:
    """Space the ability words out of an unspaced phrase: `firefist` -> `fire fist`.

    `split_compound_words` needs every part to be a word the model already knows, so `firefist`
    stays one out-of-vocabulary token -- there is no `fist` in the vocabulary -- and the element
    head answers from trigram noise. The dimension words are known by construction, so they are
    what to cut on; whatever is left over is junk the encoder can ignore. Words the vocabulary
    already holds are left alone, which keeps ordinary sentences untouched.
    """
    pieces: list[str] = []
    for word in normalise(text):
        pieces.extend([word] if word in known else _cut_terms(word))
    return " ".join(pieces)


def _cut_terms(word: str) -> list[str]:
    """Longest term first, left to right, so `pointed` beats `point` and nothing is cut twice."""
    out: list[str] = []
    leftover = ""
    i = 0
    while i < len(word):
        term = next((candidate for candidate in SEGMENT_TERMS if word.startswith(candidate, i)), None)
        if term is None:
            leftover += word[i]
            i += 1
            continue
        if leftover:
            out.append(leftover)
            leftover = ""
        out.append(term)
        i += len(term)
    if leftover:
        out.append(leftover)
    return out

# ---------------------------------------------------------------- tensors


def read_jsonl(path: Path) -> list[dict]:
    # utf-8-sig: the recovered probe file has a BOM, and a BOM is a JSON error.
    with path.open("r", encoding="utf-8-sig") as handle:
        return [json.loads(line) for line in handle if line.strip()]


def load_probes(path: Path) -> list[dict]:
    """The captured probe file doubled every brace, so one layer is stripped. The file stays as
    recovered, so the tolerance lives here rather than in the record.
    """
    rows = []
    for line in Path(path).read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("{{") and line.endswith("}}"):
            line = line[1:-1]
        rows.append(json.loads(line))
    return rows


def build_vocab(rows: list[dict], max_len: int) -> Vocab:
    words: set[str] = set()
    for row in rows:
        words.update(normalise(row["text"]))
    return Vocab(words, max_len)


class Labels:
    """A batch of target indices, built once per batch from the rows."""

    def __init__(self, rows: list[dict], vocab: Vocab):
        count = len(rows)
        self.ids = torch.zeros(count, vocab.max_len, dtype=torch.long)
        self.support = torch.zeros(count, dtype=torch.long)
        self.element = torch.full((count,), -100, dtype=torch.long)
        self.delivery = torch.full((count,), -100, dtype=torch.long)
        self.shape = torch.full((count,), -100, dtype=torch.long)
        self.form = torch.full((count,), -100, dtype=torch.long)
        self.atoms = torch.zeros(count, len(ATOMS))

        for i, row in enumerate(rows):
            self.ids[i] = torch.tensor(vocab.encode(row["text"], split_compounds=True), dtype=torch.long)
            if not row["support"]:
                continue
            self.support[i] = 1
            self.element[i] = ELEMENTS.index(row["element"])
            self.delivery[i] = DELIVERIES.index(row["delivery"])
            self.shape[i] = SHAPES.index(row["shape"])
            self.form[i] = FORMS.index(row["form"])
            for atom in row["atoms"]:
                self.atoms[i, ATOMS.index(tuple(atom.split(":", 1)) if atom.startswith("STATUS:")
                                          else (atom, None))] = 1.0

    def to(self, device: str) -> "Labels":
        for name, value in list(vars(self).items()):
            setattr(self, name, value.to(device))
        return self


# ---------------------------------------------------------------- model


class RecipeModel(nn.Module):
    def __init__(self, vocab_size: int, max_len: int, d_model: int = 96, nhead: int = 4,
                 layers: int = 2, dim_feedforward: int = 192, dropout: float = 0.1):
        super().__init__()
        self.config = {
            "max_len": max_len,
            "d_model": d_model,
            "nhead": nhead,
            "layers": layers,
            "dim_feedforward": dim_feedforward,
            "dropout": dropout,
        }
        self.phrase = Encoder(vocab_size, max_len, d_model, nhead, layers, dim_feedforward, dropout)
        # One shared trunk, so every decision reads the same sentence summary.
        self.trunk = nn.Sequential(
            nn.Linear(d_model, d_model),
            nn.GELU(),
            nn.Dropout(dropout),
        )
        self.support_head = nn.Linear(d_model, 2)
        self.element_head = nn.Linear(d_model, len(ELEMENTS))
        self.delivery_head = nn.Linear(d_model, len(DELIVERIES))
        self.shape_head = nn.Linear(d_model, len(SHAPES))
        self.form_head = nn.Linear(d_model, len(FORMS))
        # The atom head reads the per-token states as well: "burns them" is Burn and "slows them" is
        # Slow, and a mean-pooled vector averages those together. Omitting it cost 0.32 on atoms.
        self.atom_trunk = nn.Sequential(
            nn.Linear(2 * d_model, d_model),
            nn.GELU(),
            nn.Dropout(dropout),
        )
        self.atom_head = nn.Linear(d_model, len(ATOMS))

    def forward(self, ids: torch.Tensor) -> dict[str, torch.Tensor]:
        pooled, tokens, pad_mask = self.phrase(ids, return_states=True)
        summary = self.trunk(pooled)
        # Masked max over the token states: the strongest cue word, which the mean average destroys.
        # Padding is excluded rather than merely discouraged.
        peak = tokens.masked_fill(pad_mask.unsqueeze(-1), -1e9).max(dim=1).values
        return {
            "support": self.support_head(summary),
            "element": self.element_head(summary),
            "delivery": self.delivery_head(summary),
            "shape": self.shape_head(summary),
            "form": self.form_head(summary),
            "atoms": self.atom_head(self.atom_trunk(torch.cat([summary, peak], dim=-1))),
        }


def compute_loss(logits: dict[str, torch.Tensor], labels: "Labels",
                 pos_weight: torch.Tensor | None = None) -> torch.Tensor:
    loss = F.cross_entropy(logits["support"], labels.support)
    # The closed heads are only asked about rows that name an ability: a refused row has nothing to
    # be right about, and training it there teaches the model to answer anyway.
    for name in ("element", "delivery", "shape", "form"):
        mask = labels.__dict__[name].ne(-100)
        if mask.any():
            loss = loss + F.cross_entropy(logits[name][mask], labels.__dict__[name][mask])
    # pos_weight matters because the atoms are unbalanced (Damage on 41% of rows, Visibility on 3%),
    # and an unweighted BCE minimises its loss by predicting the base rate, which reads as "no
    # effects" at the 0.5 cut `decode_row` uses.
    loss = loss + F.binary_cross_entropy_with_logits(logits["atoms"], labels.atoms,
                                                     pos_weight=pos_weight)
    return loss


@torch.no_grad()
def evaluate(model: RecipeModel, rows: list[dict], vocab: Vocab, device: str) -> dict:
    model.eval()
    labels = Labels(rows, vocab).to(device)
    logits = model(labels.ids)

    support_ok = logits["support"].argmax(-1).eq(labels.support).float().mean().item()

    positive = labels.support.eq(1)
    exact = 0.0
    if positive.any():
        element_ok = logits["element"].argmax(-1)[positive].eq(labels.element[positive])
        delivery_ok = logits["delivery"].argmax(-1)[positive].eq(labels.delivery[positive])
        shape_ok = logits["shape"].argmax(-1)[positive].eq(labels.shape[positive])
        form_ok = logits["form"].argmax(-1)[positive].eq(labels.form[positive])
        atoms_ok = logits["atoms"][positive].gt(0).eq(labels.atoms[positive].gt(0)).all(-1)
        per_head = {
            "element": element_ok.float().mean().item(),
            "delivery": delivery_ok.float().mean().item(),
            "shape": shape_ok.float().mean().item(),
            "form": form_ok.float().mean().item(),
            "atoms": atoms_ok.float().mean().item(),
        }
        exact = (element_ok & delivery_ok & shape_ok & form_ok & atoms_ok).float().mean().item()
    else:
        per_head = {}
    return {"support": support_ok, "exact": exact, **per_head}


# ---------------------------------------------------------------- inference contract


def load_checkpoint(path: str | Path, device: str = "cpu"):
    """`(model, vocab, space)` - the tuple `serve.py` unpacks."""
    payload = torch.load(Path(path), map_location=device, weights_only=False)
    config = payload["config"]
    vocab = Vocab(set(), config["max_len"])
    vocab.words = payload["vocab"]
    vocab.index = {word: i for i, word in enumerate(vocab.words)}
    vocab.ngram_base = len(vocab.words)
    vocab.size = vocab.ngram_base + NGRAM_BUCKETS

    model = RecipeModel(vocab.size, **config)
    model.load_state_dict(payload["state_dict"])
    model.eval()
    model.to(device)
    return model, vocab, SPACE


@torch.no_grad()
def decode_row(model: RecipeModel, vocab: Vocab, space, text: str, threshold: float = 0.5) -> dict:
    """A phrase in, `{"recipe", "confidence"}` out. The function `/rules_recipe` exposes.

    Refusal is a first-class answer: `recipe` is None below the support floor, when no atom clears it,
    or when assembly produced no effect at all.
    """
    device = next(model.parameters()).device
    text = segment_known_words(text, vocab.index)
    ids = torch.tensor([vocab.encode(text, split_compounds=True)], dtype=torch.long, device=device)
    logits = model(ids)

    support = float(F.softmax(logits["support"], -1)[0, 1])
    if support < threshold:
        return {"recipe": None, "confidence": round(support, 6)}

    atom_probs = torch.sigmoid(logits["atoms"][0])
    chosen = [(ATOMS[i], float(atom_probs[i])) for i in range(len(ATOMS)) if atom_probs[i] >= threshold]
    recipe = assemble(
        ELEMENTS[int(logits["element"][0].argmax())],
        DELIVERIES[int(logits["delivery"][0].argmax())],
        SHAPES[int(logits["shape"][0].argmax())],
        FORMS[int(logits["form"][0].argmax())],
        [atom for atom, _ in chosen],
    )
    if recipe is None:
        return {"recipe": None, "confidence": round(support, 6)}

    # The reported confidence is the weakest link, not the support: a phrase the gate accepts but
    # whose effect list is a coin flip is not a 0.99 answer.
    confidence = min(support, min(prob for _, prob in chosen))
    return {"recipe": recipe, "confidence": round(float(confidence), 6)}


def run_probes(model: RecipeModel, vocab: Vocab, probes_path: Path, threshold: float) -> int:
    """Replay the recorded answers and print every disagreement. Returns the exact-match count."""
    probes = load_probes(probes_path)
    matches = 0
    for row in probes:
        expected = row["response"]["recipe"]
        got = decode_row(model, vocab, SPACE, row["text"], threshold)["recipe"]
        if canonical(got) == canonical(expected):
            matches += 1
            continue
        print(f"  DIFF {row['text']!r}")
        print(f"       expected {canonical(expected)}")
        print(f"       got      {canonical(got)}")
    print(f"probes   : {matches}/{len(probes)} match the recorded P98 answers")
    return matches


# ---------------------------------------------------------------- training


def main() -> None:
    parser = argparse.ArgumentParser(description="Train the composed-recipe model.")
    parser.add_argument("--epochs", type=int, default=16)
    parser.add_argument("--batch", type=int, default=64)
    parser.add_argument("--lr", type=float, default=4e-4)
    parser.add_argument("--max-len", type=int, default=32)
    parser.add_argument("--d-model", type=int, default=96)
    parser.add_argument("--layers", type=int, default=2)
    parser.add_argument("--heads", type=int, default=4)
    parser.add_argument("--seed", type=int, default=20261201)
    parser.add_argument("--patience", type=int, default=100)
    parser.add_argument("--out", default=str(HERE / "model_recipes_p103.pt"))
    parser.add_argument("--probes", default="", help="Replay a recorded probe file after training")
    parser.add_argument("--eval-only", default="", help="Score a checkpoint instead of training")
    args = parser.parse_args()

    random.seed(args.seed)
    torch.manual_seed(args.seed)
    device = "cuda" if torch.cuda.is_available() else "cpu"

    if args.eval_only:
        model, vocab, _ = load_checkpoint(args.eval_only, device)
        if args.probes:
            run_probes(model, vocab, Path(args.probes), 0.5)
        return

    train_rows = read_jsonl(HERE / "recipe_train.jsonl")
    valid_rows = read_jsonl(HERE / "recipe_valid.jsonl")
    vocab = build_vocab(train_rows + valid_rows, args.max_len)

    print(f"device        : {device}")
    print(f"rows          : {len(train_rows)} train / {len(valid_rows)} valid")
    print(f"vocab         : {len(vocab.words)} words + {NGRAM_BUCKETS} trigram buckets")
    print(f"labels        : {len(ELEMENTS)} elements, {len(DELIVERIES)} deliveries, {len(SHAPES)} shapes, "
          f"{len(FORMS)} forms, {len(ATOMS)} atoms")

    model = RecipeModel(vocab.size, args.max_len, d_model=args.d_model, nhead=args.heads,
                        layers=args.layers).to(device)
    print(f"parameters    : {sum(p.numel() for p in model.parameters()):,}")

    optimiser = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=0.01)
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(optimiser, T_max=args.epochs)

    # One weight per atom from its own inverse frequency, capped so a 2% atom cannot dominate the
    # gradient on its own rows.
    atom_counts = torch.zeros(len(ATOMS))
    for row in train_rows:
        if not row["support"]:
            continue
        for atom in row["atoms"]:
            index = ATOMS.index(tuple(atom.split(":", 1)) if atom.startswith("STATUS:")
                                else (atom, None))
            atom_counts[index] += 1
    pos_weight = ((len(train_rows) - atom_counts) / atom_counts.clamp(min=1)).clamp(max=25.0).to(device)
    print("atom weights  : " + " ".join(
        f"{ATOMS[i][0]}{':' + ATOMS[i][1] if ATOMS[i][1] else ''}={pos_weight[i]:.1f}"
        for i in range(len(ATOMS))))

    history = []
    best = -1.0
    best_epoch = 0
    stale = 0

    for epoch in range(1, args.epochs + 1):
        model.train()
        order = list(range(len(train_rows)))
        random.shuffle(order)
        running = 0.0
        batches = 0

        for start in range(0, len(order), args.batch):
            chosen = [train_rows[i] for i in order[start:start + args.batch]]
            labels = Labels(chosen, vocab).to(device)
            optimiser.zero_grad()
            loss = compute_loss(model(labels.ids), labels, pos_weight)
            loss.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
            optimiser.step()
            running += float(loss.detach())
            batches += 1

        schedule.step()
        metrics = evaluate(model, valid_rows, vocab, device)
        history.append({"epoch": epoch, "loss": running / max(1, batches), **metrics})
        marker = ""
        # Exact recipe match is the metric that matters: four of five labels right is a wrong ability.
        score = metrics["exact"] + 0.001 * metrics["support"]
        if score > best:
            best, best_epoch, stale = score, epoch, 0
            torch.save({"state_dict": model.state_dict(), "vocab": vocab.words,
                        "config": model.config, "trained_at": {"epoch": epoch, **metrics}}, args.out)
            marker = "  <- saved"
        else:
            stale += 1

        print(f"epoch {epoch:>3}  loss {running / max(1, batches):.4f}  support {metrics['support']:.3f}  "
              f"exact {metrics['exact']:.3f}  el {metrics.get('element', 0):.3f}  "
              f"dl {metrics.get('delivery', 0):.3f}  sh {metrics.get('shape', 0):.3f}  "
              f"fm {metrics.get('form', 0):.3f}  at {metrics.get('atoms', 0):.3f}{marker}")

        if stale >= args.patience:
            print(f"no improvement for {args.patience} epochs, stopping at {epoch}")
            break

    (HERE / "train_recipes_history.json").write_text(json.dumps(history, indent=2), encoding="utf-8")
    print(f"\nbest epoch {best_epoch}, checkpoint -> {args.out}")

    if args.probes:
        model, vocab, _ = load_checkpoint(args.out, device)
        run_probes(model, vocab, Path(args.probes), 0.5)


if __name__ == "__main__":
    main()

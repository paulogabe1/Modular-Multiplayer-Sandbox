"""Measure the deterministic clause rule on the set the game actually ships.

On the live 3-token subset of `test.jsonl` (587 of 1,166 rows on corpus v2) this reports:

* the keyword baseline and the P38 checkpoint, for continuity with earlier numbers
* each rule alone: how many rows it fires on and how many of those it gets right, raw and on
  the rows whose text actually determines the label. Without the second figure a weak rule and
  a noisy corpus look identical
* the composed path twice: what `serve.py` returns, and what the game applies -- that plus the
  client's own keyword parser on any empty answer. `WishCraftPlayerController.cpp` runs that
  fourth layer, so it is shipped behaviour even though it lives outside this directory
* both composed figures again on the rows the shipped vocabulary can express at all. See
  `unshippable`; the full set is still reported so every P39/P40 number reproduces

Firing counts matter as much as accuracy: every row a rule answers is a row the model cannot
get wrong.

Run from this directory:
    ..\\..\\.venv\\Scripts\\python.exe measure_clauses.py
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from clauses import apply_clauses
from dataset_audit import BUCKETLESS_FAMILIES
from evaluate import (
    as_label,
    baseline_intent,
    model_intents,
    print_families,
    print_report,
    score,
)
from exclusion import apply_exclusion, exclusion_marker, mentioned
from train import load_checkpoint, read_jsonl

HERE = Path(__file__).parent

# Presence floor. P40 swept 0.80 -> 0.30 on the live subset: the decode is flat above 0.50 and
# only the invented-token count moves, so 0.50 is the knee (`Saved/sweep_floor.log`). Must stay
# equal to serve.py's INTENT_CONFIDENCE or the report describes a configuration nothing runs.
CONFIDENCE = 0.50

# Families `prepare()` has no branch for, imported rather than repeated so the measurement and
# the generator's pre-write gate cannot drift apart.
#
# On corpus v2 this is a canary, not a correction: `undetermined` should read 0 and the ceiling
# 1.000. A non-zero value means `generate_dataset.py` regressed and the answer key is broken --
# not the model. `only_suffix` is deliberately absent: `prepare()` narrows it to
# `mentioned_count=0` and rewrites its buckets to `default`, so its labels are honest.
UNEXPRESSED_BUCKET_FAMILIES = BUCKETLESS_FAMILIES

# Comparatives that must be absent from the shipped keyword lists. Contract owner:
# `Saved/check_keyword_parity.py`.
BANNED_ALIASES = {"faster", "quick", "quicker", "rapid", "slow", "slower"}

PROBES = [
    "shorter cooldowns and heavier fireballs",
    "stronger and faster fireballs",
    "make the fireball strong and fast",
    "punchy but slow fireballs",
    "more duration and more multiplier",
    "quicker cooldowns and a bigger multiplier",
    "give the speed boost quicker cooldowns and a bigger multiplier",
    # Shapes only reachable after the -ies plural, the `longer cooldowns` reading and the
    # parameter-phrase naming collision were fixed. Each was silent before P30.
    "maximum projectile speed and longer cooldowns fireballs",
    "much longer and the longest cooldowns invisibilities",
    "the longest cooldowns and maximum speed speed boosts",
    "less of a boost and briefer speed boosts",
    "shoot with the maximum damage",
    "give me all abilities but the fireball",
    "without the invisibility",
    "without breaking the game",
]


def keyed(intent: dict | None):
    """An intent reduced to a comparable identity, or None."""
    if intent is None:
        return None
    return frozenset(
        (entry["name"], tuple(sorted(entry["params"].items()))) for entry in intent["tokens"]
    )


def hit(intent: dict | None, row: dict) -> bool:
    return intent is not None and keyed(intent) == keyed({"tokens": row["tokens"]})


def _norm(text: str) -> str:
    return " ".join(text.lower().split())


def build_ambiguity() -> dict[str, set]:
    """Surface forms the corpus itself maps to more than one label.

    A sentence that carries two different answers does not determine its answer, so no rule and
    no model can be scored fairly on it. Two generator defects produce them:

    1. The families in `UNEXPRESSED_BUCKET_FAMILIES`. Four are the exclusion families, which build
       their sentence from the EXCLUDED tokens' words while `prepare()` falls through to
       `sample(rng, mentioned_count=rng.choice([0, 1]))` -- one time in two that pins a random
       bucket on a token and prints no word that expresses it. Same words, two answers.
    2. `generate_dataset.py:659` emits the frame `make the {p} on {word} lower` for both `lower`
       and `much_lower`, so six test rows spell the same request with two different labels.

    `generate_dataset.py`'s own doctrine is that a label the sentence does not express is
    unlearnable noise. The corpus is frozen for comparability, so these are measured, not removed.
    """
    seen: dict[str, set] = {}
    for split in ("train", "valid", "test"):
        path = HERE / f"{split}.jsonl"
        if not path.exists():
            continue
        for row in read_jsonl(path):
            seen.setdefault(_norm(row["text"]), set()).add(keyed({"tokens": row["tokens"]}))
    return {text: keys for text, keys in seen.items() if len(keys) > 1}


def undetermined(row: dict, ambiguous: dict[str, set]) -> str:
    """Why this row's label cannot be read off its text, or "" when it can."""
    asserts_a_bucket = any(
        bucket != "default"
        for entry in row["tokens"]
        for bucket in entry["params"].values()
    )
    if asserts_a_bucket and row.get("family", "") in UNEXPRESSED_BUCKET_FAMILIES:
        return "label not in text"
    if len(ambiguous.get(_norm(row["text"]), ())) > 1:
        return "same words, two labels"
    return ""


def unshippable(row: dict, catalogue: dict, names: list[str]) -> list[str]:
    """Catalogue tokens this row's sentence names that the shipped set cannot resolve.

    A row survives the live filter when its LABEL names only live tokens, but that says nothing
    about its sentence: the exclusion families draw excluded names from the full candidate pool,
    so a row can render "without lightning and shield" for a label that is all three live tokens.
    `apply_exclusion` finds nothing to subtract, returns None, the model abstains, and the empty
    token set is scored as three misses.

    The test has to be narrow. Flagging every row that merely NAMES a planned token caught all
    153 live exclusion rows -- naming one in the excluded position is harmless, because the
    shipped candidate set never carried it. The artefact is only a sentence whose exclusion has
    nothing live to work with.
    """
    text = row["text"]
    if exclusion_marker(text) is None:
        return []
    named = mentioned(text, catalogue)
    return sorted(named) if not named & set(names) else []


def served_catalogue(full: dict, names: list[str]) -> dict:
    """The catalogue the game actually sends: the live tokens with their full keyword lists.

    `catalogue_live.json` is NOT that file. It still holds the 5/5/6 keyword lists P40 replaced
    in the DataAsset -- no `nuke`, no `vanish`, no `ghost`, no `turbo` -- and scoring against it
    invalidated every figure in this report once. The client sends the DataAsset and
    `serve.build_catalogue` lets the request override. The symptom that found it: the game
    resolved `nuke stealth sprint` to Fireball + Invisibility while a probe built from that file
    returned Invisibility only.

    `Saved/check_keyword_parity.py` owns the keyword contract and pins it against the DataAsset;
    the banned set is repeated here only to build a measuring stick, never to serve anything.
    """
    return {
        **full,
        "tokens": [
            {
                **token,
                "keywords": [
                    word for word in token.get("keywords") or []
                    if word.lower() not in BANNED_ALIASES
                ],
            }
            for token in full["tokens"]
            if token["name"] in names
        ],
    }


def determinate_reading(
    name: str, rows: list[dict], intents: list[dict], ambiguous: dict[str, set]
) -> None:
    """Accuracy over the rows whose text actually determines the label.

    On corpus v1 the ceiling was 0.858 because 76 of the 537 live rows carried a label the
    sentence could not express. Corpus v2 fixed the generator, so this now equals the headline --
    which is why it stays: if the two ever diverge, the answer key has regressed (see
    `dataset_audit.py`) and no model or rule change should be spent until `undetermined` is back
    at zero.
    """
    kept = [
        (intent, row)
        for intent, row in zip(intents, rows)
        if not undetermined(row, ambiguous)
    ]
    right = sum(1 for intent, row in kept if hit(intent, row))
    print(
        f"  {name:9s} text determines the label: {right}/{len(kept)}"
        f"  ({right / max(1, len(kept)):.3f})"
    )


def render(intent: dict | None) -> str:
    if intent is None:
        return "(none)"
    return ", ".join(
        f"{entry['name']}[" + " ".join(f"{p}={b}" for p, b in entry["params"].items()) + "]"
        for entry in intent["tokens"]
    )


def misses(name: str, intents: list, rows: list, ambiguous: dict[str, set]) -> None:
    """Every row a rule answered wrongly: the only rows that can be fixed by changing it."""
    noise = 0
    for intent, row in zip(intents, rows):
        if intent is None or hit(intent, row):
            continue
        family = row.get("family", "?")
        reason = undetermined(row, ambiguous)
        if reason:
            noise += 1
            family = f"{family}  [{reason}]"
        print(f"    MISS [{name}] {row['text']}   ({family})")
        print(f"         got  {render(intent)}")
        print(f"         want {render({'tokens': row['tokens']})}")
    if noise:
        print(
            f"    {noise} of these carry a label the sentence does not determine -- "
            "no rule change can fix them"
        )


def audit(name: str, intents: list, rows: list, ambiguous: dict[str, set]) -> None:
    fired = [(intent, row) for intent, row in zip(intents, rows) if intent is not None]
    right = sum(1 for intent, row in fired if hit(intent, row))
    share = f"{right / len(fired):.3f}" if fired else "n/a"
    print(f"{name:28s} fired {len(fired):4d} rows, right on {right:4d}  ({share})")

    # Judged on determinable rows only: a row whose text does not determine its label is wrong
    # for the rule by construction, which hides the difference between a bad rule and a bad corpus.
    determinate = [(intent, row) for intent, row in fired if not undetermined(row, ambiguous)]
    if len(determinate) != len(fired):
        right_d = sum(1 for intent, row in determinate if hit(intent, row))
        print(
            f"    text determines the label: {right_d}/{len(determinate)}"
            f"  ({right_d / len(determinate):.3f})"
        )

    families: dict[str, list[int]] = {}
    for intent, row in fired:
        bucket = families.setdefault(row.get("family", "?"), [0, 0])
        bucket[0] += 1
        bucket[1] += 1 if hit(intent, row) else 0
    for family, (count, good) in sorted(families.items(), key=lambda item: -item[1][0]):
        print(f"    {family:28s} {good:3d}/{count:3d}")


def diagnose_shipped(
    rows: list[dict], intents: list[dict], catalogue: dict, ambiguous: dict[str, set]
) -> None:
    """Split the shipped path's wrong rows by what is actually wrong.

    `intent exact` is one number covering two failures with different fixes: a wrong TOKEN SET
    (presence / detection) and the right set with a wrong BUCKET (level / direction). Undetermined
    rows are labelled inline and totalled apart, so a corpus defect is never counted as a path bug.
    """
    set_wrong: list[tuple[dict, dict]] = []
    bucket_wrong: list[tuple[dict, dict]] = []
    for row, intent in zip(rows, intents):
        truth_names, truth_buckets = as_label({"tokens": row["tokens"]}, catalogue)
        pred_names, pred_buckets = as_label(intent, catalogue)
        if truth_names != pred_names:
            set_wrong.append((row, intent))
        elif any(
            pred_buckets.get(key, "default") != value
            for key, value in truth_buckets.items()
        ):
            bucket_wrong.append((row, intent))

    total_wrong = len(set_wrong) + len(bucket_wrong)
    print("\nshipped misses, split by what is actually wrong")
    print(f"  wrong token set          : {len(set_wrong):3d}  (presence / detection)")
    print(f"  right set, wrong bucket  : {len(bucket_wrong):3d}  (level / direction)")
    print(f"  total                    : {total_wrong:3d} of {len(rows)}")

    # ---- wrong token set
    if set_wrong:
        by_family: dict[str, list[int]] = {}
        noise = 0
        for row, intent in set_wrong:
            truth = {entry["name"] for entry in row["tokens"]}
            predicted = {entry["name"] for entry in intent["tokens"]}
            missing = sorted(truth - predicted)
            spurious = sorted(predicted - truth)
            reason = undetermined(row, ambiguous)
            noise += 1 if reason else 0
            label = row.get("family", "?") + (f"  [{reason}]" if reason else "")
            bucket = by_family.setdefault(label, [0, 0, 0])
            bucket[0] += 1
            bucket[1] += len(missing)
            bucket[2] += len(spurious)
            print(f"    SET  {row['text']}")
            print(f"         ({label})  missing {missing}  spurious {spurious}")
        print("\n  wrong token set, by family (rows / abilities missed / abilities invented):")
        for label, (count, missed, invented) in sorted(
            by_family.items(), key=lambda item: -item[1][0]
        ):
            print(f"    {label:52s} {count:3d}   {missed:3d} / {invented:3d}")
        if noise:
            print(
                f"    {noise} of these carry a label the sentence does not determine -- "
                "no path change can fix them"
            )

    # ---- right set, wrong buckets
    if bucket_wrong:
        tally: dict[tuple[str, str, str, str], int] = {}
        by_family = {}
        noise = 0
        for row, intent in bucket_wrong:
            _, truth_buckets = as_label({"tokens": row["tokens"]}, catalogue)
            _, pred_buckets = as_label(intent, catalogue)
            reason = undetermined(row, ambiguous)
            noise += 1 if reason else 0
            label = row.get("family", "?") + (f"  [{reason}]" if reason else "")
            by_family[label] = by_family.get(label, 0) + 1
            diffs = []
            for (name, param), truth in truth_buckets.items():
                predicted = pred_buckets.get((name, param), "default")
                if predicted != truth:
                    diffs.append(f"{name}.{param} {truth} -> {predicted}")
                    key = (name, param, truth, predicted)
                    tally[key] = tally.get(key, 0) + 1
            print(f"    BKT  {row['text']}")
            print(f"         ({label})  " + "; ".join(diffs))
        print("\n  wrong buckets, by (ability, parameter, truth -> predicted):")
        for (name, param, truth, predicted), count in sorted(
            tally.items(), key=lambda item: -item[1]
        ):
            print(f"    {name:<14}{param:<18}{truth:>10} -> {predicted:<10} x{count}")
        print("\n  wrong buckets, by family:")
        for label, count in sorted(by_family.items(), key=lambda item: -item[1]):
            print(f"    {label:52s} {count:3d}")
        if noise:
            print(
                f"    {noise} of these carry a label the sentence does not determine -- "
                "no path change can fix them"
            )


def fallback_gain(
    rows: list[dict], intents: list[dict], catalogue: dict, base: dict
) -> None:
    """What the keyword parser would add if the composed path used it as a last resort.

    The shipped path ends at the model: when exclusion, clauses and the model all decline, the row
    produces an empty intent and the client applies nothing -- even though the keyword parser
    already in the client (`URuleParserLibrary::ParseRuleText`) is exact on rows whose label is
    just correctly-named abilities with no parameters, which is precisely the shape a confident
    model declines.

    Exact rather than estimated: a fallback can only change rows the path returned EMPTY, and
    cannot unseat a row any earlier layer answered.
    """
    declined = 0
    gain = 0
    harm = 0
    won: dict[str, int] = {}
    for row, intent in zip(rows, intents):
        if intent["tokens"]:
            continue
        declined += 1
        before = hit(intent, row)
        after = hit(baseline_intent(row["text"], catalogue), row)
        if after and not before:
            gain += 1
            family = row.get("family", "?")
            won[family] = won.get(family, 0) + 1
        elif before and not after:
            harm += 1

    projected = base["intent_exact"] + (gain - harm) / max(1, len(rows))
    print("\nkeyword parser as last resort (only on rows the path declined)")
    print(f"  declined rows            : {declined}")
    print(f"  parser exactly right     : {gain}   (would become correct)")
    print(f"  parser would break       : {harm}   (declined rows already correct)")
    print(f"  intent exact now         : {base['intent_exact']:.3f}")
    print(f"  intent exact projected   : {projected:.3f}  ({projected - base['intent_exact']:+.3f})")
    for family, count in sorted(won.items(), key=lambda item: -item[1]):
        print(f"    {family:28s} +{count}")


def apply_client_fallback(
    rows: list[dict], intents: list[dict], catalogue: dict
) -> list[dict]:
    """The fourth answering layer, which does not live in this service.

    `WishCraftPlayerController.cpp` treats an empty `tokens` array as "the model abstained" and
    re-answers with `URuleParserLibrary::ParseRuleText` -- also when the service is unreachable.
    So the game is `exclusion -> clauses -> model -> keywords`, and a measurement that stops at
    the model describes the HTTP service rather than the game a player touches.

    `evaluate.baseline_intent` is the port of that same parser, so substituting it measures the
    shipped behaviour instead of approximating it. A row the service answered passes through
    untouched: the client only falls back on an empty list.
    """
    out = []
    for row, intent in zip(rows, intents):
        if intent["tokens"]:
            out.append(intent)
            continue
        keyword = baseline_intent(row["text"], catalogue)
        out.append(keyword if keyword["tokens"] else intent)
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description="Measure the composed serve.py path.")
    parser.add_argument(
        "--checkpoint",
        default=str(HERE / "model.pt"),
        help=(
            "Checkpoint to measure. The default is the one the game loads; point this at a "
            "candidate (model_p44.pt) to score a retrain on the same exam without replacing "
            "what serve.py ships."
        ),
    )
    args = parser.parse_args()

    live = json.loads((HERE / "catalogue_live.json").read_text())
    full = json.loads((HERE / "catalogue.json").read_text())
    names = [token["name"] for token in live["tokens"]]

    rows_all = read_jsonl(HERE / "test.jsonl")
    rows = [row for row in rows_all if all(entry["name"] in names for entry in row["tokens"])]
    ambiguous = build_ambiguity()
    reasons: dict[str, int] = {}
    for row in rows:
        why = undetermined(row, ambiguous)
        if why:
            reasons[why] = reasons.get(why, 0) + 1
    undetermined_rows = sum(reasons.values())
    print("live candidates :", ", ".join(names))
    print("test rows       :", f"{len(rows)} of {len(rows_all)} kept")
    print("undetermined    :", f"{undetermined_rows} rows whose text does not determine its label")
    for why, count in sorted(reasons.items(), key=lambda item: -item[1]):
        print(f"                  {count:4d}  {why}")
    print(
        "ceiling         :",
        f"{(len(rows) - undetermined_rows) / len(rows):.3f} intent exact is the most this split"
        " can score, by any system",
    )

    model, vocab = load_checkpoint(args.checkpoint)
    baseline = score(rows, [baseline_intent(row["text"], live) for row in rows], live)
    neural_intents = model_intents(model, vocab, live, names, rows, CONFIDENCE)
    neural = score(rows, neural_intents, live)

    exclusion_intents = [apply_exclusion(row["text"], full, names) for row in rows]
    clause_intents = [apply_clauses(row["text"], full, names) for row in rows]

    overlap = sum(
        1 for left, right in zip(exclusion_intents, clause_intents)
        if left is not None and right is not None
    )
    print("overlap         :", overlap, "rows fired by both rules (should be 0)")

    shipped_intents = [
        exclusion if exclusion is not None
        else clause if clause is not None
        else neural_intent
        for exclusion, clause, neural_intent in zip(exclusion_intents, clause_intents, neural_intents)
    ]

    print()
    audit("exclusion rule", exclusion_intents, rows, ambiguous)
    audit("clause rule", clause_intents, rows, ambiguous)
    # Both rules get a miss list; at 794 accuracy the exclusion rule is the weaker of the two, and
    # an unprinted miss is an unfixable miss.
    misses("exclusion", exclusion_intents, rows, ambiguous)
    misses("clause", clause_intents, rows, ambiguous)
    print()

    print_report("live 3-token -- keyword baseline", baseline)
    print_report("live 3-token -- intent model", neural)
    shipped = score(rows, shipped_intents, live)
    print_report("live 3-token -- service (exclusion + clauses + model)", shipped)
    diagnose_shipped(rows, shipped_intents, live, ambiguous)
    fallback_gain(rows, shipped_intents, live, shipped)

    # What the player actually gets. Reported separately because the two answer different questions:
    # the service figure is what a change to this directory can move.
    game_intents = apply_client_fallback(rows, shipped_intents, live)
    game = score(rows, game_intents, live)
    print()
    print_report("live 3-token -- as played (service, then client keyword fallback)", game)
    determinate_reading("service", rows, shipped_intents, ambiguous)
    determinate_reading("as played", rows, game_intents, ambiguous)

    # These sentences were generated by frames naming six tokens, so a few ask for an ability the
    # game does not carry. Scored as its own subset rather than dropped, so P39/P40 still reproduce.
    blocked = [(index, missing) for index, missing in (
        (index, unshippable(row, full, names)) for index, row in enumerate(rows)
    ) if missing]
    keep = [index for index in range(len(rows)) if index not in {i for i, _ in blocked}]
    print()
    print(
        f"live 3-token, expressible only -- {len(keep)} of {len(rows)} rows"
    )
    print(
        f"  {len(blocked)} rows name an ability the shipped set does not carry, so no answer"
        " from this directory can be right:"
    )
    by_family: dict[str, int] = {}
    for index, missing in blocked:
        key = f"{rows[index].get('family', '?')} names {', '.join(missing)}"
        by_family[key] = by_family.get(key, 0) + 1
    for key, count in sorted(by_family.items()):
        print(f"    {count:3d}  {key}")
    expressible_rows = [rows[index] for index in keep]
    for label, intents in (
        ("service (exclusion + clauses + model)", shipped_intents),
        ("as played (service, then client keyword fallback)", game_intents),
    ):
        subset = [intents[index] for index in keep]
        print_report(
            f"live 3-token expressible -- {label}", score(expressible_rows, subset, live)
        )

    # ---- the vocabulary the client actually sends --------------------------
    # Everything above scores against `catalogue_live.json`, whose thin keyword lists predate
    # `nuke`/`vanish`/`ghost`/`turbo`, so it understates the game. This pass uses the vocabulary the
    # client actually sends and is the block to quote.
    served = served_catalogue(full, names)
    served_neural_intents = model_intents(model, vocab, served, names, rows, CONFIDENCE)
    served_exclusion = [apply_exclusion(row["text"], served, names) for row in rows]
    served_clause = [apply_clauses(row["text"], served, names) for row in rows]
    served_shipped_intents = [
        exclusion if exclusion is not None
        else clause if clause is not None
        else neural_intent
        for exclusion, clause, neural_intent
        in zip(served_exclusion, served_clause, served_neural_intents)
    ]
    served_game_intents = apply_client_fallback(rows, served_shipped_intents, served)
    print()
    print("served vocabulary -- catalogue.json keywords minus the banned comparatives, which is")
    print("what the client sends and therefore what a player is actually scored against")
    audit("served exclusion rule", served_exclusion, rows, ambiguous)
    audit("served clause rule", served_clause, rows, ambiguous)
    print_report(
        "served -- keyword baseline",
        score(rows, [baseline_intent(row["text"], served) for row in rows], served),
    )
    print_report("served -- intent model", score(rows, served_neural_intents, served))
    print_report(
        "served -- service (exclusion + clauses + model)",
        score(rows, served_shipped_intents, served),
    )
    print_report(
        "served -- as played (service, then client keyword fallback)",
        score(rows, served_game_intents, served),
    )
    # Residual on the vocabulary that ships: the rows actually still wrong in the game.
    diagnose_shipped(rows, served_shipped_intents, served, ambiguous)
    print_report(
        "served expressible -- as played",
        score(expressible_rows, [served_game_intents[index] for index in keep], served),
    )
    # `print_families` names its score arguments "kw exact" and "mdl ...", so the header says what
    # stands in each slot rather than leaving a 0.000 to be puzzled over.
    print_families(
        "live 3-token (kw exact = model alone; mdl * = as played)",
        neural,
        game,
    )

    print()
    print("probes (rule intents only):")
    for phrase in PROBES:
        exclusion = apply_exclusion(phrase, full, names)
        clause = apply_clauses(phrase, full, names)
        if exclusion is not None:
            label = "exclusion"
            intent = exclusion
        elif clause is not None:
            label = "clauses"
            intent = clause
        else:
            label = "model (not shown)"
            intent = None
        if intent is None:
            print(f"  {phrase:62s} -> {label}")
            continue
        rendered = ", ".join(
            f"{entry['name']}[" + " ".join(f"{p}={b}" for p, b in entry["params"].items()) + "]"
            for entry in intent["tokens"]
        )
        print(f"  {phrase:62s} -> {label}: {rendered}")


if __name__ == "__main__":
    main()

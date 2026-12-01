"""Generate the composed-recipe corpus from the authored lexicon.

The rule the whole file follows: **the label is chosen first and the sentence is written from it.**
Nothing parses a sentence to discover its meaning, because a generator that guesses would teach the
model its own parser's mistakes.

Two things a word-substitution corpus would miss: a name is enough ("fire knife" carries no damage
word and is still a damage ability, because the noun is an offensive object), and unspaced compounds
are emitted beside spaced ones because players type both.

An atom is in `atoms` only when the sentence says so or when its noun implies it. A corpus that leaks
labels teaches the model to answer abilities nobody asked for.

Usage:
    python generate_recipes.py
    python generate_recipes.py --positives 30000 --seed 7
"""

from __future__ import annotations

import argparse
import json
import random
from pathlib import Path

from recipe_schema import ATOM_KEYS, ELEMENT_STATUS, ELEMENTS, SHAPES

HERE = Path(__file__).parent
LEXICON = HERE / "recipe_vocab.json"

# Nouns the game's own phrase book dresses in the pointed form ("fireblast" -> Pointed).
POINTED_EXTRA = {"blast", "blasts"}

# Adjectives that name the form on their own. Before this list the corpus had no "pointed" at all, so
# "pointed fireball" was refused on the live service.
FORM_ADJECTIVES = ["pointed", "pointy", "spiked", "spiky", "barbed", "bladed", "jagged", "sharpened"]

# Words in the ORB shape list whose answer is already SINGLE, so the bare-pair block may label them
# SINGLE without contradicting the shape head ("ball" is the word the element asymmetry showed up on).
BARE_PAIR_SHAPED_SINGLE = {"ball", "balls"}

# One natural reading per atom; the bare lexicon words below add the telegraphic register.
CLAUSES = {
    "DAMAGE": [
        "deals damage", "does damage", "hits hard", "wounds them", "hurts them",
        "damages them", "strikes them", "does a lot of damage",
    ],
    "IMPULSE": [
        "knocks them back", "pushes them away", "sends them flying", "blasts them back",
        "shoves them", "repels them", "is concussive",
    ],
    "ABSORB": [
        "shields me", "gives me a shield", "protects me", "absorbs damage", "guards me",
        "wards me", "wraps me in a barrier",
    ],
    "SPEED_CHANGE": [
        "makes me faster", "speeds me up", "gives me haste", "is a speed boost",
        "makes me quicker", "boosts my speed",
    ],
    "VISIBILITY": [
        "makes me invisible", "turns me invisible", "hides me", "gives me stealth",
        "makes me unseen", "cloaks me",
    ],
    "STATUS:Burn": [
        "burns them", "sets them on fire", "ignites them", "sears them", "leaves them burning",
        "scorches them",
    ],
    "STATUS:Slow": [
        "slows them", "slows them down", "chills them", "snairs them", "leaves them sluggish",
        "hampers them",
    ],
    "STATUS:Wet": [
        "soaks them", "drenches them", "gets them wet", "splashes them", "leaves them soaked",
        "waterlogs them",
    ],
    "STATUS:Poison": [
        "poisons them", "deals poison", "gives them venom", "is toxic", "corrodes them",
        "blights them",
    ],
}

# The telegraphic register: what a player types when they are not writing a sentence.
BARE = {
    "IMPULSE": ["knockback", "push"],
    "ABSORB": ["shield", "barrier"],
    "SPEED_CHANGE": ["haste", "speed"],
    "VISIBILITY": ["invisible", "stealth"],
    "STATUS:Burn": ["burn"],
    "STATUS:Slow": ["slow"],
    "STATUS:Wet": ["wet"],
    "STATUS:Poison": ["poison"],
}

FILLER_NEGATIVE = [
    "the quick brown fox", "please and thank you", "i am tired", "open the door",
    "what does this do", "hello there friend", "run the tests", "read the log",
    "check the settings", "play some music", "make me a sandwich", "turn up the volume",
    "show me the score", "start the game", "pause it", "save the game",
]


class Lexicon:
    def __init__(self, path: Path):
        self.data = json.loads(path.read_text(encoding="utf-8"))

    def elements(self, element: str) -> list[str]:
        return list(self.data["elements"].get(element, []))

    def shape_words(self, shape: str) -> list[str]:
        return list(self.data["shapes"].get(shape, []))

    def atom_words(self, key: str) -> list[str]:
        return list(self.data["atoms"].get(key, []))

    @property
    def form_nouns(self) -> list[str]:
        return list(self.data["forms"]["Pointed"])

    @property
    def neutral_nouns(self) -> list[str]:
        return list(self.data["nouns"]["neutral"])

    @property
    def shield_nouns(self) -> list[str]:
        return list(self.data["nouns"]["shield"])

    @property
    def refusals(self) -> list[str]:
        return list(self.data["refusals"])


def weighted(options: list[tuple[str, float]], rng: random.Random) -> str:
    """One value from a weight table. Used where a coin flip would silently skew the distribution."""
    roll = rng.random() * sum(weight for _, weight in options)
    for value, weight in options:
        roll -= weight
        if roll <= 0:
            return value
    return options[-1][0]


_CURSOR: dict[str, int] = {}


def next_word(key: str, words: list[str]) -> str:
    """Cycle a word list instead of sampling it.

    Sampling left authored words unseen (8 of 14 absorb words, 11 of 21 damage words), so a player
    typing one of the rest got a confident wrong answer on a word the lexicon always knew.
    """
    index = _CURSOR.get(key, 0)
    _CURSOR[key] = index + 1
    return words[index % len(words)]


def offensive_atoms(element: str, rng: random.Random) -> list[str]:
    """A castable atom list for one element, balanced across the nine atoms.

    The primary atom is drawn from a weight table rather than always DAMAGE, so no atom exists only as a
    side slot. A second effect is added just under half the time and is never a second status.
    """
    status = ELEMENT_STATUS.get(element)
    primaries: list[tuple[str, float]] = [("DAMAGE", 0.52), ("IMPULSE", 0.14), ("STATUS:Poison", 0.12)]
    if status:
        primaries.append((f"STATUS:{status}", 0.22))
    atoms = [weighted(primaries, rng)]

    if rng.random() < 0.42:
        pool = [atom for atom in ("DAMAGE", "IMPULSE") if atom != atoms[0]]
        if not atoms[0].startswith("STATUS:"):
            pool.append("STATUS:Poison")
            if status:
                pool.append(f"STATUS:{status}")
        atoms.append(rng.choice(pool))
    return atoms


def cue_pool(lexicon: "Lexicon", atom: str) -> list[tuple[str, bool]]:
    """Every authored way to say one atom, paired with whether it reads as a clause.

    CLAUSES holds continuations ("burns them") and the lexicon holds what a player types ("slay",
    "soggy"); the table alone left half the lexicon out of training.
    """
    clausal = [(phrase, True) for phrase in CLAUSES.get(atom, [])]
    loose = [(word, False) for word in lexicon.atom_words(atom) + BARE.get(atom, [])]
    return clausal + loose


def compose(element_word: str, shape_word: str | None, noun: str,
            required_cues: list[tuple[str, bool]], optional_cues: list[tuple[str, bool]],
            rng: random.Random, keep: tuple[str, ...] = ()) -> str:
    """One sentence built from the label's own parts, never around them.

    Every non-DAMAGE atom needs its own cue present in the sentence: requiring one cue in total let a
    row carry a Burn label with no burn word, which taught Burn on the element word alone. DAMAGE is the
    one atom allowed to go unspoken, because the offensive noun implies it.
    """
    core = [part for part in (element_word, shape_word, noun) if part]
    head = " ".join(core)
    required = " and ".join(text for text, _ in required_cues)
    everything = " and ".join(text for text, _ in required_cues + optional_cues)

    # A bare cue is a word, not a phrase, so it can only sit at the end of the sentence:
    # "ward of snow that barrier" reads as a bug.
    telegraphic = any(not clausal for _, clausal in required_cues)

    options = [head, f"a {head}"]
    if everything:
        options.append(f"{head} {everything}")
        if not telegraphic:
            options += [f"{head} that {everything}", f"{head} which {everything}"]
    if required and required != everything:
        if not telegraphic:
            options.append(f"{head} that {required}")
        options.append(f"{head} {required}")
    if element_word and noun:
        glued = head.replace(f"{element_word} {noun}", f"{element_word}{noun}", 1)
        options.append(glued + (f" {everything}" if everything else ""))
    if element_word and noun and not shape_word:
        base = f"{noun} of {element_word}"
        options.append(base + (f" that {everything}" if everything else ""))
    if shape_word and element_word:
        # The order a player types when not writing a sentence: "cone fire burn", "orb ice".
        options.append(f"{shape_word} {element_word}" + (f" {everything}" if everything else ""))
        options.append(f"{shape_word} {element_word} {noun}" + (f" {everything}" if everything else ""))
        # And the element-led order: "ice orb" is said far more often than "orb ice".
        options.append(f"{element_word} {shape_word}" + (f" {everything}" if everything else ""))
        options.append(f"{element_word} {shape_word} {noun}" + (f" {everything}" if everything else ""))

    # Every option must carry each required cue; `or options` only covers the degenerate case where
    # the head itself already contains it.
    if required_cues:
        options = [option for option in options
                   if all(text in option for text, _ in required_cues)] or options

    # A word the label depends on must survive the rewrite: the shape-led options drop the noun that
    # names the form, which taught "ice cone" (a sentence naming no form) to answer Pointed.
    if keep:
        options = [option for option in options if all(word in option for word in keep)] or options

    return " ".join(rng.choice(options).split())


def make_positive(lexicon: Lexicon, rng: random.Random) -> dict:
    element = rng.choice(ELEMENTS)
    shape = "SINGLE"
    shape_word = None
    adjective = None

    # Self-buffs are the one family with no noun and no element: "haste", "turn invisible". The game
    # has phrase-book rows for both, so the service still has to compose phrasings the book omits.
    if rng.random() < 0.24:
        atom = rng.choice(["SPEED_CHANGE", "VISIBILITY"])
        # Bare terms ("invisible") and verb phrases ("hide me") take different lead-ins.
        words = lexicon.atom_words(atom) + BARE[atom]
        single = [word for word in words if " " not in word]
        phrases = [word for word in words if " " in word]
        if single and (not phrases or rng.random() < 0.85):
            word = next_word(f"single:{atom}", single)
            leads = ["", "", "", "", "give me ", "i want ", "i need ", "cast ", "use ",
                     "activate ", "a bit of ", "some ", "can i get ", "quick ", "just ",
                     "please give me "]
        else:
            word = next_word(f"phrase:{atom}", phrases)
            leads = ["", "", "", "", "please ", "just ", "quick ", "go "]
        tail = rng.choice(["", "", "", "", "", " now", " please", " right now"])
        text = f"{rng.choice(leads)}{word}{tail}"
        return {
            "text": " ".join(text.split()),
            "support": 1,
            "element": "NONE",
            "delivery": "SELF",
            # Deterministic: the sentence names no area, so nothing is learned from a coin flip here.
            "shape": "SINGLE",
            "form": None,
            "atoms": [atom],
        }

    shieldy = rng.random() < 0.18

    if shieldy:
        # A shield phrase is self-delivered and absorbs; it names no offensive noun, so no DAMAGE.
        noun = next_word("shield-noun", lexicon.shield_nouns)
        delivery = "SELF"
        atoms = ["ABSORB"]
        form = None
        # The phrase book's shield rows are all Shape=Orb, so a coin flip here would make the shape head
        # unlearnable for the whole self-delivery family.
        shape = "ORB"
    else:
        delivery = "PROJECTILE"
        atoms = offensive_atoms(element, rng)
        # Label first, sentence second. Deriving the label from the noun pushed Pointed to 60% of
        # projectile rows, and that prior was strong enough for the form head to answer Pointed on a
        # sentence naming no form at all.
        form = "Pointed" if rng.random() < 0.45 else None
        adjective = None
        if form:
            # Two ways to name it: a form noun ("fire knife") or an adjective carrying it ("pointed
            # fireball"). The adjective takes a neutral noun so it is the only thing naming the form.
            if rng.random() < 0.4:
                adjective = next_word("form-adjective", FORM_ADJECTIVES)
                noun = next_word("neutral-noun", lexicon.neutral_nouns)
            else:
                noun = next_word("form-noun", lexicon.form_nouns)
        else:
            # No form means no word for one: a neutral noun, never an adjective. The exception is the
            # two nouns the phrase book already dresses pointed ("fireblast").
            noun = next_word("neutral-noun", lexicon.neutral_nouns)
            if noun in POINTED_EXTRA:
                form = "Pointed"
        # A shape the sentence never names is a shape the model cannot learn: only widen it when a shape
        # word will appear, and never beside an adjective ("cone pointed fire ball" is not a sentence).
        if rng.random() < 0.35 and not adjective:
            shape = rng.choice(["CONE", "ORB"])
            shape_word = next_word(f"shape:{shape}", lexicon.shape_words(shape))

    # One cue per atom; DAMAGE's may be dropped because the offensive noun already implies it.
    pools = {key: cue_pool(lexicon, key) for key in ATOM_KEYS}
    required_cues: list[tuple[str, bool]] = []
    optional_cues: list[tuple[str, bool]] = []
    for atom in atoms:
        if atom == "DAMAGE":
            if rng.random() < 0.4:
                optional_cues.append(next_word("cue:DAMAGE", pools[atom]))
            continue
        required_cues.append(next_word(f"cue:{atom}", pools[atom]))

    element_words = lexicon.elements(element)
    element_word = next_word(f"element:{element}", element_words) if element_words else ""
    # The adjective rides in front of the element ("pointed fire ball"), so the glued option below still
    # carries it; with no element word it rides on the noun instead.
    if adjective:
        if element_word:
            element_word = f"{adjective} {element_word}"
        else:
            noun = f"{adjective} {noun}"
    # A form noun needs keeping: the shape-led options drop the noun that names the form.
    keep = (noun,) if form and not adjective else ()
    text = compose(element_word, shape_word, noun, required_cues, optional_cues, rng, keep=keep)
    if not text:
        text = noun

    return {
        "text": text,
        "support": 1,
        "element": element,
        "delivery": delivery,
        "shape": shape,
        "form": form,
        "atoms": atoms,
    }


def bare_pair_nouns(lexicon: Lexicon) -> list[str]:
    """The neutral nouns a bare `{element} {noun}` row may carry, with one fixed label each.

    Multi-word nouns, `POINTED_EXTRA` nouns and ORB/CONE shape words are left out: a fixed label would
    contradict what the corpus already teaches. `BARE_PAIR_SHAPED_SINGLE` is the exception.
    """
    shaped = set(lexicon.shape_words("CONE")) | set(lexicon.shape_words("ORB"))
    nouns: list[str] = []
    for noun in lexicon.neutral_nouns:
        if noun in nouns or " " in noun or noun in POINTED_EXTRA:
            continue
        if noun in shaped and noun not in BARE_PAIR_SHAPED_SINGLE:
            continue
        nouns.append(noun)
    return nouns


def make_bare_pairs(lexicon: Lexicon) -> list[dict]:
    """Every element word against every eligible neutral noun, with ONE label for the whole family.

    A bare phrase names a shape and a damage ability and nothing else, so the label cannot depend on the
    element. It did: `ice ball` was refused while `water ball` scored 0.980, because the atoms head moved
    with the element. These rows are deterministic and written before the sampled positives, so the
    canonical reading wins the de-duplication.
    """
    rows: list[dict] = []
    nouns = bare_pair_nouns(lexicon)
    for element in ELEMENTS:
        for element_word in lexicon.elements(element):
            for noun in nouns:
                if element_word == noun:
                    continue
                rows.append({
                    "text": f"{element_word} {noun}",
                    "support": 1,
                    "element": element,
                    "delivery": "PROJECTILE",
                    "shape": "SINGLE",
                    "form": None,
                    "atoms": ["DAMAGE"],
                })
    return rows


def make_negative(lexicon: Lexicon, rng: random.Random) -> dict:
    """A phrase that names no ability. Support 0 with every other field empty."""
    style = rng.random()
    word = rng.choice(lexicon.refusals)
    if style < 0.55:
        # A lead/tail cross-product keeps roughly four thousand distinct refusals from 65 words.
        lead = rng.choice(["", "", "", "can you ", "please ", "just ", "i want to ", "i want a ",
                           "give me a ", "make me a ", "turn on the ", "turn off the ", "let me ",
                           "i need ", "somebody ", "quick ", "go "])
        tail = rng.choice(["", "", "", " please", " now", " for me", " right now", " thanks",
                           " again"])
        text = f"{lead}{word}{tail}"
    elif style < 0.8:
        text = rng.choice(FILLER_NEGATIVE)
    else:
        text = f"{word} the {rng.choice(lexicon.refusals)}"
    return {
        "text": " ".join(text.split()),
        "support": 0,
        "element": None,
        "delivery": None,
        "shape": None,
        "form": None,
        "atoms": [],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate the composed-recipe corpus.")
    parser.add_argument("--positives", type=int, default=14000)
    parser.add_argument("--negatives", type=int, default=4500)
    parser.add_argument("--seed", type=int, default=20261201)
    parser.add_argument("--valid-every", type=int, default=20, help="1 row in N goes to valid")
    args = parser.parse_args()

    lexicon = Lexicon(LEXICON)
    rng = random.Random(args.seed)
    bare_pairs = make_bare_pairs(lexicon)
    rows = list(bare_pairs)
    rows += [make_positive(lexicon, rng) for _ in range(args.positives)]
    rows += [make_negative(lexicon, rng) for _ in range(args.negatives)]
    rng.shuffle(rows)

    # De-duplicate on the sentence so the same line cannot appear in both splits.
    seen: set[str] = set()
    unique = []
    for row in rows:
        if row["text"] in seen:
            continue
        seen.add(row["text"])
        unique.append(row)

    train_rows = [row for i, row in enumerate(unique) if i % args.valid_every != 0]
    valid_rows = [row for i, row in enumerate(unique) if i % args.valid_every == 0]

    for name, split in (("recipe_train.jsonl", train_rows), ("recipe_valid.jsonl", valid_rows)):
        with (HERE / name).open("w", encoding="utf-8") as handle:
            for row in split:
                handle.write(json.dumps(row, sort_keys=True) + "\n")

    label_counts: dict[str, int] = {}
    for row in unique:
        if not row["support"]:
            label_counts["<refused>"] = label_counts.get("<refused>", 0) + 1
            continue
        for atom in row["atoms"]:
            label_counts[atom] = label_counts.get(atom, 0) + 1

    print(f"rows     : {len(unique)} unique ({len(train_rows)} train / {len(valid_rows)} valid)")
    bare_texts = {row["text"] for row in bare_pairs}
    print(f"bare     : {len(bare_pairs)} generated, {sum(1 for r in unique if r['text'] in bare_texts)} survived "
          f"de-duplication ({len(bare_pair_nouns(lexicon))} nouns x element words)")
    print("labels   : " + ", ".join(f"{key}={value}" for key, value in sorted(label_counts.items())))
    words = sorted({word for row in unique for word in row["text"].split()})
    print(f"words    : {len(words)} distinct surface forms")
    print(f"lexicon  : {sum(len(v) for v in lexicon.data['elements'].values())} element words, "
          f"{len(lexicon.form_nouns)} form nouns, {len(lexicon.neutral_nouns)} neutral nouns")
    missing = [key for key in ATOM_KEYS if key not in label_counts]
    if missing:
        print(f"WARNING  : atoms never generated: {', '.join(missing)}")


if __name__ == "__main__":
    main()

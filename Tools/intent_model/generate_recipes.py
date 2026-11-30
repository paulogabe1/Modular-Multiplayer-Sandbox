"""Generate the composed-recipe corpus from the authored lexicon.

The rule the whole file follows: **the label is chosen first and the sentence is written from it.**
Nothing here parses a sentence to discover what it means, because a generator that guesses would
teach the model its own parser's mistakes. Each row is written as

    {"text": "...", "support": 1, "element": "FIRE", "delivery": "PROJECTILE",
     "shape": "SINGLE", "form": "Pointed", "atoms": ["DAMAGE"]}

Two things this corpus has to teach that a naive word-substitution corpus does not:

1. **A name is enough.** "fire knife" carries no damage word and is still a damage ability, because
   the noun is an offensive object. That is the row P98 got wrong on "fireknife" before the compound
   splitter existed, so an offensive noun implies DAMAGE here instead of relying on the word.
2. **Unspaced compounds.** Every noun is emitted both spaced and glued ("fire knife" / "fireknife"),
   because players type both and the game's normaliser only cuts on non-alphanumerics.

A row s label and its sentence are built together, so an atom is only in `atoms` when the sentence
says so *or* when the sentence's noun implies it. Nothing else may add an atom: a corpus that leaks
labels teaches the model to answer abilities nobody asked for.

Usage:
    python generate_recipes.py                 # ~14k positive + 2k negative rows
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

# Nouns the game's own phrase book dresses in the pointed form: "fireblast" -> Form="Pointed". Spelled
# out rather than folded into the lexicon so the reason is visible.
POINTED_EXTRA = {"blast", "blasts"}

# Adjectives that name the form on their own: "pointed fireball" is the same request as "fire knife", and
# the form head has to have seen the word to answer it. Before this list the corpus contained "spiked"
# only by accident, as a trigram neighbour of "spike", and no "pointed" at all - which is why
# "pointed fireball" came back refused on the live service.
FORM_ADJECTIVES = ["pointed", "pointy", "spiked", "spiky", "barbed", "bladed", "jagged", "sharpened"]

# The words whose shape answer is already SINGLE today even though they also sit in the ORB shape list,
# so the block below may label them SINGLE without contradicting the shape head: "ball" is the ordinary
# single projectile in the game's own phrase book, and it is the word the element asymmetry showed up on
# ("water ball" answered, "ice ball" refused).
BARE_PAIR_SHAPED_SINGLE = {"ball", "balls"}

# One natural reading per atom. Bare lexicon words are used as well, so the corpus carries both a
# grammatical and a telegraphic register ("deals damage" and "cone fire damage burn").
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
    """Cycle through a word list instead of sampling it.

    Sampling leaves words the model has never seen: the first pass used 8 of the 14 authored absorb
    words and 11 of 21 damage words, so a player typing one of the rest got a confident wrong answer
    on a word the lexicon had always known about. Cycling costs nothing and guarantees every authored
    word reaches the corpus at least once per lap.
    """
    index = _CURSOR.get(key, 0)
    _CURSOR[key] = index + 1
    return words[index % len(words)]


def offensive_atoms(element: str, rng: random.Random) -> list[str]:
    """A castable atom list for one element, balanced across the nine atoms.

    The first version always seeded DAMAGE and could only reach IMPULSE and Poison through a 12%
    side slot, which left those two atoms with 240 rows against DAMAGE's ten thousand - too few to
    learn, and exactly the words a player types most ("knockback", "poison"). Here the *primary*
    atom is itself drawn from a weight table, so every atom is somebody's whole answer.

    A second effect is added just under half the time, and never as a second status: the ruleset
    carries one status per element and the phrase book never asks for two.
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
    """Every authored way to say one atom, paired with whether it reads as a 3rd-person clause.

    The CLAUSES table and the authored lexicon are different vocabularies: the table holds what a
    sentence continues with ("burns them"), the lexicon holds what a player types ("slay", "soggy",
    "protect me"). Using only the table left half the lexicon invisible to training - 11 of the 21
    authored damage words never appeared in the corpus at all, so a player typing one of them got a
    confident wrong answer on a word the project had always known about.
    """
    clausal = [(phrase, True) for phrase in CLAUSES.get(atom, [])]
    loose = [(word, False) for word in lexicon.atom_words(atom) + BARE.get(atom, [])]
    return clausal + loose


def compose(element_word: str, shape_word: str | None, noun: str,
            required_cues: list[tuple[str, bool]], optional_cues: list[tuple[str, bool]],
            rng: random.Random, keep: tuple[str, ...] = ()) -> str:
    """One sentence built from the label's own parts, never around them.

    The first version chose among templates, and most templates dropped the clause - so five rows in
    eight carried a status label with no word for it, and the probe replay showed exactly what that
    teaches: `fire knife` came back with Burn because the only available cue was the element word.

    Two earlier attempts at a fix were both wrong, and both were wrong in the same way, so the rule is
    written out here plainly: **every non-DAMAGE atom needs its own cue in the sentence.** Requiring
    only one cue in total still let `storm of solar that does damage` carry a Burn label, and still
    let `hydro wide rays wet` carry Impulse. Required cues must therefore all appear, together.

    DAMAGE is the one atom allowed to go unspoken, because the offensive noun already implies it -
    that is the "fire knife" case the whole corpus exists to teach.
    """
    core = [part for part in (element_word, shape_word, noun) if part]
    head = " ".join(core)
    required = " and ".join(text for text, _ in required_cues)
    everything = " and ".join(text for text, _ in required_cues + optional_cues)

    # A bare cue is a telegraphic word, not a verb phrase, so it can only sit at the end of the
    # sentence: "ward of snow barrier" reads as shorthand, "ward of snow that barrier" reads as a
    # bug. Only clause cues - the ones with a space in them - may follow "that"/"which".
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
        # The order a player types when they are not writing a sentence: "cone fire burn", "orb ice".
        # Every other option is noun-led, so the shape head had only ever seen the shape word in the
        # middle of a phrase and missed it when it led one.
        options.append(f"{shape_word} {element_word}" + (f" {everything}" if everything else ""))
        options.append(f"{shape_word} {element_word} {noun}" + (f" {everything}" if everything else ""))
        # The other order, which the first version never wrote: a player says "ice orb" far more often
        # than "orb ice", and with only the shape-led order in training both phrases were answered as
        # if the model had never seen the words - "ice orb" came back refused on the adjective model.
        options.append(f"{element_word} {shape_word}" + (f" {everything}" if everything else ""))
        options.append(f"{element_word} {shape_word} {noun}" + (f" {everything}" if everything else ""))

    # A required cue that no option carries cannot be represented, so it is never generated silently
    # without it: the filter drops every option that lacks one, and `or options` only covers the
    # degenerate case where the head itself already contains the cue.
    if required_cues:
        options = [option for option in options
                   if all(text in option for text, _ in required_cues)] or options

    # A word the label depends on must survive the rewrite. The bare shape-led options below drop the
    # noun, so a "ice cone knife" row (Form Pointed, named by the noun) could be rendered as "ice cone"
    # - which taught the model to answer "ice cone", a sentence that names no form, with Pointed.
    if keep:
        options = [option for option in options if all(word in option for word in keep)] or options

    return " ".join(rng.choice(options).split())


def make_positive(lexicon: Lexicon, rng: random.Random) -> dict:
    element = rng.choice(ELEMENTS)
    shape = "SINGLE"
    shape_word = None
    adjective = None

    # Self-buffs are the one family with no noun and no element: "haste", "turn invisible". The
    # ruleset carries both as phrase-book rows, so the service has to compose them for phrasings the
    # book does not list, and that means they need rows of their own rather than a share of the
    # damage rows.
    if rng.random() < 0.24:
        atom = rng.choice(["SPEED_CHANGE", "VISIBILITY"])
        # The atom lists mix bare terms ("invisible", "haste") with verb phrases ("hide me",
        # "cloaks me"). Each register takes its own lead-ins - "let me be hide me" is what happens
        # when a phrase is spliced where a word belongs - which also keeps the combinatoric pool big
        # enough that de-duplication cannot starve this family.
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
        # Deterministic: the game's own phrase-book shield rows are all Shape=Orb, so a coin flip here
        # would make the shape head unlearnable for the whole self-delivery family.
        shape = "ORB"
    else:
        delivery = "PROJECTILE"
        atoms = offensive_atoms(element, rng)
        # Label first, sentence second - the rule the whole file follows. Picking the noun first and
        # deriving the label from it let the adjective rows push Pointed to 60% of every projectile
        # row, and that prior is strong enough for the form head to answer "Pointed" on a sentence
        # that names no form at all: "fireball" came back pointed on the first adjective retrain.
        form = "Pointed" if rng.random() < 0.45 else None
        adjective = None
        if form:
            # Two ways to name it. A form noun ("fire knife") or an adjective carrying the form on
            # its own ("pointed fireball"), which is the phrasing the service was refusing. The
            # adjective takes a neutral noun so the adjective is the only thing naming the form:
            # "pointed knife" would teach nothing that "fire knife" does not already teach.
            if rng.random() < 0.4:
                adjective = next_word("form-adjective", FORM_ADJECTIVES)
                noun = next_word("neutral-noun", lexicon.neutral_nouns)
            else:
                noun = next_word("form-noun", lexicon.form_nouns)
        else:
            # No form means no word for one: a neutral noun and never an adjective, or the label
            # would contradict the sentence it was written into. The exception is the two nouns the
            # game's own phrase book already dresses in the pointed form ("fireblast" -> Form
            # Pointed), so a blast is never the ordinary look even though it reads as a neutral noun.
            noun = next_word("neutral-noun", lexicon.neutral_nouns)
            if noun in POINTED_EXTRA:
                form = "Pointed"
        # A shape the sentence never names is a shape the model cannot learn. Only widen the shape
        # when a shape word is actually going to appear, and never beside an adjective, because
        # "cone pointed fire ball" is not a sentence a player types.
        if rng.random() < 0.35 and not adjective:
            shape = rng.choice(["CONE", "ORB"])
            shape_word = next_word(f"shape:{shape}", lexicon.shape_words(shape))

    # One cue per atom, and DAMAGE is the only atom whose cue may be dropped: the offensive noun
    # already implies it, which is the "fire knife" behaviour the corpus exists to teach.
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
    # The adjective rides in front of the element, so the sentence reads "pointed fire ball" and the
    # glued option below turns it into "pointed fireball". With no element word it rides on the noun,
    # because a form label on a sentence that never says it is a label the corpus invented.
    if adjective:
        if element_word:
            element_word = f"{adjective} {element_word}"
        else:
            noun = f"{adjective} {noun}"
    # Adjective rows need no guard: the adjective sits inside the element word, so every option carries
    # it. A form noun does, because the bare shape-led options drop the noun that names the form.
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
    """The neutral nouns a bare `{element} {noun}` row may carry, one fixed label each.

    Four words are left out because a fixed label would contradict what the corpus already teaches:
    a multi-word noun never forms a two-word phrase, a `POINTED_EXTRA` noun ("blast") is dressed in the
    pointed form by the game's own phrase book, and an ORB/CONE shape word is already labelled by its
    shape wherever it appears - labelling "orb" SINGLE here would make the shape head answer two ways
    for one word. `BARE_PAIR_SHAPED_SINGLE` is the documented exception.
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

    A bare phrase names a shape and a damage ability and nothing else, so the label cannot depend on
    which element was swapped in. It did: on the live service `water ball` and `fire ball` answered but
    `ice ball` was refused, because the atoms head scored DAMAGE at 0.465 for ICE against the 0.5 floor
    while WATER reached 0.980. The element head was right in all three cases - only the effect list moved
    with the element, which is exactly the inconsistency a player reads as a bug.

    So these rows are generated deterministically (no rng, no clauses, spaced only: the encoder splits
    compounds, so "iceball" encodes to the same tokens as "ice ball") and are written BEFORE the sampled
    positives, so the canonical reading wins the sentence de-duplication instead of losing to a random
    sampled label.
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
        # Same de-duplication arithmetic as the self-buff family: a lead/tail cross-product keeps
        # roughly four thousand distinct refusals from sixty-five words instead of a few hundred.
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

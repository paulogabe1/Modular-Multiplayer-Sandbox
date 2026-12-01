"""The label space a composed recipe is drawn from.

Every closed set is read from `recipe_labels.json`, which the game writes itself from `DA_Ruleset >
Export Wire Labels`. Form names are `DA_RecipeCosmetics.DeliveryForms` row names, matched exactly.
Each head classifies to an INDEX, so the game's list may only EXTEND `_TRAINED`: shrinking or
reordering relabels the weights silently. Effect order is for readability only -- the C++ compares
effect lists as a multiset.
"""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

# ---------------------------------------------------------------- closed sets

LABELS_PATH = Path(__file__).with_name("recipe_labels.json")

# What the deployed checkpoint was trained on. Labels may be appended, never reordered.
_TRAINED = {
    "elements": ("NONE", "FIRE", "WATER", "ICE"),
    "deliveries": ("PROJECTILE", "SELF"),
    "shapes": ("SINGLE", "CONE", "ORB"),
    "effects": ("DAMAGE", "STATUS", "ABSORB", "SPEED_CHANGE", "IMPULSE", "VISIBILITY"),
    "forms": ("Pointed",),
}


def _read_labels() -> dict:
    """The game's own label set; empty until it has been exported once."""
    if not LABELS_PATH.exists():
        return {}
    return json.loads(LABELS_PATH.read_text(encoding="utf-8"))


_GAME = _read_labels()


def _labels(key: str) -> list[str]:
    """One category's labels, refused when the game's list no longer starts with the trained values."""
    trained = _TRAINED[key]
    found = tuple(_GAME.get(key) or ())
    if not found:
        return list(trained)
    if found[: len(trained)] != trained:
        raise RuntimeError(
            f"{LABELS_PATH.name}: {key} is {list(found)}, which does not start with the {len(trained)} "
            f"values the deployed checkpoint was trained on {list(trained)}. Appending a value is safe; "
            f"shrinking or reordering relabels the weights without an error. Retrain before adopting it."
        )
    return list(found)


ELEMENTS = _labels("elements")
DELIVERIES = _labels("deliveries")
SHAPES = _labels("shapes")
EFFECT_TYPES = _labels("effects")
# None is the ordinary look; a name here is a row on DA_RecipeCosmetics.DeliveryForms.
FORMS = [None, *_labels("forms")]

# Baked into the deployed weights: compare as a set against DA_Ruleset.Statuses, never replace.
STATUS_TEMPLATES = ["Burn", "Slow", "Wet", "Poison"]
if _GAME.get("statuses"):
    _from_game = set(_GAME["statuses"])
    _not_in_game = set(STATUS_TEMPLATES) - _from_game
    _not_in_file = _from_game - set(STATUS_TEMPLATES)
    if _not_in_game or _not_in_file:
        raise RuntimeError(
            f"{LABELS_PATH.name}: status templates disagree with DA_Ruleset.Statuses. "
            f"Listed here but not in the game: {sorted(_not_in_game)}. "
            f"In the game but not here: {sorted(_not_in_file)}."
        )

# One addressable unit of behaviour: an effect, plus the template a status names.
DAMAGE_ATOM = ("DAMAGE", None)
ATOMS = [
    DAMAGE_ATOM,
    ("IMPULSE", None),
    ("ABSORB", None),
    ("SPEED_CHANGE", None),
    ("VISIBILITY", None),
    ("STATUS", "Burn"),
    ("STATUS", "Slow"),
    ("STATUS", "Wet"),
    ("STATUS", "Poison"),
]

ATOM_KEYS = [f"STATUS:{template}" if effect == "STATUS" else effect for effect, template in ATOMS]

# Which status an element reaches for. Generator-only: the model learns the association from the corpus.
ELEMENT_STATUS = {"FIRE": "Burn", "WATER": "Wet", "ICE": "Slow", "NONE": None}


def key_of(atom: tuple[str, str | None] | str) -> str:
    """`("STATUS", "Burn")` and `"STATUS:Burn"` both name the same atom."""
    if isinstance(atom, str):
        return atom
    effect, template = atom
    return f"STATUS:{template}" if effect == "STATUS" else effect


# ---------------------------------------------------------------- the space


@dataclass(frozen=True)
class RecipeSpace:
    """Everything needed to turn head indices back into a recipe object.

    `bundles` is the prediction-group order; `/health` reports its length, the one place a caller can
    see that the head layout changed.
    """

    elements: tuple[str, ...] = tuple(ELEMENTS)
    deliveries: tuple[str, ...] = tuple(DELIVERIES)
    shapes: tuple[str, ...] = tuple(SHAPES)
    forms: tuple = tuple(FORMS)
    atoms: tuple = tuple(ATOMS)

    @property
    def atom_keys(self) -> list[str]:
        return [key_of(atom) for atom in self.atoms]

    @property
    def bundles(self) -> list[str]:
        return ["element", "delivery", "shape", "form", "support", *self.atom_keys]


SPACE = RecipeSpace()


def assemble(element: str, delivery: str, shape: str, form, atoms) -> dict | None:
    """Head indices resolved into the wire object, or None when nothing castable came out.

    None rather than an empty effect list: `ParseComposedRecipeJson` rejects a recipe that does nothing.
    """
    effects = []
    chosen = [atom for atom in ATOMS if atom in set(atoms)]
    for effect, template in chosen:
        effects.append({"type": effect, "template": template})
    if not effects:
        return None
    return {
        "element": element,
        "delivery": delivery,
        "shape": shape,
        "form": form,
        "effects": effects,
    }


def canonical(recipe: dict | None) -> tuple | None:
    """Order-insensitive key -- the C++ compares effect lists as a multiset."""
    if not recipe:
        return None
    effects = tuple(
        sorted(
            (entry.get("type"), entry.get("template") or None)
            for entry in recipe.get("effects") or []
        )
    )
    return (
        recipe.get("element"),
        recipe.get("delivery"),
        recipe.get("shape"),
        recipe.get("form") or None,
        effects,
    )

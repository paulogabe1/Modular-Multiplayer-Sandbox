"""The label space a composed recipe is drawn from, and nothing else.

Every closed set here is copied from the game, not from memory of the game:

* element / delivery / shape / effect labels come from the arrays at the top of
  `Source/WishCraft/Core/WishCraftPlayerController.cpp`. Those arrays are the only values the
  parser accepts, and a value with no label there is a value the model cannot ask for.
* the status template names are the keys of `DA_Ruleset.Statuses`.
* the one form is the `Form` of `DA_RecipeCosmetics.DeliveryForms[0]` ("Pointed"). That row name and
  the word the service says are the same string on purpose: `FindBody` matches `Form` exactly, so a
  second spelling on either side is a row that silently never gets picked.

The point of keeping this in one file is that a label added to the game and not added here is a
silent gap: the model can never emit it, and `--check-labels` in `train_recipes.py` fails instead of
letting the gap ship.

Effect ordering: the C++ compares effect lists as an unordered multiset, so emission order is chosen
here for readability (damage before control before status), not for correctness.
"""

from __future__ import annotations

from dataclasses import dataclass

# ---------------------------------------------------------------- closed sets

ELEMENTS = ["NONE", "FIRE", "WATER", "ICE"]
DELIVERIES = ["PROJECTILE", "SELF"]
SHAPES = ["SINGLE", "CONE", "ORB"]
# None is the delivery's ordinary look; "Pointed" is the row name on DA_RecipeCosmetics.DeliveryForms.
# Kept at two entries on purpose: a form the cosmetics asset has no row for silently falls back to the
# ordinary look, so emitting one would be a lie with a visible cost and no error.
FORMS = [None, "Pointed"]

STATUS_TEMPLATES = ["Burn", "Slow", "Wet", "Poison"]
EFFECT_TYPES = ["DAMAGE", "STATUS", "ABSORB", "SPEED_CHANGE", "IMPULSE", "VISIBILITY"]

# One addressable unit of behaviour: an effect type plus, for a status, the template it names.
# Nine atoms, because that is what the game can actually run: one template per status row it holds.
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

# Which status an element's own flavour reaches for. Used by the generator and by nothing else: the
# model learns the association from the corpus, this table only decides what the corpus says.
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

    `bundles` is the ordered list of prediction groups. `/health` reports its length, which is the
    one place a caller can see that the head layout changed underneath it.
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

    `atoms` is any iterable of `(effect, template)` pairs. None is returned rather than an empty
    effect list because `ParseComposedRecipeJson` rejects a recipe that does nothing, and a refusal
    with a reason is a better failure than a 200 with an ability the game throws away.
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
    """Order-insensitive comparison key: the C++ treats the effect list as a multiset."""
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

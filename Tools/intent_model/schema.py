"""Label space and validity rules for the intent model.

Vocabulary-agnostic by construction: no ability name appears here. Names, ranges and keywords come
from catalogue.json, exported from the game's own token asset.

The model emits names and bucket labels, never numbers, so the bucket -> value mapping is mirrored
here only so training, evaluation and serving agree.
"""

from __future__ import annotations

import json
from pathlib import Path

CATALOGUE_PATH = Path(__file__).with_name("catalogue.json")

# Worst to best, so a confusion matrix has a natural axis. `default` is an unmentioned parameter.
BUCKETS: tuple[str, ...] = ("much_lower", "lower", "default", "higher", "max")
BUCKET_TO_INDEX = {bucket: i for i, bucket in enumerate(BUCKETS)}
INDEX_TO_BUCKET = {i: bucket for bucket, i in BUCKET_TO_INDEX.items()}
DEFAULT_BUCKET = "default"
DEFAULT_INDEX = BUCKET_TO_INDEX[DEFAULT_BUCKET]

# `default` is excluded: "does this parameter move at all" and "which way" are separate questions,
# and one 5-way softmax makes them compete. Decode reassembles the full distribution.
MOVED_BUCKETS: tuple[str, ...] = tuple(b for b in BUCKETS if b != DEFAULT_BUCKET)
MOVED_INDICES: tuple[int, ...] = tuple(BUCKET_TO_INDEX[b] for b in MOVED_BUCKETS)
MOVED_TO_INDEX = {bucket: i for i, bucket in enumerate(MOVED_BUCKETS)}
INDEX_TO_MOVED = {i: bucket for bucket, i in MOVED_TO_INDEX.items()}

# Mirrors ULoadoutValidator::GetCategoryCap. A JSON `category_caps` entry overrides it.
FALLBACK_CAPS: dict[str, int] = {"Defense": 1}


def load_catalogue(path: str | Path = CATALOGUE_PATH) -> dict:
    """Return the raw catalogue document."""
    return json.loads(Path(path).read_text(encoding="utf-8"))


def tokens_by_name(catalogue: dict) -> dict[str, dict]:
    """Index the catalogue's token list by token name, preserving file order."""
    return {token["name"]: token for token in catalogue["tokens"]}


def category_caps(catalogue: dict) -> dict[str, int]:
    """Per-category equip cap from the catalogue, falling back to the C++ default."""
    caps = dict(FALLBACK_CAPS)
    caps.update(catalogue.get("category_caps") or {})
    return caps


def param_ranges(token: dict) -> dict[str, dict]:
    """The token's {param_name: {min, max, default}} map, in declaration order."""
    return token["ranges"]


def parameter_vocabulary(catalogue: dict) -> list[str]:
    """Every parameter name any token uses, deduplicated, in first-seen order.

    One shared bucket head serves `Damage` for one token and `Distance` for another because the
    parameter name is an input, not an output index.
    """
    seen: list[str] = []
    for token in catalogue["tokens"]:
        for param_name in token["ranges"]:
            if param_name not in seen:
                seen.append(param_name)
    return seen


def bucket_to_value(param_range: dict, bucket: str) -> float:
    """Map a bucket onto a value inside the parameter's range.

    `lower` is half the default and `higher` is double it; both are clamped, so doubling can never
    escape the designer's range.
    """
    label = bucket.lower().strip()
    if label not in BUCKET_TO_INDEX:
        raise ValueError(f"unknown bucket {bucket!r}; expected one of {BUCKETS}")

    low = float(param_range["min"])
    high = float(param_range["max"])
    default = float(param_range["default"])

    raw = {
        "much_lower": low,
        "lower": default * 0.5,
        "default": default,
        "higher": default * 2.0,
        "max": high,
    }[label]

    return max(low, min(high, raw))


def resolve_spec(token: dict, buckets: dict[str, str]) -> dict[str, float]:
    """Parameters absent from `buckets` take `default`, exactly as the C++ builder does."""
    resolved: dict[str, float] = {}
    for param_name, param_range in token["ranges"].items():
        bucket = buckets.get(param_name, DEFAULT_BUCKET)
        resolved[param_name] = round(bucket_to_value(param_range, bucket), 4)
    return resolved


def validate_selection(catalogue: dict, token_names: list[str]) -> tuple[bool, str]:
    """`(ok, reason)`; reason is empty when ok. Mirrors ULoadoutValidator so the generator cannot
    emit an intent the game would reject.
    """
    known = tokens_by_name(catalogue)
    caps = category_caps(catalogue)

    counts: dict[str, int] = {}
    for name in token_names:
        if name not in known:
            return False, f"unknown token {name!r}"
        category = known[name]["category"]
        counts[category] = counts.get(category, 0) + 1

    if not token_names:
        return False, "empty loadout"

    for category, count in counts.items():
        cap = caps.get(category)
        if cap is not None and count > cap:
            return False, f"{category} cap is {cap}, got {count}"

    return True, ""


def normalise_intent(catalogue: dict, intent: dict) -> dict:
    """Widen partial labels (only the parameters the phrase mentions) to the full spec the game
    receives, so evaluation compares one shape against another.
    """
    known = tokens_by_name(catalogue)
    specs = []
    for entry in intent["tokens"]:
        token = known[entry["name"]]
        specs.append(
            {
                "name": entry["name"],
                "params": resolve_spec(token, entry.get("params") or {}),
                "buckets": {
                    param: (entry.get("params") or {}).get(param, DEFAULT_BUCKET)
                    for param in token["ranges"]
                },
            }
        )
    return {"tokens": specs}


def intent_to_json(catalogue: dict, intent: dict) -> str:
    """Stable serialisation, used for dataset rows and for exact-match scoring."""
    normalised = normalise_intent(catalogue, intent)
    payload = [
        {"name": spec["name"], "buckets": spec["buckets"]} for spec in normalised["tokens"]
    ]
    payload.sort(key=lambda item: item["name"])
    return json.dumps(payload, sort_keys=True)


if __name__ == "__main__":
    # Self-check against the real catalogue.
    catalogue = load_catalogue()
    tokens = tokens_by_name(catalogue)

    print(f"catalogue tokens   : {', '.join(tokens)}")
    print(f"held-out token     : {catalogue.get('held_out_token')}")
    print(f"parameter vocab    : {', '.join(parameter_vocabulary(catalogue))}")
    print(f"buckets            : {', '.join(BUCKETS)}")

    fireball = tokens["Fireball"]
    print("\nFireball.Damage across the buckets (range 5 -> 100, default 20):")
    for bucket in BUCKETS:
        print(f"  {bucket:<11} -> {bucket_to_value(fireball['ranges']['Damage'], bucket):>6.2f}")

    speed = tokens["SpeedBoost"]
    print("\nSpeedBoost.Multiplier (range 1.05 -> 3.0, default 1.6):")
    for bucket in BUCKETS:
        print(f"  {bucket:<11} -> {bucket_to_value(speed['ranges']['Multiplier'], bucket):>6.2f}")

    for probe in (["Fireball", "Shield"], ["Invisibility", "Shield"], ["Fireball", "Blink"]):
        ok, reason = validate_selection(catalogue, probe)
        print(f"\nselection {probe} -> {'ok' if ok else 'rejected: ' + reason}")

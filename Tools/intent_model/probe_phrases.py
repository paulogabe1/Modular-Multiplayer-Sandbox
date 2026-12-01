"""Print the exact phrases behind the live-set score, for any checkpoint.

Aggregate metrics hide an unstable split: a change that fixes one phrase and breaks another
nets to roughly zero. This lists them.

Run:
    python probe_phrases.py model_p19_backup.pt model.pt
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

from train import load_checkpoint, predict

HERE = Path(__file__).parent

# (phrase, expected answer); None means "equip nothing".
PROBES = [
    ("stronger and faster fireballs", {"Fireball": {"ProjectileSpeed": "higher"}}),
    ("faster fireballs", {"Fireball": {"ProjectileSpeed": "higher"}}),
    ("slower fireballs", {"Fireball": {"ProjectileSpeed": "lower"}}),
    ("make the fireball faster", {"Fireball": {"ProjectileSpeed": "higher"}}),
    (
        "make the fireball strong and fast",
        {"Fireball": {"Damage": "higher", "ProjectileSpeed": "higher"}},
    ),
    ("make the speed boost faster", {"SpeedBoost": {"Multiplier": "higher"}}),
    ("faster speed boosts", {"SpeedBoost": {"Multiplier": "higher"}}),
    ("give me quick speed boosts", {"SpeedBoost": {"Multiplier": "higher"}}),
    (
        "make the fireball punchy but slow",
        {"Fireball": {"Damage": "higher", "Cooldown": "higher"}},
    ),
    (
        "give the speed boost more duration and more multiplier",
        {"SpeedBoost": {"Duration": "higher", "Multiplier": "higher"}},
    ),
    ("make the fireball do maximum damage", {"Fireball": {"Damage": "max"}}),
    (
        "give the speed boost quicker cooldowns and a bigger multiplier",
        {"SpeedBoost": {"Cooldown": "lower", "Multiplier": "higher"}},
    ),
    ("make me a sandwich", None),
    # Equip-only. Naming an ability alone changes nothing. Pinned because the split was unstable
    # on P20: `fireball` and `stealth` returned a LOWER bucket, the other three were correct.
    ("fireball", {"Fireball": {}}),
    ("invisibility", {"Invisibility": {}}),
    ("speed boost", {"SpeedBoost": {}}),
    ("stealth", {"Invisibility": {}}),
    ("cloak", {"Invisibility": {}}),
    ("give me the fireball", {"Fireball": {}}),
]


def as_expected(output: dict) -> dict:
    """predict()'s result as {token: {param: bucket}}, defaults stripped."""
    return {
        entry["name"]: {
            param: bucket for param, bucket in entry["params"].items() if bucket != "default"
        }
        for entry in output["tokens"]
    }


def main() -> None:
    live = json.loads((HERE / "catalogue_live.json").read_text(encoding="utf-8"))
    names = [token["name"] for token in live["tokens"]]

    checkpoints = sys.argv[1:] or ["model.pt"]
    loaded = [(Path(p).name, *load_checkpoint(str(HERE / Path(p).name))) for p in checkpoints]

    for phrase, expected in PROBES:
        print(f"\n{phrase!r}")
        print(f"    want  {expected if expected is not None else 'nothing'}")
        for label, model, vocab in loaded:
            got = as_expected(predict(model, vocab, phrase, live, names, confidence=0.8))
            ok = got == (expected or {})
            print(f"    {label:<26} {'OK  ' if ok else 'MISS'} {got if got else 'nothing'}")


if __name__ == "__main__":
    main()

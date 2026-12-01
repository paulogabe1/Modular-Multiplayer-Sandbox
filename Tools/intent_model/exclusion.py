"""Deterministic complement rule for exclusion phrases.

"without the fireball" names the fireball in order to remove it, and every forward-reading path
(the model and the keyword parser alike) equips it instead. The label is set subtraction over the
candidate list, so this answers it before the model, only when the sentence carries an exclusion
marker. It emits token names with every bucket at `default` and no numbers.

Words before the marker are wanted and words after it are excluded: "give me a fireball without the
speed boost" asks for one and removes the other. A bare `but` joins adjectives, so it only excludes
alongside `all` / `everything`.
"""

from __future__ import annotations

import re

WORD_RE = re.compile(r"[a-z0-9']+")


def _words(text: str) -> list[str]:
    return WORD_RE.findall(text.lower())


def build_aliases(catalogue: dict) -> dict[str, set[str]]:
    """Surface words that name each token. A keyword owned by two tokens is dropped, and so is a
    category word (`offense` selects a category, not Fireball). The token's own name always survives.
    """
    owners: dict[str, set[str]] = {}
    for token in catalogue["tokens"]:
        for keyword in token["keywords"]:
            owners.setdefault(keyword.lower(), set()).add(token["name"])

    category_words = {token["category"].lower() for token in catalogue["tokens"]}

    aliases: dict[str, set[str]] = {}
    for token in catalogue["tokens"]:
        pool = {token["name"].lower()}
        display = token.get("display_name") or token["name"]
        pool.add(display.lower())
        for keyword in token["keywords"]:
            lowered = keyword.lower()
            if len(owners[lowered]) > 1 or lowered in category_words:
                continue
            pool.add(lowered)
        aliases[token["name"]] = pool
    return aliases


def mentioned(text: str, catalogue: dict) -> set[str]:
    """Every catalogue token a sentence names, with no candidate filter.

    `apply_exclusion` answers for `candidates` only, so it cannot tell "read this wrong" from "cannot
    be asked this at all" -- this can, which is what a measurement needs.
    """
    words = _words(text)
    aliases = build_aliases(catalogue)
    return {name for name, pool in aliases.items() if _mentions(words, pool)}


def exclusion_marker(text: str) -> str | None:
    """The marker that makes this an exclusion request, or None."""
    words = _words(text)
    if "without" in words:
        return "without"
    if "except" in words:
        return "except"
    # A bare `but` joins adjectives ("punchy but slow"); quantifying words make it an exclusion.
    if "but" in words and ("all" in words or "everything" in words):
        return "but"
    if words and words[0] == "no":
        return "no"
    return None


def _mentions(words: list[str], pool: set[str]) -> bool:
    """Any alias in `pool` appearing in `words` as a whole-word sequence."""
    for alias in pool:
        alias_words = _words(alias)
        if not alias_words:
            continue
        span = len(alias_words)
        for start in range(len(words) - span + 1):
            if words[start : start + span] == alias_words:
                return True
    return False


def _split_at_marker(words: list[str], marker: str) -> tuple[list[str], list[str]]:
    """Words before the marker and words after it.

    They are different instructions: "give me a fireball without the speed boost" names the fireball
    to keep it and the speed boost to remove it. Reading the whole sentence as one name list made
    that sentence drop the ability it asked for.
    """
    try:
        index = words.index(marker)
    except ValueError:
        return words, []
    return words[:index], words[index + 1 :]


def apply_exclusion(text: str, catalogue: dict, candidates: list[str]) -> dict | None:
    """The complement intent for an exclusion phrase, or None to leave the phrase to the model.

    None when there is no marker, when nothing in the sentence resolves to a candidate, or when the
    result would be empty (an empty loadout is not equippable). Nothing named before the marker means
    the sentence quantifies over the whole set, so the answer is candidates minus the names; something
    named before it means that is what was asked for.
    """
    marker = exclusion_marker(text)
    if marker is None:
        return None

    words = _words(text)
    aliases = build_aliases(catalogue)
    before, after = _split_at_marker(words, marker)

    kept = {name for name in candidates if name in aliases and _mentions(before, aliases[name])}
    excluded = {name for name in candidates if name in aliases and _mentions(after, aliases[name])}

    if kept:
        remaining = [name for name in candidates if name in kept and name not in excluded]
    else:
        if not excluded:
            return None
        remaining = [name for name in candidates if name not in excluded]

    if not remaining:
        return None

    tokens_by_name = {token["name"]: token for token in catalogue["tokens"]}
    return {
        "tokens": [
            {"name": name, "params": {p: "default" for p in tokens_by_name[name]["ranges"]}}
            for name in remaining
        ]
    }

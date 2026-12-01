"""Deterministic two-clause rule for phrases that move two parameters at once.

"shorter cooldowns and heavier fireballs" binds two adjectives to two parameters and to a noun that
arrives last, which the model cannot hold at once. The label space is a closed list, so the phrase is
resolvable without any learning.

Three things keep it exact rather than a guess: the token is identified by which parameter set the
clauses fit, not by a keyword (every catalogue keyword that is also a direction word is dropped
first); nouns arrive plural, so matching singularises; and ambiguity is refused rather than guessed --
a clause carrying a direction word that attaches to none of the token's parameters kills the phrase.

Bucket labels and token names only. The validator still turns a label into a value.
"""

from __future__ import annotations

import re

from exclusion import _words, build_aliases, exclusion_marker
from schema import DEFAULT_BUCKET

# `but` is here because `param_multi_conflict` renders "punchy but slow"; the exclusion rule owns
# the other reading ("all abilities but ...") and runs first.
CLAUSE_SPLIT = re.compile(r"\s+and\s+|\s*,\s*|\s+but\s+")

# Surface words that name a parameter out loud.
PARAM_WORDS = {
    "damage": "Damage",
    "cooldown": "Cooldown",
    "duration": "Duration",
    "range": "Range",
    "multiplier": "Multiplier",
    "projectile": "ProjectileSpeed",
    "shot": "ProjectileSpeed",
    "distance": "Distance",
    "protection": "DamageReduction",
}

# Direction words that name no parameter, so they only apply inside a clause that named one.
GENERIC_DIRECTION = {
    "more": "higher",
    "higher": "higher",
    "increased": "higher",
    "increase": "higher",
    "extra": "higher",
    "twice": "higher",
    "less": "lower",
    "lower": "lower",
    "reduced": "lower",
    "reduce": "lower",
    "cheaper": "lower",
    "maximum": "max",
    "max": "max",
    "most": "max",
    "minimum": "much_lower",
    "no": "much_lower",
    "barely": "much_lower",
}

# Bare adjectives in preference order; the first entry whose parameter the token has wins. Order
# matters where a word is two things: "fast" on Fireball is ProjectileSpeed, not Cooldown.
BARE = {
    # damage
    "strong": [("Damage", "higher"), ("Multiplier", "higher")],
    "stronger": [("Damage", "higher"), ("Multiplier", "higher")],
    "punchy": [("Damage", "higher")],
    "punchier": [("Damage", "higher")],
    "hard": [("Damage", "higher")],
    "harder": [("Damage", "higher")],
    "hard-hitting": [("Damage", "higher")],
    "heavy": [("Damage", "higher")],
    "heavier": [("Damage", "higher")],
    "devastating": [("Damage", "max")],
    "brutal": [("Damage", "max")],
    "weak": [("Damage", "lower"), ("Multiplier", "lower"), ("DamageReduction", "lower")],
    "weaker": [("Damage", "lower"), ("Multiplier", "lower"), ("DamageReduction", "lower")],
    "soft": [("Damage", "lower")],
    "softer": [("Damage", "lower")],
    "feeble": [("Damage", "much_lower")],
    # travel speed
    "fast": [("ProjectileSpeed", "higher"), ("Multiplier", "higher"), ("Cooldown", "lower")],
    "faster": [("ProjectileSpeed", "higher"), ("Multiplier", "higher"), ("Cooldown", "lower")],
    "quick": [("ProjectileSpeed", "higher"), ("Multiplier", "higher"), ("Cooldown", "lower")],
    "quicker": [("ProjectileSpeed", "higher"), ("Multiplier", "higher"), ("Cooldown", "lower")],
    "rapid": [("ProjectileSpeed", "higher"), ("Multiplier", "higher"), ("Cooldown", "lower")],
    "slow": [("ProjectileSpeed", "lower"), ("Multiplier", "lower"), ("Cooldown", "higher")],
    "slower": [("ProjectileSpeed", "lower"), ("Multiplier", "lower"), ("Cooldown", "higher")],
    "crawling": [("ProjectileSpeed", "much_lower")],
    "lightning": [("ProjectileSpeed", "max")],
    "blazing": [("ProjectileSpeed", "max")],
    # size / multiplier
    "big": [("Multiplier", "higher"), ("Damage", "higher")],
    "bigger": [("Multiplier", "higher"), ("Damage", "higher")],
    "huge": [("Multiplier", "max")],
    "massive": [("Multiplier", "max")],
    "biggest": [("Multiplier", "max")],
    "small": [("Multiplier", "lower")],
    "smaller": [("Multiplier", "lower")],
    "tiny": [("Multiplier", "much_lower")],
    # duration / range
    "long": [("Duration", "higher"), ("Range", "higher"), ("Cooldown", "higher")],
    "longer": [("Duration", "higher"), ("Range", "higher"), ("Cooldown", "higher")],
    "longest": [("Duration", "max"), ("Range", "max"), ("Cooldown", "max")],
    "lasting": [("Duration", "higher")],
    "enduring": [("Duration", "higher")],
    "short": [("Duration", "lower"), ("Cooldown", "lower"), ("Range", "lower")],
    "shorter": [("Duration", "lower"), ("Cooldown", "lower"), ("Range", "lower")],
    "brief": [("Duration", "much_lower")],
    "briefer": [("Duration", "lower")],
    "endless": [("Duration", "max")],
    "permanent": [("Duration", "max")],
    "forever": [("Duration", "max"), ("Range", "max")],
    "far": [("Range", "higher")],
    "farther": [("Range", "higher")],
    "further": [("Range", "higher")],
    "infinite": [("Range", "max")],
    # damage reduction
    "tough": [("DamageReduction", "higher")],
    "tougher": [("DamageReduction", "higher")],
    "tankier": [("DamageReduction", "higher")],
    "sturdier": [("DamageReduction", "higher")],
    "impenetrable": [("DamageReduction", "max")],
}

ALL_DIRECTION_WORDS = set(BARE) | set(GENERIC_DIRECTION)

# Multi-word phrases pinned to one parameter. Longest first at use, so "twice as long" is not
# shadowed by "as long as possible".
MULTIWORD = [
    (("as", "long", "as", "possible"), "Duration", "max"),
    (("as", "far", "as", "possible"), "Range", "max"),
    (("as", "much", "as", "possible"), "Damage", "max"),
    (("twice", "as", "long"), "Duration", "higher"),
    (("a", "split", "second"), "Duration", "much_lower"),
    (("across", "the", "whole", "map"), "Range", "max"),
    # `boost` names SpeedBoost, so these pin it to Multiplier explicitly.
    (("more", "of", "a", "boost"), "Multiplier", "higher"),
    (("less", "of", "a", "boost"), "Multiplier", "lower"),
    (("maximum", "speed"), "Multiplier", "max"),
    # `barely` alone is generic and the adjective `fast` is read first, so pin the phrase.
    (("barely", "any", "speed"), "Multiplier", "much_lower"),
    (("hardly", "any", "speed"), "Multiplier", "much_lower"),
]

# Parameter-agnostic intensity: it applies to whatever parameter the clause named. Checked before
# the single-word lexicon, because `much lower` contains `lower`.
GENERIC_MULTIWORD = [
    (("much", "lower"), "much_lower"),
    (("much", "less"), "much_lower"),
    (("a", "great", "deal"), "much_lower"),
]


def _singular(word: str) -> str:
    """`fireballs` -> `fireball`, `invisibilities` -> `invisibility`. The corpus renders plurals."""
    if len(word) > 4 and word.endswith("ies"):
        return f"{word[:-3]}y"
    if len(word) > 3 and word.endswith("s") and not word.endswith("ss"):
        return word[:-1]
    return word


def _sequence(words: list[str], span: int, start: int) -> list[str]:
    return [_singular(word) for word in words[start : start + span]]


def _named_tokens(text: str, catalogue: dict, candidates: list[str]) -> list[str]:
    """Candidates the sentence names outright, ignoring any keyword that is also a direction word.

    `fast` and `quicker` are SpeedBoost keywords and also how a player asks for more projectile
    speed, so they cannot carry presence.
    """
    words = [_singular(word) for word in _words(text)]
    aliases = build_aliases(catalogue)

    named: list[str] = []
    for name in candidates:
        if name not in aliases:
            continue
        for alias in aliases[name]:
            alias_words = _words(alias)
            if not alias_words:
                continue
            if all(word in ALL_DIRECTION_WORDS for word in alias_words):
                continue
            span = len(alias_words)
            alias_words = [_singular(word) for word in alias_words]
            if any(
                _sequence(words, span, start) == alias_words
                for start in range(len(words) - span + 1)
            ):
                named.append(name)
                break
    return named


def _phrase_present(words: list[str], pattern: tuple[str, ...]) -> bool:
    span = len(pattern)
    return any(
        tuple(_sequence(words, span, start)) == pattern
        for start in range(len(words) - span + 1)
    )


def _multiword_matches(words: list[str]) -> list[tuple[str, str]]:
    """Every multi-word direction the clause contains, longest phrase first."""
    for pattern, param, bucket in sorted(MULTIWORD, key=lambda item: -len(item[0])):
        if _phrase_present(words, pattern):
            yield param, bucket


def _generic_multiword(words: list[str]) -> str | None:
    """The bucket a parameter-agnostic intensity asks for, or None."""
    for pattern, bucket in sorted(GENERIC_MULTIWORD, key=lambda item: -len(item[0])):
        if _phrase_present(words, pattern):
            return bucket
    return None


def _resolve_clause(clause: str, params: list[str]) -> tuple[str, str] | None | bool:
    """`(param, bucket)`, or False when the clause speaks about a direction it cannot place.

    False rather than None lets the caller refuse the whole phrase.
    """
    words = [_singular(word) for word in _words(clause)]
    if not words:
        return None

    spoken = [PARAM_WORDS[word] for word in words if word in PARAM_WORDS]
    if spoken and not any(param in params for param in spoken):
        # A parameter this ability does not have means the phrase is not about this ability;
        # falling through to the bare adjectives here made the wrong token look viable.
        return False
    named = [param for param in spoken if param in params]

    if named:
        param = named[0]
        # An explicit parameter wins: "shorter cooldowns" is Cooldown even on a token with Duration.
        for candidate_param, bucket in _multiword_matches(words):
            if candidate_param == param:
                return param, bucket
        generic = _generic_multiword(words)
        if generic:
            return param, generic
        for word in words:
            for candidate_param, bucket in BARE.get(word, ()):
                if candidate_param == param:
                    return param, bucket
            if word in GENERIC_DIRECTION:
                return param, GENERIC_DIRECTION[word]
        return False

    for candidate_param, bucket in _multiword_matches(words):
        if candidate_param in params:
            return candidate_param, bucket

    for word in words:
        for candidate_param, bucket in BARE.get(word, ()):
            if candidate_param in params:
                return candidate_param, bucket

    # A clause with no numeric content ("make the fireball") is skipped; direction with no place to
    # attach refuses.
    if _generic_multiword(words):
        return False
    if any(word in ALL_DIRECTION_WORDS for word in words):
        return False
    return None


def _resolve_for(text: str, catalogue: dict, token: str, min_params: int = 2) -> dict | None:
    """The intent this phrase implies for `token`, or None if the phrase does not fit it cleanly."""
    tokens_by_name = {entry["name"]: entry for entry in catalogue["tokens"]}
    params = list(tokens_by_name[token].get("ranges", {}))
    if len(params) < 2:
        return None

    resolved: dict[str, str] = {}
    for clause in CLAUSE_SPLIT.split(text):
        outcome = _resolve_clause(clause, params)
        if outcome is False:
            return None
        if outcome is None:
            continue
        param, bucket = outcome
        if param in resolved and resolved[param] != bucket:
            return None  # the phrase contradicts itself about one parameter
        resolved[param] = bucket

    if len(resolved) < min_params:
        return None

    buckets = {param: DEFAULT_BUCKET for param in params}
    buckets.update(resolved)
    return {"tokens": [{"name": token, "params": buckets}]}


def apply_clauses(text: str, catalogue: dict, candidates: list[str]) -> dict | None:
    """Refuses anything short of complete evidence: an exclusion marker, two abilities named, fewer
    than two parameters resolved, or direction that attaches to nothing.
    """
    if exclusion_marker(text) is not None:
        return None

    named = _named_tokens(text, catalogue, candidates)

    # One clause carries one change, so one resolved parameter is complete evidence; with two clauses
    # both must be explained. This belongs to the phrase, not to one naming branch -- it used to live
    # in the `len(named) == 1` branch only, and a one-clause row asking for two parameters was refused
    # and handed to the model.
    single = len(CLAUSE_SPLIT.split(text)) == 1
    min_params = 1 if single else 2

    if len(named) == 1:
        # The sentence says which ability it means. Gating this on an explicit parameter word was
        # measured and rejected: 6 wrong rows avoided, 18 right ones lost.
        return _resolve_for(text, catalogue, named[0], min_params)
    if len(named) > 1:
        # Naming alone cannot separate them ("speed" names SpeedBoost and is also half of
        # Fireball's ProjectileSpeed), so fall back to the parameter set the clauses fit and refuse
        # unless exactly one candidate survives.
        surviving = [
            intent for intent in
            (_resolve_for(text, catalogue, name, min_params) for name in named)
            if intent is not None
        ]
        return surviving[0] if len(surviving) == 1 else None

    # No ability named: the parameter set identifies it (only SpeedBoost has both Duration and
    # Multiplier).
    surviving = [intent for intent in
                 (_resolve_for(text, catalogue, name) for name in candidates)
                 if intent is not None]
    if len(surviving) != 1:
        return None
    return surviving[0]

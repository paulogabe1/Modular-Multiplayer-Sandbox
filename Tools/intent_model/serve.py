"""FastAPI wrapper: a phrase in, buckets or one composed recipe out.

    POST /rules         {"text": ...} -> {"tokens": [{"name": ..., "params": {...}}]}
    POST /rules_recipe  {"text": ...} -> {"recipe": {...} | null, "confidence": float}

Four things here are load-bearing:

* The catalogue arrives in the request body, so the service holds no ability table of its own and a new
  ability needs no redeploy.
* The response carries bucket labels only. The model never receives a range and cannot emit a gameplay
  value; the C++ validator clamps.
* The body's shape is fixed: the controller and the validator both require the root object to hold
  exactly one field, so the answering layer travels in a response header instead.
* An empty token list means "below the confidence floor" -- the signal to fall back, not an answer.

`exclusion` and `clauses` answer phrases the model structurally cannot (set subtraction; two parameters
in one sentence) before it is consulted, and refuse everything else.

Run:
    uvicorn serve:app --host 127.0.0.1 --port 8077
"""

from __future__ import annotations

import json
import os
import time
from pathlib import Path

from fastapi import FastAPI, Response
from pydantic import BaseModel

from clauses import apply_clauses
from exclusion import apply_exclusion
from schema import category_caps, load_catalogue, tokens_by_name
from train import load_checkpoint, predict
from train_recipes import decode_row as decode_recipe_row
from train_recipes import load_checkpoint as load_recipe_checkpoint

HERE = Path(__file__).parent
CHECKPOINT = os.environ.get("INTENT_CHECKPOINT", str(HERE / "model.pt"))
CONFIDENCE = float(os.environ.get("INTENT_CONFIDENCE", "0.50"))
RECIPE_CHECKPOINT = os.environ.get("RECIPE_CHECKPOINT", str(HERE / "model_recipes.pt"))
RECIPE_CONFIDENCE = float(os.environ.get("RECIPE_CONFIDENCE", "0.50"))

# Appended, never rewritten: a session's wrong answers are the next checkpoint's dataset.
CALL_LOG = HERE / "logs" / "recipe_calls.jsonl"


def log_recipe_call(text: str, recipe, confidence: float, source: str) -> None:
    """Append one answer. Never raises: a cast must not fail because the log could not be written."""
    try:
        CALL_LOG.parent.mkdir(parents=True, exist_ok=True)
        row = {
            "ts": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "text": text,
            "recipe": recipe,
            "confidence": round(float(confidence), 4),
            "source": source,
        }
        with CALL_LOG.open("a", encoding="utf-8") as handle:
            handle.write(json.dumps(row, sort_keys=True) + "\n")
    except OSError as error:
        print(f"recipe call log failed: {error}")

app = FastAPI(title="WishCraft intent model", version="1.0")

_model = None
_vocab = None
_recipe_model = None
_recipe_vocab = None
_recipe_space = None


def get_model():
    """Load once, on first request."""
    global _model, _vocab
    if _model is None:
        _model, _vocab = load_checkpoint(CHECKPOINT)
    return _model, _vocab


def get_recipe_model():
    """Loaded separately: a different task with its own label space."""
    global _recipe_model, _recipe_vocab, _recipe_space
    if _recipe_model is None:
        _recipe_model, _recipe_vocab, _recipe_space = load_recipe_checkpoint(RECIPE_CHECKPOINT)
    return _recipe_model, _recipe_vocab, _recipe_space


class RuleRequest(BaseModel):
    text: str
    tokens: list[dict]


class RecipeRequest(BaseModel):
    text: str


def build_catalogue(request_tokens: list[dict]) -> dict:
    """Merge the request's token rows over the local catalogue.

    The request is authoritative for name and keywords -- that is what makes the service
    vocabulary-agnostic. A row with no ranges produces a token with no tunable parameters.
    """
    local = tokens_by_name(load_catalogue())
    merged = []

    for entry in request_tokens:
        name = entry.get("name")
        if not name:
            continue
        base = dict(local.get(name, {}))
        base.update({key: value for key, value in entry.items() if value is not None})
        base["name"] = name
        base.setdefault("display_name", name)
        base.setdefault("keywords", [])
        base.setdefault("ranges", {})
        base.setdefault("category", "Offense")
        merged.append(base)

    return {
        "tokens": merged,
        "category_caps": category_caps(load_catalogue()),
    }


@app.get("/health")
def health() -> dict:
    model, vocab = get_model()
    recipe_model, recipe_vocab, recipe_space = get_recipe_model()
    return {
        "status": "ok",
        "checkpoint": CHECKPOINT,
        "vocab_words": len(vocab.words),
        "confidence_floor": CONFIDENCE,
        "recipe_checkpoint": RECIPE_CHECKPOINT,
        "recipe_vocab_words": len(recipe_vocab.words),
        "recipe_bundles": len(recipe_space.bundles),
        "recipe_confidence_floor": RECIPE_CONFIDENCE,
    }


@app.post("/rules")
def rules(request: RuleRequest, response: Response) -> dict:
    model, vocab = get_model()
    catalogue = build_catalogue(request.tokens)
    token_names = [token["name"] for token in catalogue["tokens"]]

    if not token_names:
        response.headers["X-Intent-Source"] = "no-catalogue"
        return {"tokens": []}

    # Set subtraction before the model: a complement request is not a classification problem.
    # Only fires on an explicit exclusion marker, so no other phrasing reaches it.
    exclusion = apply_exclusion(request.text, catalogue, token_names)
    if exclusion is not None:
        response.headers["X-Intent-Source"] = "exclusion"
        return {
            "tokens": [
                {"name": entry["name"], "params": entry["params"]}
                for entry in exclusion["tokens"]
            ]
        }

    # Two parameters in one sentence: an exact reading, before the model is consulted. Refuses
    # every phrase it cannot resolve completely, so no single-parameter phrasing reaches it.
    clauses = apply_clauses(request.text, catalogue, token_names)
    if clauses is not None:
        response.headers["X-Intent-Source"] = "clauses"
        return {
            "tokens": [
                {"name": entry["name"], "params": entry["params"]}
                for entry in clauses["tokens"]
            ]
        }

    result = predict(
        model,
        vocab,
        request.text,
        catalogue,
        token_names,
        confidence=CONFIDENCE,
    )

    # Buckets only. Nothing else crosses this boundary.
    response.headers["X-Intent-Source"] = "model"
    return {
        "tokens": [
            {"name": entry["name"], "params": entry["params"]}
            for entry in result["tokens"]
        ]
    }


@app.post("/rules_recipe")
def rules_recipe(request: RecipeRequest, response: Response) -> dict:
    """A phrase in, one composed ability out - or a refusal.

    The sibling of `/rules`, for the other half of the problem. `/rules` says which abilities you
    already own a sentence names; this says what ability a sentence describes, including one nobody
    wrote a phrase-book row for.

    The response is slots and nothing else. The model never emits a number, so the caller seeds each
    effect's Amount/Duration/Multiplier from its own definition default and clamps it, and
    `IsRecipeStructurallyValid` decides whether the answer is castable at all. `recipe` is null when
    the gate refuses the phrase; that is the signal to fall back to a refusal, not to invent one.
    """
    model, vocab, space = get_recipe_model()
    result = decode_recipe_row(model, vocab, space, request.text, threshold=RECIPE_CONFIDENCE)
    source = "model" if result["recipe"] else "refused"
    response.headers["X-Recipe-Source"] = source
    log_recipe_call(request.text, result["recipe"], result["confidence"], source)
    return {"recipe": result["recipe"], "confidence": result["confidence"]}

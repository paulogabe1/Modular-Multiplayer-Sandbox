# WishCraft

**Type a rule, and the match changes.**

A two-player arena prototype in Unreal Engine 5.8 where abilities are *composed* rather than hand-built — an element, a
delivery, a shape and a list of effects — and a typed sentence becomes a validated, replicated ability in a live match.

Status: all seven build phases closed, plus the cosmetics and element-colour work since. Two clients on a listen server,
abilities replicate, cosmetics spawn on every machine, 14/14 automation tests green (headless run, 2026-11-28).

**New here? Read `Docs/ProjectGuide.md` first.** It is the current map of the project and the rules for working in it.

---

## The netcode, which is the part worth reading

The interesting problem is not "make a fireball". It is that the thing being replicated is *data a player wrote*, not an
object a designer placed, and it has to survive a network round trip without forking into two versions of the game.

| Decision | Why | What it costs |
| --- | --- | --- |
| **Replicate the recipe list, not the ability objects** | A recipe is a handful of bytes and is order-independent. Runtime subobject replication is the fragile, expensive alternative | Clients must re-derive their abilities from the list locally, so server and client derivation have to agree exactly — one shared C++ function, called on both sides |
| **One flat struct, effects in an array of scalars, never a `TMap`** | A replicated `TMap` serialises to nothing. This constraint is written into the header so it cannot be quietly broken later | Effect arguments cannot nest; every argument a new effect type needs is a new scalar field |
| **The server resolves the outcome *first*, the cosmetic plays second** | Damage must not be a client's decision. `CachedDelivery->Execute` runs to completion before any VFX RPC is sent, so the effect is a consequence of a decided outcome rather than a promise | A listening player sees the visuals one RPC round trip after their own press |
| **Cosmetics are `NetMulticast, Unreliable`** | A dropped spark is cheap. A reliable cosmetic RPC bursting during packet loss is not | On a bad connection the last cast effect can silently fail to appear |
| **Each machine re-resolves the Niagara asset locally from a data asset** | The RPC carries a delivery enum and a colour, not an asset reference — nothing large and nothing soft-loaded on the wire | The cosmetics table must exist on every install |
| **Slots are positional; tags are derived from effects** | Two recipes can share element, delivery and shape and still be different abilities. A hand-assigned role would collapse Invisibility and Speed Boost into one | The player has to be told which key is which — which is why the slots are 1, 2, 3 and the HUD lists them by number |

```mermaid
flowchart LR
    A[Typed phrase<br/>WBP_RuleInput] --> B[RuleParserLibrary<br/>phrase to recipe]
    B --> C[LoadoutValidator<br/>structure and ranges]
    C -->|rejected| D[Message back to the typist]
    C -->|accepted| E[GameState.ServerSetRuleset<br/>array indexed by slot]
    E --> F[Replicates<br/>OnRep_Ruleset]
    F --> G[AbilityLoadoutManager<br/>on the owning controller]
    G --> H[Pawn derives its ability<br/>components locally]
    H --> I[Key 1, 2 or 3<br/>ActivateSlot i]
    I --> J[Server runs the delivery<br/>and applies the effects]
    I --> K[MulticastPlayCastEffect<br/>Unreliable]
    K --> L[Every machine spawns the<br/>delivery's Niagara system]

    classDef input fill:#4a90e2,stroke:#2171b5,color:#fff
    classDef validation fill:#b87700,stroke:#ff8c00,color:#fff
    classDef server fill:#41a161,stroke:#228b22,color:#fff
    classDef client fill:#7b68ee,stroke:#6a5acd,color:#fff
    classDef reject fill:#d15858,stroke:#e74c3c,color:#fff
    class A input
    class B,C validation
    class E,J,K server
    class F,G,H,I,L client
    class D reject
```

The loadout manager lives on the owning controller; the pawn derives its `URecipeAbilityComponent` from whatever the
replicated array says. Nothing about an ability exists on a client that the server did not put there.

---

## The composition model

An ability is an `FAbilityRecipe`: four axes plus a list of scalar effect specs. Two recipes are the same ability only if
the effect lists match as a **multiset** — `[Damage, Burn]` and `[Burn, Damage]` are one ability, not two.

A fifth, optional field, `Form`, picks an alternative *look* for the delivery (for example a spiked projectile instead of a
round one). It changes how an ability looks, never what it does, and an unauthored form falls back to the ordinary look.

| Axis | Values in the prototype |
| --- | --- |
| Element | `None`, `Fire`, `Water`, `Ice`, `Lightning` |
| Delivery | `Projectile`, `Self`, `Melee`, `Placed` |
| Shape (who is hit) | `Single`, `Cone`, `Orb`, `Wall` |
| Effects | `Damage`, `Status`, `Absorb`, `SpeedChange`, `Impulse`, `Visibility` |
| Recipient (per effect) | `Anyone`, `CasterOnly`, `OthersOnly` |

An effect says which side of the shape it is for, which is how a single recipe expresses Frost Shield: the shield lands
on the caster, the slow lands on everyone the orb caught.

Everything balance-shaped lives in data, not code:

- `URulesetDataAsset` — per-element and per-delivery ranges. `ClampEffectSpec` forces every argument outside its range to
  zero, so an unused argument cannot smuggle a value through.
- `UElementDefinition` — colour, status it applies, HUD affordances.
- `UEffectDefinition` / `UStatusTemplate` — what an effect actually does when it lands.
- `URecipeCosmeticsDataAsset` — one Niagara system per delivery (plus optional per-form looks), and the parameter names the
  element writes its colours, gradients and materials into.

A new ability is a row of data. A new *delivery* is the only thing that needs new C++.

---

## Where the AI hook fits

**Today the game turns a phrase into a recipe with a deterministic phrase book, not a model.** `ApplyPhrase` resolves the
typed text against `DA_Ruleset.PhraseBook` (exact match first, then the longest row whose words all appear), and the
recipe is validated and clamped like any other. The ability path never waits on anything it cannot explain.

A separate intent model exists in `Tools/intent_model/` and is **not connected to the game**. It was built against the
retired three-token vocabulary, before abilities became recipes, and cannot express a recipe; reconnecting it means
retraining. What is true of it:

- Measured on a 588-row corpus at confidence floor 0.50, with the served three-token vocabulary: **0.980 token set /
  0.971 intent as played** (checkpoint P45), residual 18 rows. Quote the floor and the vocabulary with any figure.
- Four layers answer in order: exclusion rules, clause handling, the model, and a keyword fallback on an empty answer.
  The fallback lived in the game client and was deleted with the token layer.
- The exam files are fixed and hash-checked, so every published number stays comparable.

`Docs/IntentModelTutorial.md` walks the model from corpus to checkpoint (up to P40); `Tools/intent_model/README.md` has
the operating rules and the later measurements.

---

## Controls

| Key | Action |
| --- | --- |
| `1` | Ability slot 1 |
| `2` | Ability slot 2 |
| `3` | Ability slot 3 |
| `Tab` | Rule panel — type a phrase, press Send |
| `F3` | Toggle the shared framing camera |
| `WASD` / mouse | Move / look |

---

## What is proven, and what is not

**Proven.** Recipe replication on a genuine two-client listen-server PIE; a server-decided outcome with a cosmetic on
both machines; the HUD readout showing the cast recipe on the non-host client; a projectile that reaches its target from
behind the shared framing camera; 14/14 automation tests over the ruleset, the phrase book and the asset tables.

**Built but not yet seen.** The `Form` mechanism for a spiked projectile compiles and the lookup is in place, but no form
row is authored (it needs a mesh and material) and it has not been played.

**Not done, and known.** `Melee` and `Placed` have enum values, cosmetics rows and no implementation. There is no GAS —
activation, cooldown and tags are hand-rolled on purpose (see the brief, decision 2). The HUD has no cooldown readout.
The projectile lock-on assumes exactly one other player and would need a target-selection rule beyond two players.

---

## Where the detail lives

| Document | What is in it |
| --- | --- |
| `Docs/ProjectGuide.md` | **Start here.** Current architecture, file map, data assets, working rules, known issues |
| `Docs/BuildJournal.md` | The build as a tutorial: every system explained file by file, and every bug with its cause and evidence |
| `Docs/Wishcraft Design Document and Agent Brief.md` | The brief this was built to — scope, decisions and their costs, working rules |
| `Docs/Wishcraft_Design_AsBuilt_v2.md` | What the design became once it met the engine (its ability model is superseded; see the banner in that file) |
| `Docs/IntentModelTutorial.md` | Corpus, training, checkpoint and evaluation for the intent layer |
| `Docs/Phase1_RecipeDataModel.md` | The recipe data model on its own, before anything was built on it |

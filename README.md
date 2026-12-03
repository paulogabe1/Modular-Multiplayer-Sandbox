# WishCraft

**Type a rule, and the match changes.**

WishCraft is a two-player arena game built in Unreal Engine 5.8. Instead of picking from a fixed list of powers, you write what you want in plain English and a local machine learning model builds the ability with predefined modules and functionality. Typing "fireballs", "turn invisible" or "ice shield" becomes a real ability for both players for the rest of the match.

## How it plays

- Two players fight in an arena. One hosts, the other joins.
- Each player has three ability slots, on keys `1`, `2` and `3`.
- Press `Tab` to open the rule panel, type a sentence and send it. The ability it describes goes into your next free slot.
- Defeat the other player to score a point. A match runs a set number of rounds (three by default), and the first player
  to win a majority of them takes the match.

## Abilities

An ability is built from four parts:

| Part | Options |
| --- | --- |
| Element | None, Fire, Water, Ice |
| Delivery | Projectile (fired at the opponent), Self (applied to you) |
| Shape | Single target, Cone, Orb (area) |
| Effects | Damage, Burn / Slow / Wet / Poison, Shield, Speed change, Knockback, Invisibility |

Modularity and the ability to create abilities is the key concept of the game, therefore, an ability can combine effects, so a fire projectile can do damage and set the target alight. Each element has its own colours and parameters used to build the niagara vfx (from template niagara vfx assets) on the fly for the requested ability

Every ability is checked against limits set in the game's data, so a typed rule can never be stronger than the game allows.

## Controls

| Key | Action |
| --- | --- |
| `1` `2` `3` | Cast the ability in that slot |
| `Tab` | Open the rule panel |
| `F3` | Toggle the shared framing camera |
| `WASD` / mouse | Move / look |

## Running it

**Requirements:** Unreal Engine 5.8, and Python 3.12 for the sentence service.

1. Open `WishCraft.uproject`. The game starts from `Lvl_FrontEnd`.
2. Set up the sentence service once, from the project folder:

   ```
   uv venv --python 3.12 .venv
   uv pip install -r Tools\intent_model\requirements.txt
   ```

3. Play. The game starts the service itself (`Tools/intent_model/run_service.bat`), or you can run that file by hand.
   It listens on `127.0.0.1:8077`.

If the service is not running, typed rules fall back to a built-in phrase book of common abilities, so the game still works.

## How sentences become abilities

A small language model trained for this project (`Tools/intent_model/`) reads your sentence and picks the element,
delivery, shape and effects it describes. It never chooses numbers: the game fills those in from its own data and rejects
anything outside the allowed ranges.

## Not done yet

- Melee and placed (trap-style) abilities exist as options but have no behaviour yet.
- The HUD has no cooldown display.
- Targeting assumes exactly two players.

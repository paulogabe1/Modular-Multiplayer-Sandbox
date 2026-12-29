# WishCraft

**Type a rule, and the match changes.**

WishCraft is a two-player arena game built in Unreal Engine 5.9. Instead of picking from a fixed list of powers, you write what you want in plain English and a local machine learning model builds the ability with predefined modules and functionality. Typing "fireballs", "turn invisible" or "ice shield" becomes a real ability for both players for the rest of the match.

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
| Left mouse | Start or continue the sword combo |
| `1` `2` `3` | Cast the ability in that slot |
| `Tab` | Open the rule panel |
| `F3` | Toggle the shared framing camera (two-player matches only) |
| `Esc` | Pause menu: Resume, Options, Leave Match. Closes an open Options panel first |
| `WASD` / mouse | Move / look |

The shared framing camera frames both duelists, so it only takes over the view when exactly two players are in the
match. With one player, or more than two, every screen uses the third-person follow camera, and aiming follows that
camera too.

See [Mover Cast Animation](Docs/CastAnimation.md) for the playable character's cast setup and tuning.
For combo authoring, Combo Window slowdown, blade traces, and the two MegaCombo6 movement variants, see [Sword Combat](Docs/SwordCombat.md).

The pause menu freezes the game only when you are playing alone. In an online match it is an overlay and the match
keeps running.

## Running it

**Requirements:** Unreal Engine 5.9, and Python 3.12 for the sentence service.

1. Open `WishCraft.uproject`. The game starts from `Lvl_FrontEnd`.
2. Set up the sentence service once, from the project folder:

   ```
   uv venv --python 3.12 .venv
   uv pip install -r Tools\intent_model\requirements.txt
   ```

3. Play. The title menu offers Start Game, Options and Exit, and starts loading the model in the background (the
   small indicator in the corner). Start Game opens the Host / Join panel. After you host or join, a loading screen
   shows one tip at a time (a new one every 2 seconds) above a progress bar, and the match starts as soon as the model
   is ready. The game starts the service itself (`Tools/intent_model/run_service.bat`), or you can run that file by
   hand. It listens on `127.0.0.1:8077`.

If the service is not running, typed rules fall back to a built-in phrase book of common abilities, so the game still
works. When the launcher file is missing altogether, the Host / Join panel says "Model not active - using the
fallback."

### Packaged build

Package from **Platforms > Windows > Package Project**. The packaging settings are already in `Config/DefaultGame.ini`:
Shipping configuration, cooking `Lvl_FrontEnd`, `Lvl_ThirdPerson`, `Lvl_Arena` and `Lvl_ArenaDressed`.

The sentence service ships with the build. `WishCraft.Build.cs` copies the files it needs at runtime (the Python
modules `serve.py` imports, `catalogue.json`, `recipe_labels.json`, `model.pt`, `model_recipes.pt`, `requirements.txt`,
`run_service.bat` and `setup_service.bat`) to `WishCraft/Binaries/Win64/Tools/intent_model/` inside the package, next
to the executable, which is where a packaged build looks for it. **Setup Model Service.bat** is copied to that same
folder, one level up beside the executable. Training data and old checkpoints are left out.

Python does not ship. The machine that **hosts** needs Python 3.12 with the packages in `requirements.txt` (only the
host needs it, because only the host can type rules). Run **Setup Model Service.bat**, which ships beside the game
executable, once on that machine:

```
Setup Model Service.bat
```

It downloads `uv`, creates the environment at `%LOCALAPPDATA%\WishCraft\intent_service\.venv`, installs
`requirements.txt`, then starts the service once and checks it answers. Nothing is written inside the game folder, so
a copied build stays portable. Pass `--silent` to run it without prompts.

`run_service.bat` picks the first Python it finds:

1. the project's `.venv` (when run from the project),
2. a `.venv` next to `run_service.bat`,
3. the environment `Setup Model Service.bat` created in `%LOCALAPPDATA%`,
4. Python 3.12 through the `py` launcher,
5. `python` on the PATH.

In a package the service logs to `logs\intent_service.log` in that folder, falling back to
`%LOCALAPPDATA%\WishCraft\intent_service\logs`. Without a working Python, the build still plays and typed rules fall
back to the phrase book once the 90 second startup wait runs out.

Repackaging needs nothing beyond **Package Project**: the service files are copied by
`Source/WishCraft/WishCraft.Build.cs`, so a retrained `model_recipes.pt` or an edited `serve.py` is picked up on the
next package. Two things are manual. A **new** Python module that `serve.py` imports has to be added to `ServiceFiles`
in that file, and a changed `requirements.txt` needs the `%LOCALAPPDATA%` environment deleted so the setup script
rebuilds it.

## How sentences become abilities

A small language model trained for this project (`Tools/intent_model/`) reads your sentence and picks the element,
delivery, shape and effects it describes. It never chooses numbers: the game fills those in from its own data and rejects
anything outside the allowed ranges.

## Not done yet

- Melee and placed (trap-style) delivery for typed abilities have no behaviour yet.
- The HUD has no cooldown display.
- The shared camera and its lock-on aim need exactly two players; any other count uses the third-person camera.
- On the title screen, `Esc` does not close the Options panel; use its Back button.
- The Options panel is a placeholder with a Back button and no settings yet.

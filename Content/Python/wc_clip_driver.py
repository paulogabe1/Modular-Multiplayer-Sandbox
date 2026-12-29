"""Closed-loop two-player driver for recording WishCraft match clips in PIE.

Run inside the editor's Python interpreter. It registers a Slate post-tick callback
that reads both PIE worlds each game tick and feeds analog movement, jumps and ability
casts through the same gameplay components the players use.
"""

import math
import random
import time
import traceback

import unreal

WORLD_PATHS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ThirdPerson.Lvl_ThirdPerson",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ThirdPerson.Lvl_ThirdPerson",
)
MOVE_ACTION_PATH = "/Game/GASP/Input/IA_Move"
SPRINT_ACTION_PATH = "/Game/GASP/Input/IA_Sprint"
RAGDOLL_ACTION_PATH = "/Game/GASP/Input/IA_TriggerRagdoll"
LOCAL_PLAYER_PATH = "/Engine/Transient.UnrealEdEngine_0:LocalPlayer_%d"
DEFAULT_RECIPE_COOLDOWN = 3.0
MIN_PLAYER_DISTANCE = 500.0
REPULSE_BUFFER = 140.0
CAST_SPACING = 0.5
# Consecutive casts by the same player wait longer than a swap between the two players.
SAME_PLAYER_CAST_SPACING = 1.0
SHIELD_COOLDOWN_SCALE = 2.0
# The phrasebook shield has an 8 s cooldown, so a doubled shield cooldown is 16 s.
# Composed shields come from the model with the default 3 s recipe cooldown; the floor
# keeps the same doubled 16 s recast cadence as before without touching active duration.
SHIELD_RECAST_FLOOR = 8.0 * SHIELD_COOLDOWN_SCALE
ORBIT_MIN_RADIUS = 296.0
ORBIT_MAX_RADIUS = 328.0
RING_EXIT_RADIUS = ORBIT_MAX_RADIUS + 17.0
RECOVERY_ENTER_RADIUS = 420.0
JUMP_SETTLE_DELAY = 1.6
CENTER_X = 0.0
CENTER_Y = 0.0

# Ramp-to-ramp loops around the two open lower-floor quadrants. Each waypoint is
# (x, y, arrive_radius, sprint_on_approach, input_intensity).
ROUTES = {
    "N_W": (
        (0.0, 300.0, 95.0, False, 1.0),
        (0.0, 500.0, 82.0, False, 1.0),
        (0.0, 660.0, 78.0, True, 1.0),
        (0.0, 840.0, 82.0, True, 1.0),
        (-180.0, 1010.0, 100.0, False, 0.95),
        (-500.0, 1020.0, 105.0, False, 0.95),
        (-790.0, 900.0, 105.0, False, 0.95),
        (-980.0, 640.0, 105.0, False, 0.95),
        (-1030.0, 360.0, 105.0, False, 0.95),
        (-930.0, 120.0, 95.0, False, 0.95),
        (-820.0, 0.0, 80.0, True, 1.0),
        (-660.0, 0.0, 78.0, True, 1.0),
        (-500.0, 0.0, 80.0, True, 1.0),
        (-300.0, 0.0, 95.0, False, 1.0),
    ),
    "W_N": (
        (-300.0, 0.0, 95.0, False, 1.0),
        (-500.0, 0.0, 82.0, False, 1.0),
        (-660.0, 0.0, 78.0, True, 1.0),
        (-840.0, 0.0, 82.0, True, 1.0),
        (-1010.0, 180.0, 100.0, False, 0.95),
        (-1040.0, 460.0, 105.0, False, 0.95),
        (-930.0, 760.0, 105.0, False, 0.95),
        (-680.0, 970.0, 105.0, False, 0.95),
        (-350.0, 1020.0, 100.0, False, 0.95),
        (0.0, 850.0, 82.0, False, 1.0),
        (0.0, 660.0, 78.0, True, 1.0),
        (0.0, 500.0, 80.0, True, 1.0),
        (0.0, 300.0, 95.0, False, 1.0),
    ),
    "S_E": (
        (0.0, -300.0, 95.0, False, 1.0),
        (0.0, -500.0, 82.0, False, 1.0),
        (0.0, -660.0, 78.0, True, 1.0),
        (0.0, -840.0, 82.0, True, 1.0),
        (180.0, -1010.0, 100.0, False, 0.95),
        (500.0, -1020.0, 105.0, False, 0.95),
        (790.0, -900.0, 105.0, False, 0.95),
        (980.0, -640.0, 105.0, False, 0.95),
        (1030.0, -360.0, 105.0, False, 0.95),
        (930.0, -120.0, 95.0, False, 0.95),
        (820.0, 0.0, 80.0, True, 1.0),
        (660.0, 0.0, 78.0, True, 1.0),
        (500.0, 0.0, 80.0, True, 1.0),
        (300.0, 0.0, 95.0, False, 1.0),
    ),
    "E_S": (
        (300.0, 0.0, 95.0, False, 1.0),
        (500.0, 0.0, 82.0, False, 1.0),
        (660.0, 0.0, 78.0, True, 1.0),
        (840.0, 0.0, 82.0, True, 1.0),
        (1010.0, -180.0, 100.0, False, 0.95),
        (1040.0, -460.0, 105.0, False, 0.95),
        (930.0, -760.0, 105.0, False, 0.95),
        (680.0, -970.0, 105.0, False, 0.95),
        (350.0, -1020.0, 100.0, False, 0.95),
        (0.0, -850.0, 82.0, False, 1.0),
        (0.0, -660.0, 78.0, True, 1.0),
        (0.0, -500.0, 80.0, True, 1.0),
        (0.0, -300.0, 95.0, False, 1.0),
    ),
}

_S = None


def _valid(obj):
    return obj is not None and unreal.SystemLibrary.is_valid(obj)


def _clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def _wrap_angle(a):
    while a > math.pi:
        a -= 2.0 * math.pi
    while a < -math.pi:
        a += 2.0 * math.pi
    return a


def _orbit_wobble(params, i, u):
    p0, p1, p2, p3 = params["phases"][i]
    return (0.25 * math.sin(1.60 * u + p2) + 0.10 * math.sin(2.50 * u + p3)
            + 0.06 * math.sin(0.41 * u + p0))


def _orbit_lead(params, i, u):
    p0, p1, p2, p3 = params["phases"][i]
    return 0.30 + 0.06 * math.sin(1.05 * u + p1)


def _anchor_orbit_pair(s, i, now, phi):
    orbit_angles = s.get("orbit_angles")
    if orbit_angles is None:
        return
    u = now - s["t0"]
    params = s["params"]
    own = _orbit_wobble(params, i, u) + _orbit_lead(params, i, u)
    other = _orbit_wobble(params, 1 - i, u) + _orbit_lead(params, 1 - i, u)
    orbit_angles[i] = _wrap_angle(phi - own)
    orbit_angles[1 - i] = _wrap_angle(orbit_angles[i] + math.pi + own - other)


def _find_component(pawn, class_name):
    try:
        for comp in pawn.get_components_by_class(unreal.ActorComponent):
            if comp.get_class().get_name() == class_name:
                return comp
    except Exception:
        pass
    return None


def _inspect_recipes(recipe_comp):
    """Read the live loadout so casting works with any randomized three-slot kit."""
    info = {
        "count": 0,
        "slots": [],
        "cooldowns": [],
        "shield_slots": [],
        "shield_recast": {},
        "shield_durations": {},
    }
    if recipe_comp is None:
        return info
    try:
        recipes = recipe_comp.get_editor_property("Recipes")
    except Exception:
        try:
            recipes = recipe_comp.get_editor_property("recipes")
        except Exception:
            recipes = []
    if not recipes:
        return info
    for slot, recipe in enumerate(recipes):
        try:
            cooldown = float(recipe.get_editor_property("cooldown"))
        except Exception:
            cooldown = DEFAULT_RECIPE_COOLDOWN
        cooldown = max(0.5, cooldown)
        try:
            element = str(recipe.get_editor_property("element"))
        except Exception:
            element = ""
        try:
            delivery = str(recipe.get_editor_property("delivery"))
        except Exception:
            delivery = ""
        try:
            shape = str(recipe.get_editor_property("shape"))
        except Exception:
            shape = ""
        try:
            form = str(recipe.get_editor_property("form"))
        except Exception:
            form = ""
        try:
            display_name = str(recipe.get_editor_property("display_name"))
        except Exception:
            display_name = ""
        effects = []
        is_shield = False
        shield_duration = 0.0
        try:
            effect_list = recipe.get_editor_property("effects")
        except Exception:
            effect_list = []
        for effect in effect_list:
            try:
                effect_type = str(effect.get_editor_property("effect_type"))
            except Exception:
                effect_type = ""
            try:
                duration = float(effect.get_editor_property("duration"))
            except Exception:
                duration = 0.0
            try:
                amount = float(effect.get_editor_property("amount"))
            except Exception:
                amount = 0.0
            effects.append({
                "type": effect_type,
                "duration": round(duration, 3),
                "amount": round(amount, 3),
            })
            if "ABSORB" in effect_type.upper():
                is_shield = True
                shield_duration = max(shield_duration, duration)
        is_projectile = "PROJECTILE" in delivery.upper()
        effective_cooldown = cooldown
        if is_shield:
            effective_cooldown = max(cooldown * SHIELD_COOLDOWN_SCALE, SHIELD_RECAST_FLOOR)
            info["shield_slots"].append(slot)
            info["shield_recast"][slot] = round(effective_cooldown, 3)
            info["shield_durations"][slot] = round(shield_duration, 3)
        info["cooldowns"].append(round(effective_cooldown, 3))
        info["slots"].append({
            "slot": slot,
            "display_name": display_name,
            "element": element,
            "delivery": delivery,
            "shape": shape,
            "form": form,
            "is_projectile": is_projectile,
            "is_shield": is_shield,
            "authored_cooldown": round(cooldown, 3),
            "effective_cooldown": round(effective_cooldown, 3),
            "shield_duration": round(shield_duration, 3),
            "effects": effects,
        })
    info["count"] = len(info["slots"])
    return info


def _find_input_sub(world):
    try:
        wpath = world.get_path_name()
    except Exception:
        return None
    # LocalPlayer object numbers keep counting up for the life of the editor process, so a
    # session that has had many PIE launches can have LocalPlayer objects well past index 64.
    for k in range(2048):
        lp = unreal.find_object(None, LOCAL_PLAYER_PATH % k)
        if lp is None:
            continue
        try:
            lw = lp.get_world()
            if lw is not None and lw.get_path_name() == wpath:
                return unreal.get_local_player_subsystem(lp, unreal.EnhancedInputLocalPlayerSubsystem)
        except Exception:
            continue
    return None


def _inject_move(s, bot, dx, dy):
    i = bot["index"]
    sub = s["subs"][i]
    act = s["move_action"]
    if sub is None or act is None:
        if "move: no input subsystem for player %d" % i not in s["errors"]:
            s["errors"].append("move: no input subsystem for player %d" % i)
        return
    pc = s["pcs"][i]
    yaw = 0.0
    if pc is not None:
        try:
            vp = pc.get_player_view_point()
            yaw = float(vp[1].yaw)
        except Exception:
            pass
    # A zero vector is injected too: one-shot injection otherwise leaves the last
    # stick direction held by the pawn after a death or after the match ends.
    mag = math.hypot(dx, dy)
    if mag < 1e-4:
        dx, dy = 0.0, 0.0
    elif mag > 1.0:
        dx /= mag
        dy /= mag
    rad = math.radians(yaw)
    c = math.cos(rad)
    sn = math.sin(rad)
    local_x = dx * c + dy * sn
    local_y = -dx * sn + dy * c
    try:
        sub.inject_input_vector_for_action(act, unreal.Vector(local_y, local_x, 0.0), [], [])
    except Exception as exc:
        if len(s["errors"]) < 10:
            s["errors"].append("move: " + str(exc))


def _set_sprint(s, bot, on):
    on = bool(on)
    if bool(bot.get("sprinting", False)) == on:
        return
    i = bot["index"]
    sub = s["subs"][i]
    act = s.get("sprint_action")
    if sub is None or act is None:
        if "sprint: no input subsystem for player %d" % i not in s["errors"]:
            s["errors"].append("sprint: no input subsystem for player %d" % i)
        return
    try:
        value = unreal.InputActionValue(1.0 if on else 0.0, 0.0, 0.0, unreal.InputActionValueType.BOOLEAN)
        sub.inject_input_for_action(act, value, [], [])
        bot["sprinting"] = on
        s["events"].append([round(s.get("now", 0.0), 3), "sprint", i, on])
    except Exception as exc:
        if len(s["errors"]) < 10:
            s["errors"].append("sprint: " + str(exc))


def _clear_all_inputs(s):
    for bot in s.get("bots", []):
        if bot is None:
            continue
        try:
            _inject_move(s, bot, 0.0, 0.0)
        except Exception:
            pass
        try:
            _set_sprint(s, bot, False)
        except Exception:
            pass


def _press_ragdoll(s, i, on):
    sub = s["subs"][i]
    act = s.get("ragdoll_action")
    if sub is None or act is None:
        return
    try:
        value = unreal.InputActionValue(1.0 if on else 0.0, 0.0, 0.0, unreal.InputActionValueType.BOOLEAN)
        sub.inject_input_for_action(act, value, [], [])
    except Exception as exc:
        if len(s["errors"]) < 10:
            s["errors"].append("ragdoll: " + str(exc))


def _hide_sword(pawn):
    try:
        for comp in pawn.get_components_by_class(unreal.StaticMeshComponent):
            if comp.get_name() == "Sword":
                comp.modify()
                comp.set_visibility(False, True)
    except Exception:
        pass


def _hide_swords_in_world(world):
    try:
        for pawn in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Pawn):
            _hide_sword(pawn)
    except Exception:
        pass


def _hide_swords(worlds):
    for world in worlds:
        _hide_swords_in_world(world)


def _read_kills(gs, host_state_name):
    host_kills = 0
    total = 0
    try:
        scores = gs.get_editor_property("scores")
    except Exception:
        return 0, 0
    if not scores:
        return 0, 0
    for entry in scores:
        try:
            kills = int(entry.kills)
            player = entry.player
        except Exception:
            try:
                kills = int(entry.get_editor_property("kills"))
                player = entry.get_editor_property("player")
            except Exception:
                continue
        total += kills
        if player is not None and player.get_name() == host_state_name:
            host_kills += kills
    return host_kills, total - host_kills


def _policy(winner):
    fast = {"delay": (0.03, 0.08, 0.08), "init": (0.10, 0.25, 0.20)}
    slow = {"delay": (1.25, 1.60, 0.45), "init": (0.55, 0.85, 0.60)}
    return [fast, slow] if winner == 0 else [slow, fast]


def _make_bot(pawn, index, now, policy, warm=True):
    bot = {
        "index": index,
        "pawn": pawn,
        "warm": warm,
        "health": pawn.get_component_by_class(unreal.HealthComponent),
        "recipe": pawn.get_component_by_class(unreal.RecipeAbilityComponent),
        "mover": _find_component(pawn, "CharacterMoverComponent"),
        "last_input": (0.0, 0.0),
          "last_cast_time": -1.0e9,
        "jump_error_logged": False,
        "dead_notified": False,
        "round_reset_round": -1,
        "alive": True,
          "mode": "orbit",
          "route": None,
          "route_name": None,
          "wp": 0,
          "excursion_started": 0.0,
          "sprinting": False,
          "sprint_until": 0.0,
          "next_sprint": now + (3.4 if index == 0 else 5.8) + random.random() * 1.6,
    }
    bot["loadout"] = _inspect_recipes(bot["recipe"])
    bot["slot_count"] = max(1, bot["loadout"]["count"])
    bot["slot_cooldowns"] = list(bot["loadout"]["cooldowns"]) or [DEFAULT_RECIPE_COOLDOWN] * 3
    while len(bot["slot_cooldowns"]) < 3:
        bot["slot_cooldowns"].append(DEFAULT_RECIPE_COOLDOWN)
    bot["shield_slots"] = set(bot["loadout"]["shield_slots"])
    bot["shield_recast"] = dict(bot["loadout"]["shield_recast"])
    _reset_bot_timers(bot, now, policy)
    return bot


def _reset_bot_timers(bot, now, policy):
    init = policy[bot["index"]]["init"]
    bot["next_cast"] = [now + init[min(slot, len(init) - 1)] for slot in range(3)]
    bot["next_jump"] = now + (1.2 if bot["index"] == 0 else 1.8) + random.random() * 0.8
    bot["last_input"] = (0.0, 0.0)
    bot["round_reset_time"] = now


def _bot_pawn(bot):
    if bot is None:
        return None
    pawn = bot.get("pawn")
    if not _valid(pawn):
        return None
    return pawn


def _begin_excursion(s, bot, now):
    i = bot["index"]
    name = ("N_W", "W_N")[i % 2]
    pawn = _bot_pawn(bot)
    if pawn is not None:
        loc = pawn.get_actor_location()
        phi = math.atan2(loc.y - CENTER_Y, loc.x - CENTER_X)
        bases = (("N_W", 0.5 * math.pi), ("W_N", math.pi),
                 ("S_E", -0.5 * math.pi), ("E_S", 0.0))
        best_diff = None
        for candidate, ang in bases:
            diff = abs(_wrap_angle(phi - ang))
            if best_diff is None or diff < best_diff:
                best_diff = diff
                name = candidate
    _set_sprint(s, bot, False)
    bot["mode"] = "excursion"
    bot["route"] = ROUTES[name]
    bot["route_name"] = name
    bot["wp"] = 0
    bot["excursion_started"] = now
    s["last_excursion_start"] = now
    s["excursion_next"][i] = now + s["rng"].uniform(14.0, 19.0)
    s["events"].append([round(now, 3), "excursion_start", i, name])


def _finish_excursion(s, bot, now, timeout=False):
    i = bot["index"]
    _set_sprint(s, bot, False)
    pawn = _bot_pawn(bot)
    if pawn is not None:
        loc = pawn.get_actor_location()
        phi = math.atan2(loc.y - CENTER_Y, loc.x - CENTER_X)
        _anchor_orbit_pair(s, i, now, phi)
    bot["mode"] = "orbit"
    bot["recovering"] = False
    bot["ring_settled"] = False
    bot["recovery_exit_time"] = now
    bot["route"] = None
    bot["route_name"] = None
    bot["wp"] = 0
    s["excursion_next"][i] = now + s["rng"].uniform(12.5, 17.5)
    bot["next_sprint"] = now + s["rng"].uniform(2.5, 4.5)
    s["events"].append([round(now, 3), "excursion_timeout" if timeout else "excursion_end", i])


def _maybe_start_excursion(s, bot, other_bot, now):
    if bot.get("mode", "orbit") != "orbit":
        return
    if bot.get("recovering", False):
        return
    i = bot["index"]
    if now < s["excursion_next"][i]:
        return
    if other_bot is None or not other_bot.get("alive", False):
        return
    if other_bot.get("mode", "orbit") == "excursion":
        return
    if now - bot.get("round_reset_time", now) < 1.1:
        return
    if now - s.get("last_excursion_start", -99.0) < 2.4:
        return
    _begin_excursion(s, bot, now)


def _steer(s, bot, other_pos, now, gdt, params):
    pawn = _bot_pawn(bot)
    if pawn is None:
        return None
    loc = pawn.get_actor_location()
    i = bot["index"]
    u = now - s["t0"]
    other_bot = s["bots"][1 - i] if "bots" in s else None
    _maybe_start_excursion(s, bot, other_bot, now)
    mode = bot.get("mode", "orbit")
    intensity = 1.0
    recovery = False
    route_name = None
    angle = 0.0

    if mode == "excursion":
        route = bot.get("route")
        if not route:
            _finish_excursion(s, bot, now)
            mode = "orbit"
        elif now - bot.get("excursion_started", now) > 14.0:
            _finish_excursion(s, bot, now, timeout=True)
            mode = "orbit"
        else:
            tx, ty, arrive, sprint_on, intensity = route[bot["wp"]]
            if math.hypot(tx - loc.x, ty - loc.y) < max(arrive, 135.0):
                if bot["wp"] < len(route) - 1:
                    bot["wp"] += 1
                    tx, ty, arrive, sprint_on, intensity = route[bot["wp"]]
                else:
                    _finish_excursion(s, bot, now)
                    mode = "orbit"
            if mode == "excursion":
                _set_sprint(s, bot, bool(sprint_on))
                target_x, target_y = tx, ty
                dx = tx - loc.x
                dy = ty - loc.y
                dist_target = math.hypot(dx, dy)
                if dist_target > 1.0:
                    dx /= dist_target
                    dy /= dist_target
                else:
                    dx, dy = 0.0, 0.0
                route_name = bot.get("route_name")

    if mode == "orbit":
        other_in_excursion = other_bot is not None and other_bot.get("mode") == "excursion"
        if bot.get("sprinting", False) and (not other_in_excursion or now >= bot.get("sprint_until", 0.0)):
            _set_sprint(s, bot, False)
        if (not bot.get("sprinting", False)) and other_in_excursion and now >= bot.get("next_sprint", 1.0e18):
            _set_sprint(s, bot, True)
            duration = s["rng"].uniform(1.35, 2.15)
            bot["sprint_until"] = now + duration
            bot["next_sprint"] = now + duration + s["rng"].uniform(4.5, 7.5)

        omega = params["omega"]
        p0, p1, p2, p3 = params["phases"][i]
        radius = (params["base_radius"] + 34.0 * math.sin(1.25 * u + p0) + 12.0 * math.sin(2.2 * u + p1)
                  + 44.0 * (0.5 + 0.5 * math.sin(0.58 * u + p2 + 0.7)))
        radius = _clamp(radius, ORBIT_MIN_RADIUS, ORBIT_MAX_RADIUS)
        s["orbit_angles"][i] = _wrap_angle(s["orbit_angles"][i] + omega * gdt)
        angle = s["orbit_angles"][i] + _orbit_wobble(params, i, u)
        lead = _orbit_lead(params, i, u) + (0.16 if bot.get("sprinting", False) else 0.0)
        other_in_excursion = (other_pos is not None and other_bot is not None
                              and other_bot.get("mode") == "excursion")
        other_recovering = (other_pos is not None and other_bot is not None
                            and other_bot.get("recovering", False))
        other_alive = other_bot is not None and other_bot.get("alive", False)
        if other_in_excursion or other_recovering:
            angle = math.atan2(other_pos[1] - CENTER_Y, other_pos[0] - CENTER_X) + math.pi
            lead = 0.0
            radius = ORBIT_MAX_RADIUS
        elif not other_alive and s["spawn_angles"][1 - i] is not None:
            angle = _wrap_angle(s["spawn_angles"][1 - i] + math.pi)
            lead = 0.0
            radius = ORBIT_MAX_RADIUS
            s["orbit_angles"][i] = angle
        was_recovering = bot.get("recovering", False)
        rx0 = loc.x - CENTER_X
        ry0 = loc.y - CENTER_Y
        rc0 = math.hypot(rx0, ry0)
        radial_vel = 0.0
        prev_radial = bot.get("radial_state")
        if prev_radial is not None:
            prev_rc, prev_now = prev_radial
            pdt_prev = now - prev_now
            if 1e-3 < pdt_prev < 0.5:
                radial_vel = (rc0 - prev_rc) / pdt_prev
        if rc0 > 1.0:
            bot["radial_state"] = (rc0, now)
        if was_recovering:
            recovery = (rc0 > RING_EXIT_RADIUS) or (loc.z < 250.0)
        else:
            recovery = (rc0 > RECOVERY_ENTER_RADIUS) or (loc.z < 250.0)
        if recovery:
            if abs(rx0) >= abs(ry0):
                sign = 1.0 if rx0 >= 0.0 else -1.0
                ent_x, ent_y = CENTER_X + 660.0 * sign, CENTER_Y
                top_x, top_y = CENTER_X + 300.0 * sign, CENTER_Y
                on_axis = abs(ry0 - CENTER_Y) < 100.0 and (rx0 - CENTER_X) * sign > 250.0
            else:
                sign = 1.0 if ry0 >= 0.0 else -1.0
                ent_x, ent_y = CENTER_X, CENTER_Y + 660.0 * sign
                top_x, top_y = CENTER_X, CENTER_Y + 300.0 * sign
                on_axis = abs(rx0 - CENTER_X) < 100.0 and (ry0 - CENTER_Y) * sign > 250.0
            if on_axis or math.hypot(loc.x - ent_x, loc.y - ent_y) < 110.0:
                target_x, target_y = top_x, top_y
                d_top = math.hypot(loc.x - top_x, loc.y - top_y)
                intensity = _clamp(d_top / 170.0, 0.32, 1.0)
            else:
                target_x, target_y = ent_x, ent_y
                intensity = 1.0
        else:
            if was_recovering:
                bot["recovery_exit_time"] = now
                _anchor_orbit_pair(s, i, now, math.atan2(ry0, rx0))
                if not (other_in_excursion or other_recovering):
                    angle = s["orbit_angles"][i] + _orbit_wobble(params, i, u)
                    lead = _orbit_lead(params, i, u) + (0.16 if bot.get("sprinting", False) else 0.0)
            target_x = CENTER_X + radius * math.cos(angle + lead)
            target_y = CENTER_Y + radius * math.sin(angle + lead)
        bot["recovering"] = recovery
        bot["ring_settled"] = ((not recovery) and (ORBIT_MIN_RADIUS - 24.0 <= rc0 <= ORBIT_MIN_RADIUS + 14.0)
                               and (abs(radial_vel) < 90.0)
                               and (now - bot.get("recovery_exit_time", -1.0e9) >= JUMP_SETTLE_DELAY))
        dx = target_x - loc.x
        dy = target_y - loc.y
        dist_target = math.hypot(dx, dy)
        if dist_target > 1.0:
            dx /= dist_target
            dy /= dist_target
        else:
            dx, dy = 0.0, 0.0
        if not recovery:
            intensity = _clamp(0.45 + dist_target / 280.0, 0.45, 1.0)

    if other_pos is not None:
        ox = loc.x - other_pos[0]
        oy = loc.y - other_pos[1]
        od = math.hypot(ox, oy)
        repulse_weight = 1.6 if mode == "orbit" else 1.4
        if 1.0 < od < MIN_PLAYER_DISTANCE + REPULSE_BUFFER:
            push = (1.0 + (MIN_PLAYER_DISTANCE + REPULSE_BUFFER - od) / 120.0) * repulse_weight
            dx += ox / od * push
            dy += oy / od * push

    # Damp radial momentum around the orbit ring so the pair settles on the
    # ring instead of swinging between the centre and the ramp edges.
    if mode == "orbit":
        if radial_vel != 0.0 and rc0 > 1.0:
            damp = _clamp(radial_vel * 0.0026, -0.9, 0.9)
            dx -= rx0 / rc0 * damp
            dy -= ry0 / rc0 * damp

    # Never leave the raised centre platform or cut inside the orbit ring.
    if mode == "orbit" and not recovery:
        rx = loc.x - CENTER_X
        ry = loc.y - CENTER_Y
        rc = math.hypot(rx, ry)
        if rc > 1.0:
            nx = rx / rc
            ny = ry / rc
            if rc > 340.0:
                outward = dx * nx + dy * ny
                if outward > 0.0:
                    dx -= nx * outward
                    dy -= ny * outward
            if rc > 380.0:
                pull = min(1.0, (rc - 380.0) / 100.0) * 1.8
                dx -= nx * pull
                dy -= ny * pull
            if rc < ORBIT_MIN_RADIUS + 4.0:
                inward = -(dx * nx + dy * ny)
                if inward > 0.0:
                    dx += nx * inward
                    dy += ny * inward
                pull_in = min(1.0, (ORBIT_MIN_RADIUS + 4.0 - rc) / 70.0) * 1.1
                dx += nx * pull_in
                dy += ny * pull_in
            if math.hypot(dx, dy) < 0.05:
                dx, dy = -ny, nx
    elif mode == "excursion":
        rx = loc.x - CENTER_X
        ry = loc.y - CENTER_Y
        rc = math.hypot(rx, ry)
        if 1.0 < rc < ORBIT_MIN_RADIUS + 4.0:
            nx = rx / rc
            ny = ry / rc
            inward = -(dx * nx + dy * ny)
            if inward > 0.0:
                dx += nx * inward
                dy += ny * inward
            pull_in = min(1.0, (ORBIT_MIN_RADIUS + 4.0 - rc) / 70.0) * 1.1
            dx += nx * pull_in
            dy += ny * pull_in

    dl = math.hypot(dx, dy)
    if dl < 1e-4:
        if math.hypot(*bot["last_input"]) > 1e-4:
            dx, dy = bot["last_input"]
        elif mode == "orbit":
            dx, dy = (math.cos(angle + 1.57), math.sin(angle + 1.57))
        else:
            dx, dy = 0.0, 0.0
    else:
        dx /= dl
        dy /= dl

    lx, ly = bot["last_input"]
    if abs(lx) + abs(ly) < 1e-5:
        lx, ly = dx, dy
    else:
        alpha = 1.0 - math.exp(-max(gdt, 0.008) * 14.0)
        lx += (dx - lx) * alpha
        ly += (dy - ly) * alpha
        ll = math.hypot(lx, ly)
        if ll > 1e-4:
            lx /= ll
            ly /= ll
        else:
            lx, ly = dx, dy
    bot["last_input"] = (lx, ly)

    _inject_move(s, bot, lx * intensity, ly * intensity)
    return (loc.x, loc.y, intensity, target_x, target_y, mode, route_name, bot.get("wp"))


def _try_jump(s, bot, now, interval):
    if now < bot["next_jump"]:
        return
    mover = bot["mover"]
    if mover is None:
        bot["next_jump"] = now + 2.0
        return
    try:
        if mover.is_on_ground():
            mover.jump()
            bot["next_jump"] = now + interval + random.random() * 0.9
            s["events"].append([round(now, 3), "jump", bot["index"]])
    except Exception as exc:
        if not bot["jump_error_logged"]:
            bot["jump_error_logged"] = True
            s["errors"].append("jump: " + str(exc))
        bot["next_jump"] = now + 10.0


def _try_casts(s, now, policy):
    if now < s.get("next_global_cast", -1.0e9):
        return
    best_key = None
    best_bot = None
    best_slot = None
    for bot in s["bots"]:
        if bot is None or not bot.get("alive", False):
            continue
        if not bot.get("warm", True):
            continue
        if now < bot.get("last_cast_time", -1.0e9) + SAME_PLAYER_CAST_SPACING:
            continue
        recipe = bot["recipe"]
        if recipe is None:
            continue
        for slot in range(min(3, bot.get("slot_count", 3))):
            if now < bot["next_cast"][slot]:
                continue
            if slot in bot.get("shield_slots", ()):
                shield_recast = bot.get("shield_recast", {}).get(slot, SHIELD_RECAST_FLOOR)
                last_shield = s.get("last_shield_cast", [-1.0e9, -1.0e9])[bot["index"]]
                if now < last_shield + shield_recast:
                    continue
            try:
                remaining = recipe.get_slot_cooldown_remaining(slot)
            except Exception:
                remaining = 0.0
            if remaining > 0.001:
                continue
            key = (bot["next_cast"][slot], bot["index"], slot)
            if best_key is None or key < best_key:
                best_key = key
                best_bot = bot
                best_slot = slot
    if best_bot is None:
        return
    try:
        best_bot["recipe"].request_activate_slot(best_slot)
        s["events"].append([round(now, 3), "cast", best_bot["index"], best_slot])
        s["casts"][best_bot["index"]][best_slot] += 1
    except Exception as exc:
        s["errors"].append("cast: " + str(exc))
    delay_list = policy[best_bot["index"]]["delay"]
    delay = delay_list[min(best_slot, len(delay_list) - 1)]
    cooldown = best_bot["slot_cooldowns"][best_slot]
    if best_slot in best_bot.get("shield_slots", ()):
        s.setdefault("last_shield_cast", [-1.0e9, -1.0e9])[best_bot["index"]] = now
    best_bot["last_cast_time"] = now
    best_bot["next_cast"][best_slot] = now + cooldown + delay + random.random() * 0.16
    s["next_global_cast"] = now + CAST_SPACING


def _sample(s, now, bots, kills, alive, hp, locs):
    if now - s["last_sample"] < 0.4:
        return
    s["last_sample"] = now
    x0 = locs[0][0] if locs[0] else 0.0
    y0 = locs[0][1] if locs[0] else 0.0
    z0 = locs[0][2] if locs[0] else 0.0
    x1 = locs[1][0] if locs[1] else 0.0
    y1 = locs[1][1] if locs[1] else 0.0
    z1 = locs[1][2] if locs[1] else 0.0
    row = [round(now, 3), kills[0], kills[1], alive[0], alive[1],
           round(hp[0], 1), round(hp[1], 1),
             round(x0), round(y0), round(x1), round(y1),
             round(z0), round(z1), round(time.time(), 3)]
    for k in (0, 1):
        try:
            row.append(round(float(s["pcs"][k].get_player_view_point()[1].yaw), 1))
        except Exception:
            row.append(0.0)
    for k in (0, 1):
        bot = s["bots"][k]
        if bot is not None:
            li = bot.get("last_input", (0.0, 0.0))
            row.append(round(li[0], 2))
            row.append(round(li[1], 2))
        else:
            row.append(0.0)
            row.append(0.0)
    s["samples"].append(row)
    if alive[0] and alive[1] and locs[0] and locs[1]:
        pair_distance = math.hypot(locs[0][0] - locs[1][0], locs[0][1] - locs[1][1])
        previous = s.get("min_pair_distance")
        if previous is None or pair_distance < previous:
            s["min_pair_distance"] = round(pair_distance, 1)
        if pair_distance < MIN_PLAYER_DISTANCE:
            s["below_min_samples"] = s.get("below_min_samples", 0) + 1
    if len(s["samples"]) > 1200:
        del s["samples"][:200]
    if len(s["events"]) > 1200:
        del s["events"][:200]
    if len(s["errors"]) > 12:
        del s["errors"][:6]


def _tick(dt):
    s = _S
    if s is None:
        return
    try:
        w0, w1 = s["worlds"]
        if not _valid(w0) or not _valid(w1):
            return
        gs0 = unreal.GameplayStatics.get_game_state(w0)
        if gs0 is None:
            return
        now = float(gs0.get_server_world_time_seconds())
        if now - s["last_tick"] < 1e-5:
            return
        gdt = max(0.0, min(0.1, now - s["last_tick"]))
        s["last_tick"] = now
        s["now"] = now

        kills = _read_kills(gs0, s["host_state_name"])
        s["kills"] = kills
        total_kills = kills[0] + kills[1]
        if total_kills > s["last_total_kills"]:
            s["last_total_kills"] = total_kills
            s["round_index"] = total_kills
            s["events"].append([round(now, 3), "kill", kills[0], kills[1]])
            s["policy"] = _policy(s["winners"][min(total_kills, len(s["winners"]) - 1)])

        winner = gs0.get_editor_property("match_winner")
        if winner is not None and not s["match_over"]:
            s["match_over"] = True
            s["match_over_time"] = now
            try:
                wname = winner.get_name()
            except Exception:
                wname = str(winner)
            s["winner_name"] = wname
            s["winner_index"] = 0 if wname == s["host_state_name"] else 1
            s["events"].append([round(now, 3), "match_over", s["winner_index"], kills[0], kills[1]])

        if s["max_game_seconds"] is not None and (now - s["t0"]) > s["max_game_seconds"] and not s["time_capped"]:
            s["time_capped"] = True
            s["events"].append([round(now, 3), "time_cap"])

        active = (not s["match_over"]) and (not s["time_capped"])
        policy = s["policy"]
        round_index = s["round_index"]

        alive = [False, False]
        hp = [0.0, 0.0]
        locs = [None, None]
        new_pawn_seen = False
        for i in range(2):
            world = w0 if i == 0 else w1
            pawn = unreal.GameplayStatics.get_player_pawn(world, 0)
            bot = s["bots"][i]
            if not _valid(pawn):
                alive[i] = False
                continue
            if bot is None or not _valid(bot["pawn"]) or bot["pawn"] != pawn:
                old_was_dead = bot is not None
                new_warm = (not old_was_dead) and round_index == 0
                bot = _make_bot(pawn, i, now, policy, new_warm)
                s["bots"][i] = bot
                if "loadouts" in s:
                    s["loadouts"][i] = bot.get("loadout")
                s["orbit_angles"][i] = None
                spawn_loc = pawn.get_actor_location()
                s["spawn_angles"][i] = math.atan2(spawn_loc.y - CENTER_Y, spawn_loc.x - CENTER_X)
                new_pawn_seen = True
                if s["started"]:
                    s["events"].append([round(now, 3), "spawn" if not old_was_dead else "respawn", i])
                if not new_warm:
                    s["events"].append([round(now, 3), "needs_warmup", i])
                    # A freshly respawned pawn resumes casting once its client-side state has
                    # settled; the wait is wall-clock because the take runs in slow motion.
                    bot["auto_warm_at"] = time.time() + 9.0
                    _press_ragdoll(s, i, True)
                    bot["ragdoll_down"] = True
                    bot["ragdoll_release_at"] = time.time() + 0.12
            hc = bot["health"]
            dead = True
            if hc is not None:
                try:
                    hp[i] = float(hc.get_health())
                    dead = bool(hc.is_dead()) or hp[i] <= 0.0
                except Exception:
                    dead = False
            bot["alive"] = not dead
            alive[i] = not dead
            loc = pawn.get_actor_location()
            locs[i] = (loc.x, loc.y, loc.z)
            if dead and not bot["dead_notified"]:
                bot["dead_notified"] = True
                _set_sprint(s, bot, False)
                _inject_move(s, bot, 0.0, 0.0)
                s["events"].append([round(now, 3), "death", i])
            if not dead and bot["round_reset_round"] != round_index:
                bot["round_reset_round"] = round_index
                _reset_bot_timers(bot, now, policy)
                s["events"].append([round(now, 3), "round_start", round_index])

        s["hp"] = hp
        s["alive"] = alive
        s["locs"] = locs
        s["round_index"] = round_index
        if new_pawn_seen or now >= s.get("next_sword_sweep", 0.0):
            _hide_swords(s["worlds"])
            s["next_sword_sweep"] = now + 1.0
        _sample(s, now, s["bots"], kills, alive, hp, locs)

        if s.get("auto_tag") and s["match_over"] and not s.get("auto_finished"):
            tail = s.get("auto_tail", 3.5)
            if now >= s["match_over_time"] + tail:
                s["auto_finished"] = True
                try:
                    import wc_take_ctl
                    wc_take_ctl.finish_take_from_tick(s["auto_tag"], s)
                except Exception as exc:
                    s["errors"].append("auto_finish: " + repr(exc))

        if not active:
            if not s.get("cleared", False):
                _clear_all_inputs(s)
                s["cleared"] = True
            return
        s["cleared"] = False

        params = s["params"]
        for i in range(2):
            bot = s["bots"][i]
            if bot is None:
                continue
            if bot.get("ragdoll_down") and time.time() >= bot.get("ragdoll_release_at", 0.0):
                _press_ragdoll(s, i, False)
                bot["ragdoll_down"] = False
            if bot.get("warm", True):
                continue
            auto_at = bot.get("auto_warm_at")
            if auto_at is not None and time.time() >= auto_at:
                bot["warm"] = True
                bot["auto_warm_at"] = None
                for slot in range(3):
                    bot["next_cast"][slot] = max(bot["next_cast"][slot], now + 0.12 * (slot + 1))
                s["events"].append([round(now, 3), "auto_warm", i])
        steer_info = [None, None]
        for i in range(2):
            bot = s["bots"][i]
            if bot is None or not bot.get("alive", False):
                continue
            if s["orbit_angles"][i] is None:
                other_i = 1 - i
                if s["orbit_angles"][other_i] is not None:
                    s["orbit_angles"][i] = _wrap_angle(s["orbit_angles"][other_i] + math.pi)
                elif locs[other_i] is not None:
                    s["orbit_angles"][i] = _wrap_angle(
                        math.atan2(locs[other_i][1] - CENTER_Y, locs[other_i][0] - CENTER_X) + math.pi)
                elif locs[i] is not None:
                    s["orbit_angles"][i] = math.atan2(locs[i][1] - CENTER_Y, locs[i][0] - CENTER_X)
                else:
                    s["orbit_angles"][i] = 0.0
            other_pos = None
            other_bot = s["bots"][1 - i]
            if other_bot is not None and other_bot.get("alive", False) and locs[1 - i] is not None:
                other_pos = (locs[1 - i][0], locs[1 - i][1])
            steer_info[i] = _steer(s, bot, other_pos, now, gdt, params)
            if (bot.get("mode", "orbit") == "orbit" and not bot.get("recovering", False)
                    and bot.get("ring_settled", False)):
                _try_jump(s, bot, now, params["jump_interval"][i])
        _try_casts(s, now, policy)
        s["steer_info"] = steer_info

    except Exception as exc:
        try:
            tb = traceback.extract_tb(exc.__traceback__)
            loc_info = (" @%s:%s" % (tb[-1].name, tb[-1].lineno)) if tb else ""
            s["errors"].append("tick: " + repr(exc) + loc_info)
        except Exception:
            pass


def stop():
    global _S
    if _S is None:
        return
    try:
        _clear_all_inputs(_S)
    except Exception:
        pass
    handle = _S.get("handle")
    if handle is not None:
        try:
            unreal.unregister_slate_post_tick_callback(handle)
        except Exception:
            pass
        _S["handle"] = None


def warm_all(delay=0.25):
    s = _S
    if s is None:
        return 0
    now = s.get("now", s["t0"])
    count = 0
    for bot in s["bots"]:
        if bot is not None:
            bot["warm"] = True
            for slot in range(3):
                bot["next_cast"][slot] = max(bot["next_cast"][slot], now + delay + 0.12 * slot)
            count += 1
    s["events"].append([round(now, 3), "warm_all"])
    return count


def start(winners=(0, 0), omega=0.82, speed_scale=1.0, max_game_seconds=None, dilation=0.3,
            close_panel=True, reset_state=True, seed=None):
    global _S
    stop()
    if not reset_state and _S is not None and winners == tuple(_S.get("winners", ())):
        # Resume the existing run on the current PIE worlds without re-zeroing the clock.
        w0 = unreal.load_object(None, WORLD_PATHS[0])
        w1 = unreal.load_object(None, WORLD_PATHS[1])
        _S["worlds"] = (w0, w1)
        _S["subs"] = (_find_input_sub(w0), _find_input_sub(w1))
        _S["pcs"] = (
            unreal.GameplayStatics.get_player_controller(w0, 0),
            unreal.GameplayStatics.get_player_controller(w1, 0),
        )
        _S["move_action"] = unreal.load_asset(MOVE_ACTION_PATH)
        _S["sprint_action"] = unreal.load_asset(SPRINT_ACTION_PATH)
        _S["ragdoll_action"] = unreal.load_asset(RAGDOLL_ACTION_PATH)
        _hide_swords((w0, w1))
        _S["time_capped"] = False
        _S["max_game_seconds"] = max_game_seconds
        _S["handle"] = unreal.register_slate_post_tick_callback(_tick)
        return True

    w0 = unreal.load_object(None, WORLD_PATHS[0])
    w1 = unreal.load_object(None, WORLD_PATHS[1])
    if not _valid(w0) or not _valid(w1):
        raise RuntimeError("PIE worlds are not running")
    unreal.GameplayStatics.set_global_time_dilation(w0, dilation)
    unreal.GameplayStatics.set_global_time_dilation(w1, dilation)
    gs0 = unreal.GameplayStatics.get_game_state(w0)
    pc0 = unreal.GameplayStatics.get_player_controller(w0, 0)
    pc1 = unreal.GameplayStatics.get_player_controller(w1, 0)
    if close_panel and pc0 is not None:
        try:
            pc0.set_rule_widget_visible(False)
        except Exception:
            pass
    if close_panel and pc1 is not None:
        try:
            pc1.set_rule_widget_visible(False)
        except Exception:
            pass
    now = float(gs0.get_server_world_time_seconds())
    host_state_name = pc0.player_state.get_name() if (pc0 is not None and pc0.player_state is not None) else ""
    phases = ((0.3, 1.1, 0.7, 2.0), (1.7, 0.4, 2.1, 0.9))
    policy = _policy(winners[0])
    seed_value = seed if seed is not None else int(time.time() * 1000.0) % 1000000
    _S = {
        "worlds": (w0, w1),
        "subs": (_find_input_sub(w0), _find_input_sub(w1)),
        "pcs": (pc0, pc1),
        "move_action": unreal.load_asset(MOVE_ACTION_PATH),
        "sprint_action": unreal.load_asset(SPRINT_ACTION_PATH),
        "ragdoll_action": unreal.load_asset(RAGDOLL_ACTION_PATH),
        "rng": random.Random(seed_value),
        "winners": list(winners),
        "t0": now,
        "last_tick": now - 1.0,
        "now": now,
        "last_sample": now - 1.0,
        "host_state_name": host_state_name,
        "round_index": 0,
        "last_total_kills": 0,
        "kills": (0, 0),
        "hp": [100.0, 100.0],
        "alive": [True, True],
        "locs": [None, None],
        "policy": policy,
        "events": [[round(now, 3), "start"]],
        "samples": [],
        "errors": [],
        "casts": [[0, 0, 0], [0, 0, 0]],
        "loadouts": [None, None],
        "match_over": False,
        "match_over_time": None,
        "winner_name": None,
        "winner_index": None,
        "time_capped": False,
        "max_game_seconds": max_game_seconds,
        "started": True,
        "bots": [None, None],
        "excursion_next": [now + 7.8, now + 14.2],
        "route_cursor": [0, 0],
        "last_excursion_start": -99.0,
        "cleared": False,
        "next_sword_sweep": now,
        "next_global_cast": now,
        "last_shield_cast": [-1.0e9, -1.0e9],
        "min_pair_distance": None,
        "below_min_samples": 0,
        "auto_tag": None,
        "auto_tail": 3.5,
        "auto_finished": False,
        "params": {
            "omega": omega,
            "base_radius": 312.0,
            "phases": phases,
            "jump_interval": (2.9, 3.5),
            "speed_scale": speed_scale,
        },
        "orbit_angles": [None, None],
        "spawn_angles": [None, None],
        "handle": None,
    }
    _hide_swords((w0, w1))
    _S["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return True


def status(tail_events=50, tail_samples=25):
    s = _S
    if s is None:
        return {"running": False}
    return {
        "running": s.get("handle") is not None,
        "t0": round(s["t0"], 3),
        "now": round(s.get("now", s["t0"]), 3),
        "elapsed": round(s.get("now", s["t0"]) - s["t0"], 3),
        "winners_script": s["winners"],
        "round_index": s.get("round_index"),
        "kills": s.get("kills"),
        "hp": [round(v, 1) for v in s.get("hp", [])],
        "alive": s.get("alive"),
        "warm": [(bool(b.get("warm", False)) if b is not None else None) for b in s.get("bots", [])],
        "modes": [(b.get("mode") if b is not None else None) for b in s.get("bots", [])],
        "routes": [(b.get("route_name") if b is not None else None) for b in s.get("bots", [])],
        "sprint": [(bool(b.get("sprinting", False)) if b is not None else None) for b in s.get("bots", [])],
        "wp": [(b.get("wp") if b is not None else None) for b in s.get("bots", [])],
        "locs": [[round(v) for v in loc] if loc else None for loc in s.get("locs", [])],
        "casts": s.get("casts"),
        "loadouts": s.get("loadouts"),
        "min_pair_distance": s.get("min_pair_distance"),
        "below_min_samples": s.get("below_min_samples", 0),
        "match_over": s.get("match_over"),
        "match_over_time": s.get("match_over_time"),
        "winner_index": s.get("winner_index"),
        "winner_name": s.get("winner_name"),
        "time_capped": s.get("time_capped"),
        "errors": s.get("errors", [])[-5:],
        "events": s.get("events", [])[-tail_events:],
        "samples": s.get("samples", [])[-tail_samples:],
    }


def full_log():
    s = _S
    if s is None:
        return {"events": [], "samples": []}
    return {
        "t0": s["t0"],
        "events": s["events"],
        "samples": s["samples"],
        "loadouts": s.get("loadouts", []),
        "flow": s.get("flow", {}),
    }

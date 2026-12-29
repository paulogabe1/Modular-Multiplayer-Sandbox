"""Melee combo showcase take controller for Lvl_ArenaDressed.

Walks the joined client and then the listen-server host to requested arena positions
using their real Enhanced Input movement actions (Mover ignores raw actor teleports),
turns them to face each other, then drives the host's server-authoritative
USwordCombatComponent through the default combo chain by pressing attack inside each
montage's Combo Window. Applies the same 0.3x dilation/pitch and client-device audio
capture as the portfolio takes.
"""

import json
import math

import unreal

import wc_clip_driver as drv
import wc_take_ctl as ctl


ARENA_WORLD_PATHS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ArenaDressed.Lvl_ArenaDressed",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ArenaDressed.Lvl_ArenaDressed",
)
MOVE_ACTION_PATH = "/Game/GASP/Input/IA_Move"
WAV_FOLDER = "PortfolioClips"
COMBO_WINDOWS = {
    "MegaCombo1": (0.348, 0.605),
    "MegaCombo2": (0.500, 0.733),
    "MegaCombo3": (0.736, 1.900),
    "MegaCombo6": (0.414, 0.967),
    "MegaCombo7": (0.376, 0.700),
}
FINAL_ACTION = "MegaCombo8"

_STATE = None


def _saved_dir():
    try:
        path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    except Exception:
        path = "Saved/"
    path = path.replace("\\", "/")
    if not path.endswith("/"):
        path += "/"
    return path


def _write_json(rel_path, data):
    path = _saved_dir() + rel_path
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(data, handle)
    return path


def _valid(obj):
    return obj is not None and unreal.SystemLibrary.is_valid(obj)


def _name(value):
    text = str(value)
    if text.startswith("Name:"):
        text = text.split(":", 1)[1]
    return text.strip("'\" ")


def _loc(actor):
    loc = actor.get_actor_location()
    return [round(loc.x, 2), round(loc.y, 2), round(loc.z, 2)]


def _yaw(actor):
    return round(float(actor.get_actor_rotation().yaw), 2)


def _yaw_error(current, target):
    return abs((float(current) - float(target) + 180.0) % 360.0 - 180.0)


def _inject_move(s, index, dx, dy):
    sub = s["subs"][index]
    act = s["move_action"]
    if sub is None or act is None:
        return
    yaw = 0.0
    pc = s["local_pcs"][index]
    if pc is not None:
        try:
            yaw = float(pc.get_player_view_point()[1].yaw)
        except Exception:
            try:
                yaw = float(pc.get_control_rotation().yaw)
            except Exception:
                pass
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
        if len(s["errors"]) < 12:
            s["errors"].append("move[%d]: %r" % (index, exc))


def _clear_inputs(s):
    for index in (0, 1):
        try:
            _inject_move(s, index, 0.0, 0.0)
        except Exception:
            pass


def stop():
    global _STATE
    s = _STATE
    if s is not None:
        try:
            _clear_inputs(s)
        except Exception:
            pass
        if s.get("handle") is not None:
            try:
                unreal.unregister_slate_post_tick_callback(s["handle"])
            except Exception:
                pass
        s["handle"] = None
    _STATE = None


def _restore_capture(w0, w1):
    try:
        unreal.GameplayStatics.set_global_pitch_modulation(w0, 1.0, 0.0)
        unreal.GameplayStatics.set_global_pitch_modulation(w1, 1.0, 0.0)
        unreal.GameplayStatics.set_global_time_dilation(w0, 1.0)
        unreal.GameplayStatics.set_global_time_dilation(w1, 1.0)
        ctl._restore_music_bed(w0)
        ctl._restore_music_bed(w1)
    except Exception as exc:
        try:
            _STATE["errors"].append("restore: " + repr(exc))
        except Exception:
            pass


def _finish():
    s = _STATE
    if s is None or s.get("finished"):
        return
    s["finished"] = True
    try:
        _clear_inputs(s)
    except Exception:
        pass
    try:
        if s.get("handle") is not None:
            unreal.unregister_slate_post_tick_callback(s["handle"])
            s["handle"] = None
    except Exception:
        pass
    w0 = s.get("w0")
    w1 = s.get("w1")
    rec = s.get("rec")
    if s.get("capture") and w0 is not None and rec is not None:
        try:
            t_a, t_b, g_a, g_b = ctl._stop_recording(w0, s["tag"])
            rec["audio_end_call_wall"] = [t_a, t_b]
            rec["audio_end_call_game"] = [g_a, g_b]
            rec["audio_end_wall"] = 0.5 * (t_a + t_b)
            rec["audio_end_game"] = 0.5 * (g_a + g_b)
            rec["wall_seconds"] = rec["audio_end_wall"] - rec["audio_start_wall"]
            rec["game_seconds"] = rec["audio_end_game"] - rec["audio_start_game"]
            if rec["wall_seconds"] > 0:
                rec["slope"] = rec["game_seconds"] / rec["wall_seconds"]
            rec["wav"] = "Saved/BouncedWavFiles/%s/%s.wav" % (WAV_FOLDER, s["tag"])
            rec["driver_start_game"] = s.get("t_start")
        except Exception as exc:
            s["errors"].append("stop_recording: " + repr(exc))
        _restore_capture(w0, w1)
    log = {
        "tag": s["tag"],
        "attacker_target": s["attacker_target"],
        "defender_target": s["defender_target"],
        "attacker_yaw": s["attacker_yaw"],
        "defender_yaw": s["defender_yaw"],
        "position_log": s["position_log"],
        "events": s["events"],
        "rows": s["rows"],
        "errors": s["errors"],
        "t_start": s["t_start"],
        "t_attack": s["t_attack"],
        "t_finish": s["t_finish"],
        "take": rec,
    }
    try:
        s["log_path"] = _write_json("PortfolioClips/%s_melee_log.json" % s["tag"], log)
        if rec is not None:
            _write_json("PortfolioClips/%s_audio_timing.json" % s["tag"], rec)
    except Exception as exc:
        s["errors"].append("write_log: " + repr(exc))


def _steer_to(s, index, target, tolerance, walk=False, slow_radius=190.0):
    pawn = s["local_pawns"][index]
    loc = pawn.get_actor_location()
    dx = float(target[0]) - loc.x
    dy = float(target[1]) - loc.y
    dist = math.hypot(dx, dy)
    if dist <= tolerance:
        _inject_move(s, index, 0.0, 0.0)
        return True, dist
    # This Mover drives two digital gaits from the stick: a full-magnitude run (whose
    # deceleration coasts for several metres) and a half-magnitude walk (~115 cm/s,
    # ~30 cm to stop). Position entirely at the walk gait so stops land on target and
    # the pawn has time to face its travel direction.
    mag = 0.45
    _inject_move(s, index, (dx / dist) * mag, (dy / dist) * mag)
    return False, dist


def start(tag, attacker_pos, defender_pos, attacker_yaw=0.0, defender_yaw=None,
          pre_roll=0.85, post_roll=5.2, capture=True, dilation=0.3,
          max_game_seconds=25.0, combo_first="MegaCombo1", sample_interval=0.08,
          arrive_radius=38.0, settle_seconds=0.7, move_timeout=14.0, lead=110.0):
    global _STATE
    stop()
    if defender_yaw is None:
        defender_yaw = (attacker_yaw + 180.0) % 360.0
    ax, ay = float(attacker_pos[0]), float(attacker_pos[1])
    dx_, dy_ = float(defender_pos[0]), float(defender_pos[1])
    sep_x, sep_y = dx_ - ax, dy_ - ay
    sep_len = math.hypot(sep_x, sep_y)
    if sep_len < 1e-3:
        raise RuntimeError("Attacker and defender targets coincide")
    ux, uy = sep_x / sep_len, sep_y / sep_len
    attacker_approach = [ax - ux * lead, ay - uy * lead]
    defender_approach = [dx_ + ux * lead, dy_ + uy * lead]
    w0 = unreal.load_object(None, ARENA_WORLD_PATHS[0])
    w1 = unreal.load_object(None, ARENA_WORLD_PATHS[1])
    if not _valid(w0) or not _valid(w1):
        raise RuntimeError("Arena PIE worlds are not running")
    ctl.WORLD_PATHS = ARENA_WORLD_PATHS
    pc_host = unreal.GameplayStatics.get_player_controller(w0, 0)
    pc_server_other = unreal.GameplayStatics.get_player_controller(w0, 1)
    pc_client = unreal.GameplayStatics.get_player_controller(w1, 0)
    for pc in (pc_host, pc_server_other, pc_client):
        if pc is not None:
            try:
                pc.set_rule_widget_visible(False)
            except Exception:
                pass
    attacker = pc_host.get_controlled_pawn() if pc_host else None
    server_defender = pc_server_other.get_controlled_pawn() if pc_server_other else None
    client_pawn = pc_client.get_controlled_pawn() if pc_client else None
    if not _valid(attacker) or not _valid(server_defender) or not _valid(client_pawn):
        raise RuntimeError("PIE worlds do not hold both combat pawns")
    sc = attacker.get_component_by_class(unreal.SwordCombatComponent)
    hc = server_defender.get_component_by_class(unreal.HealthComponent)
    feedback = server_defender.get_component_by_class(unreal.WishCraftCombatFeedbackComponent)
    if not _valid(sc):
        raise RuntimeError("Attacker has no SwordCombatComponent")
    subs = (drv._find_input_sub(w0), drv._find_input_sub(w1))
    if subs[0] is None or subs[1] is None:
        raise RuntimeError("Enhanced Input subsystem missing for a PIE world")
    move_action = unreal.load_asset(MOVE_ACTION_PATH)
    now = float(unreal.GameplayStatics.get_time_seconds(w0))
    _STATE = {
        "tag": tag,
        "capture": bool(capture),
        "dilation": dilation,
        "w0": w0,
        "w1": w1,
        "local_pcs": (pc_host, pc_client),
        "local_pawns": (attacker, client_pawn),
        "subs": subs,
        "move_action": move_action,
        "attacker": attacker,
        "defender": server_defender,
        "client_pawn": client_pawn,
        "sc": sc,
        "hc": hc,
        "feedback": feedback,
        "attacker_target": [float(attacker_pos[0]), float(attacker_pos[1])],
        "defender_target": [float(defender_pos[0]), float(defender_pos[1])],
          "attacker_approach": attacker_approach,
          "defender_approach": defender_approach,
        "attacker_yaw": float(attacker_yaw),
        "defender_yaw": float(defender_yaw),
        "arrive_radius": float(arrive_radius),
        "settle_seconds": float(settle_seconds),
        "move_timeout": float(move_timeout),
        "combo_first": combo_first,
        "pre_roll": float(pre_roll),
        "post_roll": float(post_roll),
        "max_game_seconds": float(max_game_seconds),
        "sample_interval": float(sample_interval),
          "phase": "defender_approach",
        "phase_t": now,
        "t_setup": now,
        "t_start": None,
        "t_attack": None,
        "t_finish": None,
        "next_sample": 0.0,
        "started": False,
        "action": None,
        "action_t": None,
        "pressed_for": None,
        "presses": 0,
        "actions": [],
        "final_done_t": None,
        "finished": False,
        "handle": None,
        "events": [],
        "rows": [],
        "position_log": [],
        "errors": [],
        "rec": None,
        "log_path": None,
    }
    _STATE["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return {"tag": tag, "t_setup": now, "capture": bool(capture)}


def _begin_preroll(s, now):
    if s["capture"]:
        rec = ctl.prepare_take(s["tag"], winners=(0, 0), seed=0, dilation=s["dilation"])
        rec["kind"] = "melee_take"
        ctl._STATE["rec"] = rec
        s["rec"] = rec
    s["phase"] = "preroll"
    s["phase_t"] = now
    s["t_start"] = now
    s["events"].append([0.0, "preroll_begin", _loc(s["attacker"]), _loc(s["defender"]),
                        _yaw(s["attacker"]), _yaw(s["defender"]), _yaw(s["client_pawn"])])


def _tick(dt):
    s = _STATE
    if s is None or s.get("finished"):
        return
    try:
        now = float(unreal.GameplayStatics.get_time_seconds(s["w0"]))

        if s["phase"] in ("defender_approach", "defender_hold", "defender_final",
                          "attacker_approach", "attacker_hold", "attacker_final", "settle"):
            # Injected Enhanced Input values persist until replaced, so clear both
            # sticks every tick before the active movement phase writes its own.
            _inject_move(s, 0, 0.0, 0.0)
            _inject_move(s, 1, 0.0, 0.0)
            if len(s["position_log"]) < 2 or now >= s["next_sample"]:
                s["next_sample"] = now + 0.25
                if len(s["position_log"]) < 2:
                    s["events"].append([0.0, "position_start", _loc(s["attacker"]), _loc(s["defender"])])
                s["position_log"].append([round(now - s["t_setup"], 2), s["phase"],
                                          _loc(s["local_pawns"][0]), _loc(s["local_pawns"][1]),
                                          _yaw(s["local_pawns"][0]), _yaw(s["local_pawns"][1])])

        waypoints = {
            "defender_approach": (1, "defender_approach", 35.0, "defender_approach_done", False),
            "defender_final": (1, "defender_target", s["arrive_radius"], "defender_positioned", True),
            "attacker_approach": (0, "attacker_approach", 35.0, "attacker_approach_done", False),
            "attacker_final": (0, "attacker_target", s["arrive_radius"], "attacker_positioned", True),
        }
        order = ["defender_approach", "defender_hold", "defender_final",
                 "attacker_approach", "attacker_hold", "attacker_final", "settle"]
        if s["phase"] in ("defender_hold", "attacker_hold"):
            if now - s["phase_t"] >= 0.7:
                s["phase"] = order[order.index(s["phase"]) + 1]
                s["phase_t"] = now
            return
        if s["phase"] in waypoints:
            index, key, tol, done_event, walk = waypoints[s["phase"]]
            arrived, _dist = _steer_to(s, index, s[key], tol, walk)
            timed_out = now - s["phase_t"] > s["move_timeout"]
            if arrived or timed_out:
                _inject_move(s, index, 0.0, 0.0)
                s["events"].append([round(now - s["t_setup"], 3),
                                    done_event if arrived else s["phase"] + "_timeout",
                                    _loc(s["attacker"]), _loc(s["defender"]),
                                    _yaw(s["attacker"]), _yaw(s["defender"])])
                s["phase"] = order[order.index(s["phase"]) + 1]
                s["phase_t"] = now
            return

        if s["phase"] == "settle":
            _inject_move(s, 0, 0.0, 0.0)
            _inject_move(s, 1, 0.0, 0.0)
            if now - s["phase_t"] >= s["settle_seconds"]:
                _clear_inputs(s)
                s["events"].append([round(now - s["t_setup"], 3), "settled",
                                    _loc(s["attacker"]), _loc(s["defender"]), _yaw(s["attacker"]), _yaw(s["defender"])])
                _begin_preroll(s, now)
            return

        if s["phase"] == "preroll":
            if now >= s["phase_t"] + s["pre_roll"]:
                sc = s["sc"]
                sc.set_active_combo(unreal.Name(s["combo_first"]))
                sc.request_attack()
                s["started"] = True
                s["t_attack"] = now
                s["presses"] = 1
                s["phase"] = "combo"
                act = _name(sc.get_current_action())
                mpos = float(sc.get_attack_montage_position())
                s["events"].append([round(now - s["t_start"], 3), "first_press", act, _name(sc.get_phase()), round(mpos, 3)])
            return

        if s["phase"] != "combo":
            return
        sc = s["sc"]
        act = _name(sc.get_current_action())
        phase = _name(sc.get_phase())
        try:
            mpos = float(sc.get_attack_montage_position())
        except Exception:
            mpos = -1.0
        if act != s["action"]:
            s["action"] = act
            s["action_t"] = now
            s["pressed_for"] = None
            if act and act != "None":
                s["actions"].append(act)
            s["events"].append([round(now - s["t_start"], 3), "action", act, phase, round(mpos, 3),
                                _loc(s["attacker"]), _loc(s["defender"])])
        if act in COMBO_WINDOWS and s["pressed_for"] != act and s["presses"] < 8:
            w = COMBO_WINDOWS[act]
            # Fire the next attack the moment its Combo Window opens. If the blade trace is still
            # live the press buffers and the server chains it on the frame the trace closes, the
            # earliest point the combo permits, so the swings flow together back to back.
            if w[0] <= mpos <= w[1] + 0.03:
                sc.request_attack()
                s["presses"] += 1
                s["pressed_for"] = act
                s["events"].append([round(now - s["t_start"], 3), "press", act, phase, round(mpos, 3)])
                new_act = _name(sc.get_current_action())
                if new_act != act:
                    act = new_act
                    s["action"] = act
                    s["action_t"] = now
                    s["pressed_for"] = None
                    if act and act != "None":
                        s["actions"].append(act)
                    s["events"].append([round(now - s["t_start"], 3), "action", act, _name(sc.get_phase()),
                                        round(float(sc.get_attack_montage_position()), 3),
                                        _loc(s["attacker"]), _loc(s["defender"])])
        if now >= s["next_sample"]:
            s["next_sample"] = now + s["sample_interval"]
            try:
                hp = round(float(s["hc"].get_health()), 2)
            except Exception:
                hp = None
            try:
                reacting = bool(s["feedback"].is_hit_reaction_active())
            except Exception:
                reacting = None
            s["rows"].append([round(now - s["t_start"], 3), act, phase, round(mpos, 3),
                              _loc(s["attacker"]), _loc(s["defender"]), hp, reacting])
        if FINAL_ACTION in s["actions"] and act in ("None", "") and s["final_done_t"] is None:
            s["final_done_t"] = now
            s["events"].append([round(now - s["t_start"], 3), "final_done"])
        if s["final_done_t"] is not None and now >= s["final_done_t"] + s["post_roll"]:
            s["t_finish"] = now
            _finish()
            return
        if now >= s["t_start"] + s["max_game_seconds"]:
            s["t_finish"] = now
            s["events"].append([round(now - s["t_start"], 3), "timeout"])
            _finish()
            return
    except Exception as exc:
        import traceback
        s["errors"].append("tick: " + repr(exc) + traceback.format_exc())
        _finish()


def status():
    s = _STATE
    if s is None:
        return {"running": False}
    return {
        "running": bool(s.get("handle") is not None and not s.get("finished")),
        "tag": s.get("tag"),
        "phase": s.get("phase"),
        "finished": s.get("finished"),
        "actions": s.get("actions", []),
        "presses": s.get("presses"),
        "events": s.get("events", [])[-20:],
        "errors": s.get("errors", [])[-5:],
        "log_path": s.get("log_path"),
        "rec": s.get("rec"),
    }

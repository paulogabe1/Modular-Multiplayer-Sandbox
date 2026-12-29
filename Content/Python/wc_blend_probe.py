"""One-off diagnostic: records the camera rig state every frame through a melee shot's blend-out.

Runs alongside wc_melee_showcase (started right after the showcase) and samples the host player's
final POV, the shared camera's base POV (camera component), its spring arm and root, the melee flag
and the combat/montage state. Writes Saved/PortfolioClips/blend_diag_<tag>.json when the showcase ends.
"""

import json

import unreal

import wc_melee_showcase as show


_STATE = None


def _valid(obj):
    return obj is not None


def _loc(actor):
    v = actor.get_actor_location()
    return [round(float(v.x), 3), round(float(v.y), 3), round(float(v.z), 3)]


def _vec(v):
    return [round(float(v.x), 3), round(float(v.y), 3), round(float(v.z), 3)]


def _rot(r):
    return [round(float(r.pitch), 3), round(float(r.yaw), 3), round(float(r.roll), 3)]


def _saved_path(tag):
    base = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    return base.replace("\\", "/") + "/PortfolioClips/blend_diag_" + tag + ".json"


def _write(s):
    try:
        with open(_saved_path(s["tag"]), "w", encoding="utf-8") as fh:
            json.dump({"tag": s["tag"], "events": s["events"], "errors": s["errors"],
                       "columns": s["columns"], "rows": s["rows"]}, fh)
    except Exception as exc:
        s["errors"].append("write: " + repr(exc))


def start(tag, trigger_action="MegaCombo8"):
    global _STATE
    stop()
    w0 = unreal.load_object(None, show.ARENA_WORLD_PATHS[0])
    if not _valid(w0):
        raise RuntimeError("Arena PIE world 0 is not running")
    pc = unreal.GameplayStatics.get_player_controller(w0, 0)
    if not _valid(pc):
        raise RuntimeError("No host player controller")
    shared_actors = unreal.GameplayStatics.get_all_actors_of_class(w0, unreal.SharedCameraManager)
    if not shared_actors:
        raise RuntimeError("No SharedCameraManager in host world")
    shared = shared_actors[0]
    cam = shared.get_component_by_class(unreal.CameraComponent)
    arm = shared.get_component_by_class(unreal.SpringArmComponent)
    pcm = pc.player_camera_manager
    _STATE = {
        "tag": str(tag),
        "trigger": str(trigger_action),
        "w0": w0,
        "pc": pc,
        "pcm": pcm,
        "shared": shared,
        "cam": cam,
        "arm": arm,
        "columns": [
            "t", "dt", "phase", "action", "mpos", "remain", "melee",
            "pov_loc", "pov_rot", "pov_fov",
            "base_loc", "base_rot", "base_fov",
            "arm_len", "arm_loc", "arm_rot", "root_loc", "root_rot",
            "atk_loc", "def_loc", "atk_vel", "atk_yaw", "def_yaw", "atk_rot", "def_rot",
        ],
        "rows": [],
        "events": [],
        "errors": [],
        "seen": False,
        "started_t": None,
        "done_t": None,
        "handle": None,
    }
    _STATE["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return {"started": True, "tag": tag, "path": _saved_path(tag)}


def _sample(s, t, dt):
    pc = s["pc"]
    shared = s["shared"]
    cam = s["cam"]
    arm = s["arm"]
    sc = show._STATE.get("sc") if show._STATE else None
    attacker = show._STATE.get("attacker") if show._STATE else None
    defender = show._STATE.get("defender") if show._STATE else None
    vp = pc.get_player_view_point()
    pov_loc = _vec(vp[0])
    pov_rot = _rot(vp[1])
    try:
        pov_fov = round(float(s["pcm"].get_fov_angle()), 3)
    except Exception:
        pov_fov = None
    base_loc = _vec(cam.get_world_location())
    base_rot = _rot(cam.get_world_rotation())
    try:
        base_fov = round(float(cam.get_editor_property("field_of_view")), 3)
    except Exception:
        base_fov = None
    try:
        arm_len = round(float(arm.get_editor_property("target_arm_length")), 3)
    except Exception:
        arm_len = None
    arm_loc = _vec(arm.get_world_location())
    arm_rot = _rot(arm.get_world_rotation())
    try:
        root = shared.get_editor_property("root_component")
        root_loc = _vec(root.get_world_location())
        root_rot = _rot(root.get_world_rotation())
    except Exception:
        root_loc = None
        root_rot = None
    try:
        melee = bool(shared.is_melee_attacking())
    except Exception:
        melee = None
    phase = None
    action = None
    mpos = None
    remain = None
    if _valid(sc):
        try:
            phase = str(sc.get_phase())
        except Exception:
            phase = None
        try:
            action = str(sc.get_current_action())
        except Exception:
            action = None
        try:
            mpos = round(float(sc.get_attack_montage_position()), 4)
        except Exception:
            mpos = None
        try:
            remain = round(float(sc.get_attack_time_remaining()), 4)
        except Exception:
            remain = None
    if _valid(attacker):
        atk_loc = _loc(attacker)
        atk_yaw = round(float(attacker.get_actor_rotation().yaw), 3)
        atk_rot = _rot(attacker.get_actor_rotation())
        try:
            atk_vel = _vec(attacker.get_velocity())
        except Exception:
            atk_vel = None
    else:
        atk_loc = atk_yaw = atk_rot = atk_vel = None
    if _valid(defender):
        def_loc = _loc(defender)
        def_yaw = round(float(defender.get_actor_rotation().yaw), 3)
        def_rot = _rot(defender.get_actor_rotation())
    else:
        def_loc = def_yaw = def_rot = None
    row = [round(t, 4), round(dt, 5), phase, action, mpos, remain, melee,
           pov_loc, pov_rot, pov_fov,
           base_loc, base_rot, base_fov,
           arm_len, arm_loc, arm_rot, root_loc, root_rot,
           atk_loc, def_loc, atk_vel, atk_yaw, def_yaw, atk_rot, def_rot]
    s["rows"].append(row)
    if action == s["trigger"] and not s["seen"]:
        s["seen"] = True
        s["started_t"] = t
        s["events"].append([t, "trigger_seen"])


def _tick(dt):
    s = _STATE
    if s is None or s["handle"] is None:
        return
    try:
        w0 = s["w0"]
        t = float(unreal.GameplayStatics.get_time_seconds(w0))
        ss = show._STATE
        if ss is not None and not ss.get("finished"):
            if ss.get("started") or s["rows"]:
                _sample(s, t, dt)
        elif s["done_t"] is None and ss is not None and ss.get("finished"):
            s["done_t"] = t
            s["events"].append([t, "showcase_finished", len(s["rows"])])
            _write(s)
            unreal.unregister_slate_post_tick_callback(s["handle"])
            s["handle"] = None
    except Exception as exc:
        s["errors"].append("tick: " + repr(exc))
        if len(s["errors"]) > 8:
            try:
                unreal.unregister_slate_post_tick_callback(s["handle"])
            except Exception:
                pass
            s["handle"] = None


def stop():
    global _STATE
    if _STATE is not None:
        if _STATE["handle"] is not None:
            try:
                unreal.unregister_slate_post_tick_callback(_STATE["handle"])
            except Exception:
                pass
            _STATE["handle"] = None
        if _STATE["rows"]:
            _write(_STATE)
        _STATE = None
    return {"stopped": True}


def status():
    s = _STATE
    if s is None:
        return {"running": False}
    return {"running": s["handle"] is not None, "rows": len(s["rows"]), "seen": s["seen"],
            "errors": s["errors"][-5:], "path": _saved_path(s["tag"])}

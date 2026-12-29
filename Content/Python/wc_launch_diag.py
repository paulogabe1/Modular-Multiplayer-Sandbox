"""Per-frame diagnostic probe for the reaction launch under time dilation.

Hooks slate post-tick and records, for the server-side victim, the Mover movement
mode, velocity, location and last time step around the combo-end reaction.
"""

import json
import os
import time

import unreal

_ARENA_WORLDS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ArenaDressed.Lvl_ArenaDressed",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ArenaDressed.Lvl_ArenaDressed",
)

_STATE = None


def _valid(obj):
    return obj is not None and (not hasattr(obj, "is_valid") or obj.is_valid())


def _saved_path(rel_path):
    project_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    full = os.path.join(project_dir, "Saved", rel_path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    return full


def _vec(v):
    return [round(float(v.x), 2), round(float(v.y), 2), round(float(v.z), 2)]


def _tick(dt):
    s = _STATE
    if s is None or s.get("stopped"):
        return
    try:
        w0 = s["w0"]
        now = float(unreal.GameplayStatics.get_time_seconds(w0))
        pawn = s["pawn"]
        mover = s["mover"]
        loc = pawn.get_actor_location()
        vel = mover.get_velocity()
        mode = str(mover.get_movement_mode_name())
        next_mode = str(mover.get_next_movement_mode_name())
        try:
            mode_time = round(float(mover.get_current_movement_mode_time()), 4)
        except Exception:
            mode_time = None
        try:
            ts = mover.get_last_time_step()
            step_ms = round(float(ts.step_ms), 3)
            base_ms = round(float(ts.base_sim_time_ms), 3)
            frame = int(ts.server_frame)
        except Exception as exc:
            step_ms = base_ms = frame = None
            if not s.get("ts_err"):
                s["ts_err"] = repr(exc)
        s["frames"].append([
            round(now, 4), mode, next_mode, mode_time,
            round(float(loc.z), 2), round(float(vel.x), 1), round(float(vel.y), 1), round(float(vel.z), 1),
            step_ms, base_ms, frame,
        ])
        if len(s["frames"]) >= 5000:
            stop()
    except Exception as exc:
        s.setdefault("errors", []).append(repr(exc))
        stop()


def start(tag, world_index=0, timeout_seconds=120.0):
    global _STATE
    stop()
    w0 = unreal.load_object(None, _ARENA_WORLDS[world_index])
    if not _valid(w0):
        raise RuntimeError("Arena PIE world %d is not running" % world_index)
    pc_other = unreal.GameplayStatics.get_player_controller(w0, 1)
    pawn = pc_other.get_controlled_pawn() if pc_other else None
    if not _valid(pawn):
        raise RuntimeError("No server-side victim pawn")
    mover = pawn.get_component_by_class(unreal.MoverComponent)
    if not _valid(mover):
        raise RuntimeError("Victim has no MoverComponent")
    _STATE = {
        "tag": tag,
        "w0": w0,
        "pawn": pawn,
        "mover": mover,
        "frames": [],
        "errors": [],
        "start_wall": time.time(),
        "timeout": timeout_seconds,
    }
    _STATE["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return {"tag": tag, "pawn": pawn.get_name(), "mover": mover.get_name()}


def stop():
    global _STATE
    s = _STATE
    if s is None:
        return None
    if s.get("stopped"):
        return s
    s["stopped"] = True
    handle = s.get("handle")
    if handle is not None:
        try:
            unreal.unregister_slate_post_tick_callback(handle)
        except Exception:
            pass
        s["handle"] = None
    out = {
        "tag": s["tag"],
        "frames": s["frames"],
        "errors": s["errors"],
        "ts_err": s.get("ts_err"),
    }
    path = _saved_path("PortfolioClips/_qa/%s_launch_diag.json" % s["tag"])
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(out, fh)
    s["path"] = path
    return {"path": path, "frames": len(s["frames"]), "errors": s["errors"], "ts_err": s.get("ts_err")}


def status():
    s = _STATE
    if s is None:
        return {"running": False}
    return {
        "running": not s.get("stopped"),
        "tag": s.get("tag"),
        "frames": len(s.get("frames", [])),
        "errors": s.get("errors", [])[-3:],
        "ts_err": s.get("ts_err"),
    }

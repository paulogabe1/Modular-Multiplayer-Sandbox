"""Diagnostic helper: samples pawn and ragdoll bone positions each tick in PIE."""

import time
import traceback

import unreal

WORLD_PATHS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ThirdPerson.Lvl_ThirdPerson",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ThirdPerson.Lvl_ThirdPerson",
)

_state = None


def _read(world):
    try:
        pawn = unreal.GameplayStatics.get_player_pawn(world, 0)
        if pawn is None:
            return None
        mesh = pawn.get_component_by_class(unreal.SkeletalMeshComponent)
        health = pawn.get_component_by_class(unreal.HealthComponent)
        loc = pawn.get_actor_location()
        pelvis = mesh.get_socket_location("pelvis")
        cam_z = None
        try:
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            if pc is not None:
                cam_z = round(pc.get_player_view_point()[0].z, 1)
        except Exception:
            pass
        return [
            pawn.get_name()[-3:],
            round(loc.z, 1),
            round(mesh.get_world_location().z, 1),
            round(pelvis.z, 1),
            round(pelvis.x, 1),
            round(pelvis.y, 1),
            (round(health.get_health(), 1) if health else None),
            cam_z,
        ]
    except Exception as exc:
        return ["ERR", str(exc)]


def _tick(dt):
    s = _state
    if s is None:
        return
    try:
        now = time.time() - s["t0"]
        if now - s["last"] < 0.15:
            return
        s["last"] = now
        w0 = unreal.load_object(None, WORLD_PATHS[0])
        w1 = unreal.load_object(None, WORLD_PATHS[1])
        s["rows"].append([round(now, 2), _read(w0), _read(w1)])
        if now > s["seconds"]:
            stop()
    except Exception:
        s["err"] = traceback.format_exc()
        stop()


def start(seconds=8.0):
    global _state
    stop()
    _state = {"t0": time.time(), "rows": [], "last": -1.0, "seconds": seconds, "handle": None, "err": None}
    _state["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return True


def stop():
    s = _state
    if s is None:
        return
    handle = s.get("handle")
    if handle is not None:
        try:
            unreal.unregister_slate_post_tick_callback(handle)
        except Exception:
            pass
        s["handle"] = None


def data():
    s = _state
    if s is None:
        return {"rows": [], "err": "no state"}
    return {"rows": s["rows"], "err": s["err"], "running": s.get("handle") is not None}

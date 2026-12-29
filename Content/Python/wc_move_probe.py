"""One-off probe: measures how an injected IA_Move vector maps to world motion."""

import math

import unreal

import wc_clip_driver as drv


WORLDS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ArenaDressed.Lvl_ArenaDressed",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ArenaDressed.Lvl_ArenaDressed",
)
ACTION_PATH = "/Game/GASP/Input/IA_Move"

_S = None


def _inject(sub, action, vx, vy):
    if sub is None:
        return
    sub.inject_input_vector_for_action(action, unreal.Vector(vx, vy, 0.0), [], [])


def start(trials=None, hold=1.0, gap=0.45):
    global _S
    if trials is None:
        trials = [(1.0, 0.0), (0.0, 1.0), (-1.0, 0.0), (0.0, -1.0), (0.7071, 0.7071)]
    w0 = unreal.load_object(None, WORLDS[0])
    w1 = unreal.load_object(None, WORLDS[1])
    pcs = (unreal.GameplayStatics.get_player_controller(w0, 0),
           unreal.GameplayStatics.get_player_controller(w1, 0))
    pawns = (pcs[0].get_controlled_pawn(), pcs[1].get_controlled_pawn())
    subs = (drv._find_input_sub(w0), drv._find_input_sub(w1))
    action = unreal.load_asset(ACTION_PATH)
    _S = {
        "trials": list(trials), "hold": hold, "gap": gap,
        "pcs": pcs, "pawns": pawns, "subs": subs, "action": action,
        "idx": -1, "phase": "gap", "phase_t": float(unreal.GameplayStatics.get_time_seconds(w0)),
        "starts": None, "rows": [], "done": False, "handle": None,
    }
    _S["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return {"started": True, "trials": len(trials)}


def _snap(s):
    out = []
    for i in (0, 1):
        loc = s["pawns"][i].get_actor_location()
        rot = s["pawns"][i].get_actor_rotation()
        try:
            ctrl = s["pcs"][i].get_control_rotation()
            ctrl_yaw = round(float(ctrl.yaw), 2)
        except Exception:
            ctrl_yaw = None
        try:
            vp = s["pcs"][i].get_player_view_point()
            view_yaw = round(float(vp[1].yaw), 2)
        except Exception:
            view_yaw = None
        out.append({"loc": [round(loc.x, 2), round(loc.y, 2), round(loc.z, 2)],
                    "yaw": round(float(rot.yaw), 2), "ctrl_yaw": ctrl_yaw, "view_yaw": view_yaw})
    return out


def _tick(dt):
    s = _S
    if s is None or s["done"]:
        return
    now = float(unreal.GameplayStatics.get_time_seconds(s["pcs"][0].get_world()))
    if s["phase"] == "gap":
        if now - s["phase_t"] < s["gap"]:
            return
        s["idx"] += 1
        if s["idx"] >= len(s["trials"]):
            s["done"] = True
            _S_save(s)
            try:
                unreal.unregister_slate_post_tick_callback(s["handle"])
            except Exception:
                pass
            s["handle"] = None
            return
        s["starts"] = _snap(s)
        s["phase"] = "move"
        s["phase_t"] = now
        vx, vy = s["trials"][s["idx"]]
        for i in (0, 1):
            _inject(s["subs"][i], s["action"], vx, vy)
        return
    if s["phase"] == "move":
        vx, vy = s["trials"][s["idx"]]
        for i in (0, 1):
            _inject(s["subs"][i], s["action"], vx, vy)
        if now - s["phase_t"] >= s["hold"]:
            end = _snap(s)
            for i in (0, 1):
                _inject(s["subs"][i], s["action"], 0.0, 0.0)
            row = {"trial": s["trials"][s["idx"]], "start": s["starts"], "end": end}
            s["rows"].append(row)
            s["phase"] = "gap"
            s["phase_t"] = now
        return


def _S_save(s):
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    path = path.replace("\\", "/") + "/PortfolioClips/melee_move_probe.json"
    with open(path, "w", encoding="utf-8") as fh:
        import json
        json.dump({"rows": s["rows"]}, fh)


def stop():
    global _S
    if _S is not None:
        for i in (0, 1):
            _inject(_S["subs"][i], _S["action"], 0.0, 0.0)
        try:
            unreal.unregister_slate_post_tick_callback(_S["handle"])
        except Exception:
            pass
    _S = None

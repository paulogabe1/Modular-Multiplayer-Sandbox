import unreal

_S = None


def _tick(dt):
    s = _S
    if s is None:
        return
    try:
        if s["remaining"] <= 0:
            return
        s["sub"].inject_input_vector_for_action(s["act"], unreal.Vector(s["vec"][0], s["vec"][1], 0.0), [], [])
        s["count"] += 1
        s["remaining"] -= 1
    except Exception as exc:
        s["err"] = repr(exc)
        s["remaining"] = 0


def start(lp_path="/Engine/Transient.UnrealEdEngine_0:LocalPlayer_0", vec=(0.0, 1.0, 0.0), ticks=100000):
    global _S
    stop()
    lp = unreal.find_object(None, lp_path)
    sub = unreal.get_local_player_subsystem(lp, unreal.EnhancedInputLocalPlayerSubsystem)
    _S = {
        "sub": sub,
        "act": unreal.load_asset("/Game/GASP/Input/IA_Move"),
        "vec": vec,
        "count": 0,
        "err": None,
        "remaining": ticks,
    }
    _S["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return {"sub": str(sub), "act": str(_S["act"])}


def status():
    s = _S
    if s is None:
        return {"on": False}
    return {"on": s["handle"] is not None, "count": s["count"], "err": s["err"], "vec": s["vec"]}


def stop():
    global _S
    s = _S
    if s is not None and s.get("handle") is not None:
        try:
            unreal.unregister_slate_post_tick_callback(s["handle"])
        except Exception:
            pass
        s["handle"] = None
    _S = None

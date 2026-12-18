"""Drives the WishCraft front end for the first segment of a portfolio take.

The PIE recorder cannot survive the map travel from the front end into the arena, so
this driver plays the menu sequence on the host world and records the timestamps that
the export uses to cut the front-end segment.
"""

import json
import time
import traceback

import unreal

FRONT_WORLD_PATH = "/Game/Maps/UEDPIE_0_Lvl_FrontEnd.Lvl_FrontEnd"
HOST_JOIN_CLICK = "bnd_evt_wbp_host_join_host_button_k2_node_component_bound_event_2_on_button_clicked_event_delegate_signature"

_S = None


def _valid(obj):
    return obj is not None and unreal.SystemLibrary.is_valid(obj)


def _saved_dir():
    try:
        path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    except Exception:
        path = "Saved/"
    path = path.replace("\\", "/")
    if not path.endswith("/"):
        path += "/"
    return path


def _write_log(s):
    try:
        data = dict(s["log"])
        data["events"] = list(s["events"])
        data["errors"] = list(s["errors"])
        path = _saved_dir() + "PortfolioClips/%s_frontend_log.json" % s["tag"]
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(data, handle)
        s["log_path"] = path
    except Exception as exc:
        s["errors"].append("write_log: " + repr(exc))


def _now(w0, s):
    try:
        gs0 = unreal.GameplayStatics.get_game_state(w0)
        if gs0 is not None:
            return float(gs0.get_server_world_time_seconds())
    except Exception:
        pass
    return time.time() - s["t0_wall"]


def _find_actor(world, class_name):
    try:
        for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
            if actor.get_class().get_name() == class_name:
                return actor
    except Exception:
        pass
    return None


def _find_widget(class_name):
    fallback = None
    try:
        for widget in unreal.ObjectIterator(unreal.UserWidget):
            if not _valid(widget):
                continue
            if widget.get_name().startswith("Default__"):
                continue
            if widget.get_class().get_name() != class_name:
                continue
            try:
                path = widget.get_path_name()
            except Exception:
                path = ""
            if "UEDPIE_0" in path:
                return widget
            if fallback is None:
                fallback = widget
    except Exception:
        pass
    return fallback


def _widget_visible(widget):
    if not _valid(widget):
        return False
    try:
        if widget.is_in_viewport():
            return True
    except Exception:
        pass
    try:
        vis = widget.get_visibility()
        text = str(vis).upper()
        return "COLLAPSED" not in text and "HIDDEN" not in text
    except Exception:
        return True


def _indicator_visible(widget):
    """True while a menu's top-right model indicator is still on screen."""
    if not _valid(widget):
        return False
    try:
        indicator = widget.get_editor_property("ModelIndicator")
    except Exception:
        return False
    if indicator is None or not _valid(indicator):
        return False
    try:
        vis = str(indicator.get_visibility()).upper()
        if "COLLAPSED" in vis or "HIDDEN" in vis:
            return False
        return True
    except Exception:
        return False


def _find_service(w0, s):
    cached = s.get("service_subsystem")
    if cached is not None and _valid(cached):
        return cached
    try:
        for sub in unreal.ObjectIterator(unreal.RecipeServiceSubsystem):
            if not _valid(sub):
                continue
            if sub.get_name().startswith("Default__"):
                continue
            try:
                path = sub.get_path_name()
            except Exception:
                path = ""
            # Real instances live under a GameInstance; the class's archetype object
            # (BPGC_ARCH_FOR_CDO_...) is always present and never becomes ready.
            if ":GameInstance" in path:
                s["service_subsystem"] = sub
                return sub
    except Exception:
        pass
    return None


def _service_ready(w0, s):
    """True once the composition service has answered its health probe (model loaded)."""
    sub = _find_service(w0, s)
    if sub is None:
        return True
    try:
        return bool(sub.is_service_ready())
    except Exception as exc:
        s["service_ready_error"] = repr(exc)
        return True


def _model_ready(main_menu, s):
    if not _valid(main_menu):
        return False
    try:
        indicator = main_menu.get_editor_property("ModelIndicator")
    except Exception:
        indicator = None
    if indicator is not None and _valid(indicator):
        try:
            vis = indicator.get_visibility()
            s["model_indicator_visibility"] = str(vis)
            if "COLLAPSED" in str(vis).upper() or "HIDDEN" in str(vis).upper():
                return True
        except Exception as exc:
            s["model_indicator_error"] = repr(exc)
        # The border owns no text property; the text block is a separate widget.
        try:
            text_block = main_menu.get_editor_property("IndicatorText")
        except Exception:
            text_block = None
        if _valid(text_block):
            try:
                text = str(text_block.get_text())
                s["model_indicator_text"] = text
                if "loading" not in text.lower():
                    return True
            except Exception:
                pass
        return False
    # If the menu has no indicator at all, assume the model is ready.
    return True


def stop():
    global _S
    s = _S
    if s is None:
        return
    handle = s.get("handle")
    if handle is not None:
        try:
            unreal.unregister_slate_post_tick_callback(handle)
        except Exception:
            pass
        s["handle"] = None


def _finish(s, reason):
    s["phase"] = "done"
    s["end_reason"] = reason
    s["end_wall"] = time.time()
    s["events"].append([round(s.get("now", 0.0), 3), "frontend_end", reason])
    _write_log(s)
    stop()


def _tick(_dt):
    s = _S
    if s is None or s.get("phase") == "done":
        return
    try:
        w0 = unreal.load_object(None, FRONT_WORLD_PATH)
        if not _valid(w0):
            _finish(s, "front_world_unloaded")
            return
        try:
            wpath = w0.get_path_name()
        except Exception:
            wpath = "?"
        if "Lvl_FrontEnd" not in wpath:
            _finish(s, "travel_started")
            return
        now = _now(w0, s)
        s["now"] = now
        elapsed_wall = time.time() - s["t0_wall"]
        if elapsed_wall > s.get("hard_timeout", 45.0):
            _finish(s, "timeout")
            return
        phase = s["phase"]

        if phase == "wait_menu":
            main_menu = _find_widget("WBP_MainMenu_C")
            if main_menu is None:
                startup = _find_actor(w0, "BP_FrontEndStartup_C")
                if _valid(startup):
                    try:
                        candidate = startup.get_editor_property("MainMenuWidget")
                        if _valid(candidate):
                            main_menu = candidate
                    except Exception:
                        pass
            if main_menu is None or not _widget_visible(main_menu):
                return
            s["main_menu_widget"] = main_menu.get_path_name()
            if not _model_ready(main_menu, s):
                return
            # The recipe model loads in the background after the menu appears; hold the
            # menu until the service has answered so the host/join screen shows no
            # "Loading model..." badge and the match starts with a ready model.
            if not _service_ready(w0, s):
                if elapsed_wall > s.get("model_wait_timeout", 15.0):
                    s["errors"].append("service_not_ready_proceeding")
                else:
                    return
            s["menu_ready_game"] = round(now, 3)
            s["menu_ready_wall"] = time.time()
            s["events"].append([round(now, 3), "menu_ready"])
            s["phase"] = "hold_menu"
            s["phase_start"] = now
            return

        if phase == "hold_menu":
            if now - s["phase_start"] < s.get("hold_menu", 2.6):
                return
            startup = _find_actor(w0, "BP_FrontEndStartup_C")
            if not _valid(startup):
                s["errors"].append("BP_FrontEndStartup_C not found")
                _finish(s, "missing_startup")
                return
            s["startup_actor"] = startup.get_path_name()
            try:
                startup.handle_start_game()
            except Exception as exc:
                s["errors"].append("handle_start_game: " + repr(exc))
                _finish(s, "start_game_failed")
                return
            s["start_clicked_game"] = round(now, 3)
            s["start_clicked_wall"] = time.time()
            s["events"].append([round(now, 3), "start_clicked"])
            s["phase"] = "wait_host_join"
            s["phase_start"] = now
            return

        if phase == "wait_host_join":
            startup = _find_actor(w0, "BP_FrontEndStartup_C")
            wj = None
            if _valid(startup):
                try:
                    candidate = startup.get_editor_property("HostJoinWidget")
                    if _valid(candidate):
                        wj = candidate
                except Exception:
                    pass
            if wj is None:
                wj = _find_widget("WBP_HostJoin_C")
            if wj is None or not _widget_visible(wj):
                if time.time() - s["t0_wall"] > s.get("ready_timeout", 20.0):
                    _finish(s, "host_join_timeout")
                return
            if _indicator_visible(wj):
                if time.time() - s["t0_wall"] > s.get("ready_timeout", 20.0):
                    s["errors"].append("host_join_indicator_still_visible")
                else:
                    return
            s["host_join_widget"] = wj.get_path_name()
            s["host_join_ready_game"] = round(now, 3)
            s["host_join_ready_wall"] = time.time()
            s["events"].append([round(now, 3), "host_join_ready"])
            s["phase"] = "hold_host_join"
            s["phase_start"] = now
            return

        if phase == "hold_host_join":
            if now - s["phase_start"] < s.get("hold_host_join", 1.9):
                return
            wj = _find_widget("WBP_HostJoin_C")
            if wj is None:
                _finish(s, "host_join_missing")
                return
            try:
                wj.bnd_evt_wbp_host_join_host_button_k2_node_component_bound_event_2_on_button_clicked_event_delegate_signature()
            except Exception as exc:
                s["errors"].append("host_click: " + repr(exc))
                try:
                    wj.travel_to_match(False)
                except Exception as exc2:
                    s["errors"].append("travel_to_match: " + repr(exc2))
                    _finish(s, "host_click_failed")
                    return
            s["host_clicked_game"] = round(now, 3)
            s["host_clicked_wall"] = time.time()
            s["events"].append([round(now, 3), "host_clicked"])
            s["phase"] = "post_click"
            s["phase_start"] = now
            _write_log(s)
            return

        if phase == "post_click":
            if now - s["phase_start"] >= s.get("post_click", 1.0):
                _finish(s, "post_click_complete")
            return
    except Exception as exc:
        try:
            if len(s["errors"]) < 20:
                s["errors"].append("tick: " + repr(exc))
        except Exception:
            pass


def start(tag, hold_menu=2.6, hold_host_join=1.9, post_click=1.0, ready_timeout=20.0, hard_timeout=45.0):
    global _S
    stop()
    _S = {
        "tag": tag,
        "phase": "wait_menu",
        "phase_start": 0.0,
        "hold_menu": hold_menu,
        "hold_host_join": hold_host_join,
        "post_click": post_click,
        "ready_timeout": ready_timeout,
        "hard_timeout": hard_timeout,
        "t0_wall": time.time(),
        "events": [],
        "errors": [],
        "handle": None,
        "log": {"tag": tag, "kind": "frontend_driver"},
    }
    _S["handle"] = unreal.register_slate_post_tick_callback(_tick)
    return status()


def status():
    s = _S
    if s is None:
        return {"running": False}
    return {
        "running": s.get("handle") is not None,
        "tag": s.get("tag"),
        "phase": s.get("phase"),
        "menu_ready_game": s.get("menu_ready_game"),
        "host_clicked_game": s.get("host_clicked_game"),
        "errors": list(s.get("errors", [])),
        "events": list(s.get("events", [])),
        "log_path": s.get("log_path"),
    }


def full_log():
    s = _S or {}
    data = dict(s.get("log") or {})
    data.update({
        "events": list(s.get("events", [])),
        "errors": list(s.get("errors", [])),
        "phase": s.get("phase"),
        "menu_ready_game": s.get("menu_ready_game"),
        "host_clicked_game": s.get("host_clicked_game"),
    })
    return data

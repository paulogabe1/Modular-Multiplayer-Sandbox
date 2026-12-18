"""Arena flow for a portfolio take: random rules -> natural typing -> match.

This runs inside the arena PIE session before any movement or ability cast. It picks
three supported phrases, each with its own random element and delivery/form (at
least two projectiles; the third is a projectile, a shield or a utility), types each
phrase into the rule panel at a natural cadence, waits for the model resolution,
closes the panel, and then starts wc_clip_driver for the match.
"""

import json
import random
import time
import traceback

import unreal

ELEMENTS = ("fire", "water", "ice")
ELEMENT_TITLES = {"fire": "Fire", "water": "Water", "ice": "Ice"}

# Nouns validated against the composition model (/rules_recipe) and the DA_Ruleset
# delivery constraints: Projectile allows Single and Cone shapes (no Orb, no Defense
# effects); Self allows Single, Cone and Orb. Every ability draws its own element, so
# the three typed phrases can mix elements freely.
PROJECTILE_SINGLE_NOUNS = (
    "ball", "bolt", "beam", "nova", "missile", "wave", "burst",
    "shot", "comet", "meteor", "rocket", "stream", "ray", "storm", "explosion",
)
PROJECTILE_POINTED_NOUNS = (
    "blast", "dart", "knife", "spike", "shard", "spear", "arrow", "lance",
    "dagger", "blade", "javelin", "needle", "thorn", "scythe", "sword", "claw", "talon", "fang",
)
PROJECTILE_CONE_NOUNS = {
    "fire": ("spray", "fan", "arc", "spread"),
    "water": ("cone", "spray", "fan", "scatter", "arc", "shotgun"),
    "ice": ("spray", "fan", "arc"),
}
SHIELD_NOUNS = {
    "fire": ("shield", "barrier", "ward"),
    "water": ("shield", "barrier"),
    "ice": ("shield", "barrier", "ward", "dome"),
}
UTILITY_PHRASES = ("speed boost", "invisibility")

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
        data = dict(s.get("flow_doc") or {})
        data["tag"] = s["tag"]
        data["phase"] = s.get("phase")
        data["events"] = list(s.get("events", []))
        data["errors"] = list(s.get("errors", []))
        data["results"] = list(s.get("results", []))
        data["loadout"] = s.get("loadout")
        data["now"] = round(s.get("now", 0.0), 3)
        path = _saved_dir() + "PortfolioClips/%s_flow_log.json" % s["tag"]
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(data, handle)
        s["log_path"] = path
    except Exception as exc:
        try:
            s["errors"].append("write_log: " + repr(exc))
        except Exception:
            pass


def _find_rule_widget():
    fallback = None
    try:
        for widget in unreal.ObjectIterator(unreal.UserWidget):
            if not _valid(widget):
                continue
            if widget.get_name().startswith("Default__"):
                continue
            if widget.get_class().get_name() != "WBP_RuleInput_C":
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


def _pick_loadout(seed, exclude_elements=None, require_shield=False):
    rng = random.Random(seed)
    excluded = set(exclude_elements or ())
    elements = [e for e in ELEMENTS if e not in excluded] or list(ELEMENTS)

    def pick_projectile():
        element = rng.choice(elements)
        roll = rng.random()
        if roll < 0.42:
            noun = rng.choice(PROJECTILE_SINGLE_NOUNS)
            shape, form = "single", ""
        elif roll < 0.86:
            noun = rng.choice(PROJECTILE_POINTED_NOUNS)
            shape, form = "single", "Pointed"
        else:
            noun = rng.choice(PROJECTILE_CONE_NOUNS[element])
            shape, form = "cone", ""
        return {
            "phrase": "%s %s" % (element, noun),
            "element": element,
            "kind": "projectile",
            "shape": shape,
            "form": form,
        }

    def pick_shield():
        element = rng.choice(elements)
        noun = rng.choice(SHIELD_NOUNS[element])
        return {
            "phrase": "%s %s" % (element, noun),
            "element": element,
            "kind": "shield",
            "shape": "orb",
            "form": "",
        }

    def build():
        third_pool = ("shield", "shield", "shield", "speed boost", "invisibility", "projectile")
        third_kind = "shield" if require_shield else rng.choice(third_pool)
        abilities = [pick_projectile(), pick_projectile()]
        if third_kind == "projectile":
            abilities.append(pick_projectile())
        elif third_kind == "shield":
            abilities.append(pick_shield())
        else:
            abilities.append({
                "phrase": third_kind,
                "element": "none",
                "kind": "utility",
                "shape": "single",
                "form": "",
            })
        seen = set()
        for ability in abilities:
            guard = 0
            while ability["phrase"] in seen and guard < 40:
                if ability["kind"] == "projectile":
                    ability.update(pick_projectile())
                elif ability["kind"] == "shield":
                    ability.update(pick_shield())
                guard += 1
            seen.add(ability["phrase"])
        return abilities

    abilities = build()
    if len(elements) > 1:
        # Do not land every element-bearing ability on the same element.
        for _ in range(40):
            used = {a["element"] for a in abilities if a["element"] != "none"}
            bearing = [a for a in abilities if a["element"] != "none"]
            if len(used) > 1 or len(bearing) < 2:
                break
            abilities = build()

    rng.shuffle(abilities)
    phrases = [a["phrase"] for a in abilities]
    element_list = [a["element"] for a in abilities]
    distinct = [e for e in ELEMENTS if e in element_list]
    if len(distinct) > 1:
        element_label, title = "mixed", "Mixed"
    elif distinct:
        element_label, title = distinct[0], ELEMENT_TITLES.get(distinct[0], distinct[0].title())
    else:
        element_label, title = "none", "None"
    return {
        "seed": seed,
        "element": element_label,
        "element_title": title,
        "elements": element_list,
        "kinds": [a["kind"] for a in abilities],
        "phrases": phrases,
        "abilities": abilities,
        "projectile_count": sum(1 for a in abilities if a["kind"] == "projectile"),
        "has_shield": any(a["kind"] == "shield" for a in abilities),
    }


def _component_summary(worlds):
    import wc_clip_driver as drv
    out = []
    for index, world in enumerate(worlds):
        row = {"player": index, "count": 0, "slots": []}
        try:
            pawn = unreal.GameplayStatics.get_player_pawn(world, 0)
            comp = pawn.get_component_by_class(unreal.RecipeAbilityComponent) if _valid(pawn) else None
            if _valid(comp):
                info = drv._inspect_recipes(comp)
                row["count"] = info.get("count", 0)
                row["slots"] = info.get("slots", [])
                row["shield_slots"] = info.get("shield_slots", [])
                row["shield_recast"] = info.get("shield_recast", {})
        except Exception as exc:
            row["error"] = repr(exc)
        out.append(row)
    return out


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


def _abort(s, reason):
    s["errors"].append(reason)
    s["events"].append([round(s.get("now", 0.0), 3), "flow_abort", reason])
    s["phase"] = "done"
    try:
        import wc_take_ctl
        wc_take_ctl.abort_recording(s["tag"], reason)
    except Exception as exc:
        s["errors"].append("abort_recording: " + repr(exc))
    _write_log(s)
    stop()


def _focus(tb):
    try:
        tb.set_keyboard_focus()
    except Exception:
        pass


def _tick(_dt):
    s = _S
    if s is None or s.get("phase") in ("done", "driving"):
        return
    try:
        import wc_take_ctl
        import wc_clip_driver as drv
        w0, w1 = wc_take_ctl.worlds()
        if not _valid(w0) or not _valid(w1):
            if time.time() - s["t0_wall"] > s.get("hard_timeout_wall", 420.0):
                _abort(s, "worlds_missing")
            return
        gs0 = unreal.GameplayStatics.get_game_state(w0)
        if gs0 is None:
            return
        pc0 = unreal.GameplayStatics.get_player_controller(w0, 0)
        pc1 = unreal.GameplayStatics.get_player_controller(w1, 0)
        if pc0 is None or pc1 is None:
            return
        now = float(gs0.get_server_world_time_seconds())
        if now <= s.get("last_time", -1.0) + 1e-6:
            return
        s["last_time"] = now
        s["now"] = now
        if time.time() - s["t0_wall"] > s.get("hard_timeout_wall", 420.0):
            _abort(s, "timeout")
            return
        phase = s["phase"]

        if phase == "wait_ready":
            pawn0 = unreal.GameplayStatics.get_player_pawn(w0, 0)
            pawn1 = unreal.GameplayStatics.get_player_pawn(w1, 0)
            rule_widget = _find_rule_widget()
            if not _valid(pawn0) or not _valid(pawn1) or rule_widget is None:
                if time.time() - s["t0_wall"] > s.get("ready_timeout_wall", 45.0):
                    _abort(s, "not_ready_timeout")
                return
            if not _widget_visible(rule_widget):
                if time.time() - s["t0_wall"] > s.get("ready_timeout_wall", 45.0):
                    _abort(s, "rule_widget_not_visible")
                return
            try:
                tb = rule_widget.get_editor_property("RuleTextBox")
                status_text = rule_widget.get_editor_property("StatusText")
                mgr = pc0.get_editor_property("AbilityLoadoutManager")
            except Exception as exc:
                if time.time() - s["t0_wall"] > s.get("ready_timeout_wall", 45.0):
                    _abort(s, "widget_lookup: " + repr(exc))
                return
            if not _valid(tb) or not _valid(status_text) or mgr is None:
                return
            s["rule_widget"] = rule_widget
            s["text_box"] = tb
            s["status_text"] = status_text
            s["manager"] = mgr
            s["pc0"] = pc0
            s["pc1"] = pc1
            s["worlds"] = (w0, w1)
            s["ready_game"] = round(now, 3)
            s["ready_wall"] = time.time()
            s["events"].append([round(now, 3), "arena_ready"])

            if s.get("default_loadout", False):
                loadout = {
                    "mode": "default",
                    "seed": s["seed"],
                    "element": "mixed",
                    "element_title": "Default",
                    "elements": ["fire", "water", "ice"],
                    "kinds": ["projectile", "projectile", "shield"],
                    "phrases": ["Fire Spikes", "Water Burst", "Ice Shield"],
                    "abilities": [
                        {"phrase": "Fire Spikes", "element": "fire", "kind": "projectile", "shape": "single", "form": "Pointed"},
                        {"phrase": "Water Burst", "element": "water", "kind": "projectile", "shape": "cone", "form": ""},
                        {"phrase": "Ice Shield", "element": "ice", "kind": "shield", "shape": "orb", "form": ""},
                    ],
                    "projectile_count": 2,
                    "has_shield": True,
                }
            else:
                loadout = _pick_loadout(
                    s["seed"],
                    exclude_elements=s.get("exclude_elements"),
                    require_shield=s.get("require_shield", False),
                )
            s["loadout"] = loadout
            s["phrases"] = list(loadout["phrases"])
            s["typing_rng"] = random.Random(int(s["seed"]) * 7919 + 17)
            s["flow_doc"] = {
                "tag": s["tag"],
                "seed": s["seed"],
                "winners": list(s["winners"]),
                "dilation": s["dilation"],
                "loadout": loadout,
                "arena_ready_game": s["ready_game"],
                "events": s["events"],
                "results": s["results"],
                "errors": s["errors"],
            }
            s["events"].append([round(now, 3), "loadout_selected", loadout])

            rec = wc_take_ctl.prepare_take(
                s["tag"], winners=s["winners"], seed=s["seed"],
                dilation=s["dilation"], flow=s["flow_doc"])
            s["rec"] = rec
            s["audio_start_game"] = rec.get("audio_start_game")
            s["audio_start_wall"] = rec.get("audio_start_wall")
            s["events"].append([round(now, 3), "capture_started"])

            try:
                drv._hide_swords((w0, w1))
            except Exception:
                pass
            _focus(tb)
            try:
                tb.set_text("")
            except Exception:
                pass
            s["phase"] = "pre_roll"
            s["phase_start"] = now
            _write_log(s)
            return

        if phase == "pre_roll":
            if now - s["phase_start"] < s.get("pre_roll", 1.15):
                return
            tb = s["text_box"]
            s["phrase_index"] = 0
            s["typed"] = ""
            s["char_index"] = 0
            s["submitted"] = False
            _focus(tb)
            try:
                tb.set_text("")
            except Exception:
                pass
            if s.get("default_loadout", False):
                try:
                    s["rule_widget"].bnd_evt_wbp_rule_input_default_button_k2_node_component_bound_event_23_on_button_clicked_event_delegate_signature()
                except Exception as exc:
                    _abort(s, "default_click: " + repr(exc))
                    return
                s["default_click_game"] = round(now, 3)
                s["events"].append([round(now, 3), "default_clicked"])
                s["phase"] = "default_hold"
                s["phase_start"] = now
                return
            s["typing_rng"] = random.Random(int(s["seed"]) * 7919 + 17)
            s["next_char_at"] = now + s["typing_rng"].uniform(0.20, 0.34)
            s["events"].append([round(now, 3), "phrase_start", 0, s["phrases"][0]])
            s["phase"] = "typing"
            return

        if phase == "default_hold":
            if now - s["phase_start"] < s.get("default_hold", 2.6):
                return
            status = ""
            try:
                status = str(s["status_text"].get_text())
            except Exception:
                pass
            s["default_status"] = status
            s["events"].append([round(now, 3), "default_status", status])
            s["final_hold"] = s.get("default_after_hold", 1.0)
            s["phase"] = "final_hold"
            s["phase_start"] = now
            return

        if phase == "typing":
            tb = s["text_box"]
            phrase = s["phrases"][s["phrase_index"]]
            if now < s.get("next_char_at", 0.0):
                return
            if s["char_index"] < len(phrase):
                ch = phrase[s["char_index"]]
                s["typed"] += ch
                s["char_index"] += 1
                try:
                    tb.set_text(s["typed"])
                except Exception:
                    pass
                rng = s["typing_rng"]
                delay = rng.uniform(0.105, 0.175)
                if ch == " ":
                    delay += rng.uniform(0.14, 0.24)
                elif s["char_index"] in (3, 6) and rng.random() < 0.35:
                    delay += rng.uniform(0.06, 0.14)
                if s["char_index"] >= len(phrase):
                    s["next_char_at"] = now + rng.uniform(0.58, 0.88)
                else:
                    s["next_char_at"] = now + delay
                return
            # Full phrase is on screen: submit after the natural pause.
            try:
                s["rule_widget"].submit_rule()
            except Exception as exc:
                _abort(s, "submit_rule: " + repr(exc))
                return
            s["submitted"] = True
            s["submit_game"] = round(now, 3)
            s["submit_wall"] = time.time()
            # The first typed phrase replaces the authored 3-ability seed with slot 1;
            # each later phrase appends the next slot.
            s["expected_slots"] = s["phrase_index"] + 1
            s["events"].append([round(now, 3), "submit", s["phrase_index"], phrase])
            s["phase"] = "wait_resolve"
            return

        if phase == "wait_resolve":
            try:
                pending = bool(s["pc0"].get_editor_property("bRuleRequestPending"))
            except Exception:
                pending = False
            count = int(s["manager"].get_slot_count())
            if pending:
                if time.time() - s["submit_wall"] > 15.0:
                    _abort(s, "resolve_timeout")
                return
            if count >= s["expected_slots"]:
                status = ""
                try:
                    status = str(s["status_text"].get_text())
                except Exception:
                    pass
                model_used = False
                try:
                    model_used = bool(s["pc0"].get_editor_property("bLastResolutionFromModel"))
                except Exception:
                    pass
                phrase = s["phrases"][s["phrase_index"]]
                result = {
                    "index": s["phrase_index"],
                    "phrase": phrase,
                    "slot": count,
                    "status": status,
                    "from_model": model_used,
                    "submit_game": s.get("submit_game"),
                    "resolved_game": round(now, 3),
                }
                s["results"].append(result)
                s["events"].append([round(now, 3), "resolved", s["phrase_index"], status])
                _write_log(s)
                s["phase"] = "hold_result"
                s["phase_start"] = now
                return
            # Not pending and no new slot: the phrase was rejected.
            if time.time() - s["submit_wall"] > 0.35:
                status = ""
                last_error = ""
                try:
                    status = str(s["status_text"].get_text())
                except Exception:
                    pass
                try:
                    last_error = str(s["manager"].get_last_error())
                except Exception:
                    pass
                _abort(s, "phrase_rejected: %s | %s" % (status, last_error))
            return

        if phase == "hold_result":
            if now - s["phase_start"] < s.get("result_hold", 1.45):
                return
            if s["phrase_index"] < len(s["phrases"]) - 1:
                s["phase"] = "erasing"
                s["next_erase_at"] = now + s["typing_rng"].uniform(0.03, 0.06)
                s["events"].append([round(now, 3), "erase_start", s["phrase_index"]])
            else:
                s["phase"] = "final_hold"
                s["phase_start"] = now
                s["events"].append([round(now, 3), "final_hold"])
            return

        if phase == "erasing":
            if now < s.get("next_erase_at", 0.0):
                return
            tb = s["text_box"]
            if s["typed"]:
                s["typed"] = s["typed"][:-1]
                try:
                    tb.set_text(s["typed"])
                except Exception:
                    pass
                s["next_erase_at"] = now + s["typing_rng"].uniform(0.025, 0.05)
                return
            s["phrase_index"] += 1
            s["char_index"] = 0
            s["submitted"] = False
            _focus(tb)
            try:
                tb.set_text("")
            except Exception:
                pass
            s["next_char_at"] = now + s["typing_rng"].uniform(0.24, 0.38)
            s["events"].append([round(now, 3), "phrase_start", s["phrase_index"], s["phrases"][s["phrase_index"]]])
            s["phase"] = "typing"
            return

        if phase == "final_hold":
            if now - s["phase_start"] < s.get("final_hold", 1.65):
                return
            try:
                s["rule_widget"].bnd_evt_wbp_rule_input_done_button_k2_node_component_bound_event_7_on_button_clicked_event_delegate_signature()
            except Exception as exc:
                s["events"].append([round(now, 3), "done_fallback", repr(exc)])
                try:
                    s["pc0"].set_rule_widget_visible(False)
                except Exception as exc2:
                    _abort(s, "done_click: " + repr(exc2))
                    return
            s["done_game"] = round(now, 3)
            s["events"].append([round(now, 3), "done_clicked"])
            s["phase"] = "post_done"
            s["phase_start"] = now
            return

        if phase == "post_done":
            elapsed = now - s["phase_start"]
            limit = s.get("post_done_wait", 2.2)
            summaries = _component_summary((w0, w1))
            ready = all(row.get("count", 0) >= 3 for row in summaries)
            if not ready and elapsed < limit:
                return
            s["component_loadouts"] = summaries
            if not ready:
                s["errors"].append("loadout_not_replicated_both_worlds")
            s["preparation_end_game"] = round(now, 3)
            s["preparation_seconds"] = round(now - s.get("audio_start_game", now), 3)
            try:
                drv._hide_swords((w0, w1))
            except Exception:
                pass
            s["flow_doc"].update({
                "component_loadouts": summaries,
                "done_game": s.get("done_game"),
                "preparation_end_game": s["preparation_end_game"],
                "preparation_seconds": s["preparation_seconds"],
                "audio_start_game": s.get("audio_start_game"),
                "audio_start_wall": s.get("audio_start_wall"),
                "default_loadout": bool(s.get("default_loadout", False)),
                "default_click_game": s.get("default_click_game"),
                "default_status": s.get("default_status"),
            })
            _write_log(s)
            if s.get("dry_run", False):
                s["events"].append([round(now, 3), "dry_run_complete"])
                s["phase"] = "done"
                _write_log(s)
                stop()
                return
            try:
                wc_take_ctl.start_match_driver(
                    s["tag"], winners=s["winners"], seed=s["seed"],
                    omega=s["omega"], auto_tail=s["auto_tail"],
                    flow=s["flow_doc"], close_panel=False)
            except Exception as exc:
                _abort(s, "start_match_driver: " + repr(exc))
                return
            s["events"].append([round(now, 3), "match_driver_started"])
            s["phase"] = "driving"
            _write_log(s)
            stop()
            return
    except Exception as exc:
        try:
            tb_info = traceback.extract_tb(exc.__traceback__)
            where = (" @%s:%s" % (tb_info[-1].name, tb_info[-1].lineno)) if tb_info else ""
            if s is not None and len(s.get("errors", [])) < 20:
                s["errors"].append("tick: " + repr(exc) + where)
        except Exception:
            pass


def start(tag, seed=101, winners=(0, 0), omega=0.82, auto_tail=3.5, dilation=0.3,
          pre_roll=1.15, result_hold=1.45, final_hold=1.65, dry_run=False,
          exclude_elements=None, require_shield=False, ready_timeout_wall=45.0,
          hard_timeout_wall=420.0, default_loadout=False, default_hold=2.6,
          default_after_hold=1.0):
    global _S
    stop()
    _S = {
        "tag": tag,
        "seed": int(seed),
        "winners": list(winners),
        "omega": omega,
        "auto_tail": auto_tail,
        "dilation": dilation,
        "pre_roll": pre_roll,
        "result_hold": result_hold,
        "final_hold": final_hold,
        "dry_run": bool(dry_run),
        "exclude_elements": list(exclude_elements or []),
        "require_shield": bool(require_shield),
        "default_loadout": bool(default_loadout),
        "default_hold": default_hold,
        "default_after_hold": default_after_hold,
        "ready_timeout_wall": ready_timeout_wall,
        "hard_timeout_wall": hard_timeout_wall,
        "phase": "wait_ready",
        "phase_start": 0.0,
        "t0_wall": time.time(),
        "events": [],
        "errors": [],
        "results": [],
        "loadout": None,
        "flow_doc": None,
        "handle": None,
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
        "loadout": s.get("loadout"),
        "results": list(s.get("results", [])),
        "errors": list(s.get("errors", [])),
        "events": list(s.get("events", []))[-20:],
        "log_path": s.get("log_path"),
    }


def full_log():
    s = _S or {}
    data = dict(s.get("flow_doc") or {})
    data.update({
        "tag": s.get("tag"),
        "phase": s.get("phase"),
        "errors": list(s.get("errors", [])),
        "results": list(s.get("results", [])),
        "events": list(s.get("events", [])),
        "loadout": s.get("loadout"),
    })
    return data

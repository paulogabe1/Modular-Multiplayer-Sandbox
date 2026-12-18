"""Take controller for the portfolio clips: synchronized game audio + video capture.

The take runs under world time dilation (0.3x) so the 30 fps conform gets enough
rendered frames per game second. Global pitch modulation is set to the same factor
so the engine's mixer slows every non-UI source with the game, and the music bed
(normally flagged as a UI sound, which the global pitch scale skips) is restarted as
a regular in-world sound for the take. The recorded WAV is therefore a 0.3x tape of
the game audio that is resampled back up to game speed during conform.
"""

import json
import time

import unreal

WORLD_PATHS = (
    "/Game/ThirdPerson/UEDPIE_0_Lvl_ThirdPerson.Lvl_ThirdPerson",
    "/Game/ThirdPerson/UEDPIE_1_Lvl_ThirdPerson.Lvl_ThirdPerson",
)
WAV_FOLDER = "PortfolioClips"

_STATE = {}


def _saved_dir():
    try:
        path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    except Exception:
        path = "Saved/"
    path = path.replace("\\", "/")
    if not path.endswith("/"):
        path += "/"
    return path


def worlds():
    w0 = unreal.load_object(None, WORLD_PATHS[0])
    w1 = unreal.load_object(None, WORLD_PATHS[1])
    return w0, w1


def _set_max_undilated_frame_time(worlds, seconds=2.0):
    """Raise the WorldSettings frame-time clamp so an editor hitch (frame > 0.4 s
    undilated) no longer throws away game time. Without this the game clock drifts
    below wall*dilation and the real-time audio tape desyncs from the video."""
    out = []
    for world in worlds:
        if world is None:
            continue
        try:
            for ws in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.WorldSettings):
                try:
                    prev = float(ws.get_editor_property("max_undilated_frame_time"))
                except Exception:
                    prev = None
                ws.set_editor_property("max_undilated_frame_time", seconds)
                out.append({"world": world.get_name(), "prev": prev, "now": float(ws.get_editor_property("max_undilated_frame_time"))})
        except Exception as exc:
            out.append({"error": str(exc)})
    return out


def _get_music_bed(world):
    gs = unreal.GameplayStatics.get_game_state(world)
    if gs is None:
        return None
    bed = None
    try:
        comps = gs.get_components_by_class(unreal.AudioComponent)
    except Exception:
        comps = []
    for comp in comps:
        if bed is None:
            bed = comp
        try:
            if comp.is_playing():
                bed = comp
                break
        except Exception:
            pass
    if bed is not None and not unreal.SystemLibrary.is_valid(bed):
        bed = None
    return bed


def _prep_music_bed(world, pitch):
    info = {"found": False}
    bed = _get_music_bed(world)
    if bed is None:
        return info
    info["found"] = True
    try:
        snd = bed.get_editor_property("sound")
        info["sound"] = snd.get_name() if snd else None
    except Exception:
        info["sound"] = None
    try:
        info["volume"] = float(bed.get_editor_property("volume_multiplier"))
    except Exception:
        info["volume"] = None
    try:
        info["was_ui"] = bool(bed.get_editor_property("is_ui_sound"))
    except Exception:
        info["was_ui"] = None
    try:
        bed.stop()
    except Exception as exc:
        info["stop_error"] = str(exc)
    try:
        bed.set_ui_sound(False)
    except Exception as exc:
        info["ui_error"] = str(exc)
    try:
        bed.set_pitch_multiplier(1.0)
    except Exception:
        pass
    try:
        bed.play(0.0)
        info["playing"] = bool(bed.is_playing())
    except Exception as exc:
        info["play_error"] = str(exc)
    return info


def _restore_music_bed(world):
    bed = _get_music_bed(world)
    if bed is None:
        return
    try:
        bed.set_ui_sound(True)
    except Exception:
        pass


def _disable_app_volume():
    """Keep realtime PIE audio audible while the editor window is unfocused."""
    try:
        unreal.SystemLibrary.execute_console_command(None, "au.DisableAppVolume 1")
    except Exception:
        pass


def _solo_capture_device(w1):
    """Pin PIE audio focus to the world whose device is being recorded.

    The engine mutes every realtime PIE audio device except the focused window's
    device (UGameViewportClient::ReceivedFocus -> SetActiveDevice). Running
    au.Debug.SoloAudio in the client world solos that world's device instead, so
    window-focus changes can no longer mute or un-mute the capture mid-take.
    """
    try:
        unreal.SystemLibrary.execute_console_command(w1, "au.Debug.SoloAudio")
        return True
    except Exception:
        return False


def _clear_solo_capture_device(w1):
    try:
        unreal.SystemLibrary.execute_console_command(w1, "au.Debug.ClearSoloAudio")
    except Exception:
        pass


def _start_recording(w0, tag, expected_seconds):
    gs0 = unreal.GameplayStatics.get_game_state(w0)
    _w0, w1 = worlds()
    _solo_capture_device(w1)
    t_a = time.time()
    g_a = float(gs0.get_server_world_time_seconds())
    unreal.AudioMixerLibrary.start_recording_output(w1, expected_seconds)
    g_b = float(gs0.get_server_world_time_seconds())
    t_b = time.time()
    return t_a, t_b, g_a, g_b


def _stop_recording(w0, tag):
    gs0 = unreal.GameplayStatics.get_game_state(w0)
    _w0, w1 = worlds()
    t_a = time.time()
    g_a = float(gs0.get_server_world_time_seconds())
    unreal.AudioMixerLibrary.stop_recording_output(
        w1, unreal.AudioRecordingExportType.WAV_FILE, tag, WAV_FOLDER)
    g_b = float(gs0.get_server_world_time_seconds())
    t_b = time.time()
    _clear_solo_capture_device(w1)
    return t_a, t_b, g_a, g_b


def _write_json(rel_path, data):
    path = _saved_dir() + rel_path
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(data, handle)
    return path


def audio_probe_start(tag, dilation=0.3):
    w0, w1 = worlds()
    _disable_app_volume()
    unreal.GameplayStatics.set_global_time_dilation(w0, dilation)
    unreal.GameplayStatics.set_global_time_dilation(w1, dilation)
    unreal.GameplayStatics.set_global_pitch_modulation(w0, dilation, 0.0)
    unreal.GameplayStatics.set_global_pitch_modulation(w1, dilation, 0.0)
    bed = _prep_music_bed(w0, dilation)
    bed_w1 = _prep_music_bed(w1, dilation)
    t_a, t_b, g_a, g_b = _start_recording(w0, tag, 300.0)
    rec = {
        "tag": tag,
        "dilation": dilation,
        "kind": "probe",
        "audio_call_wall": [t_a, t_b],
        "audio_call_game": [g_a, g_b],
        "audio_start_wall": 0.5 * (t_a + t_b),
        "audio_start_game": 0.5 * (g_a + g_b),
        "bed": bed,
        "bed_w1": bed_w1,
    }
    _STATE["rec"] = rec
    return rec


def audio_probe_stop(tag):
    w0, w1 = worlds()
    rec = _STATE.get("rec") or {"tag": tag, "kind": "probe"}
    t_a, t_b, g_a, g_b = _stop_recording(w0, tag)
    rec["audio_end_call_wall"] = [t_a, t_b]
    rec["audio_end_call_game"] = [g_a, g_b]
    rec["audio_end_wall"] = 0.5 * (t_a + t_b)
    rec["audio_end_game"] = 0.5 * (g_a + g_b)
    rec["wall_seconds"] = rec["audio_end_wall"] - rec["audio_start_wall"]
    rec["game_seconds"] = rec["audio_end_game"] - rec["audio_start_game"]
    if rec["wall_seconds"] > 0:
        rec["slope"] = rec["game_seconds"] / rec["wall_seconds"]
    rec["wav"] = "Saved/BouncedWavFiles/%s/%s.wav" % (WAV_FOLDER, tag)
    _STATE["rec"] = rec
    _write_json("PortfolioClips/%s_audio_timing.json" % tag, rec)
    try:
        unreal.GameplayStatics.set_global_pitch_modulation(w0, 1.0, 0.0)
        unreal.GameplayStatics.set_global_pitch_modulation(w1, 1.0, 0.0)
        unreal.GameplayStatics.set_global_time_dilation(w0, 1.0)
        unreal.GameplayStatics.set_global_time_dilation(w1, 1.0)
        _restore_music_bed(w0)
        _restore_music_bed(w1)
    except Exception as exc:
        rec["restore_error"] = str(exc)
    return rec


def begin_take(tag, winners=(0, 0), seed=301, dilation=0.3, omega=0.82, auto_tail=3.5):
    import wc_clip_driver as drv
    w0, w1 = worlds()
    _disable_app_volume()
    clamp = _set_max_undilated_frame_time((w0, w1), 2.0)
    drv.start(winners=winners, omega=omega, dilation=dilation, seed=seed)
    drv._S["auto_tag"] = tag
    drv._S["auto_tail"] = auto_tail
    drv._S["auto_finished"] = False
    unreal.GameplayStatics.set_global_pitch_modulation(w0, dilation, 0.0)
    unreal.GameplayStatics.set_global_pitch_modulation(w1, dilation, 0.0)
    bed = _prep_music_bed(w0, dilation)
    bed_w1 = _prep_music_bed(w1, dilation)
    t_a, t_b, g_a, g_b = _start_recording(w0, tag, 900.0)
    rec = {
        "tag": tag,
        "dilation": dilation,
        "kind": "take",
        "winners": [int(v) for v in winners],
        "seed": seed,
        "audio_call_wall": [t_a, t_b],
        "audio_call_game": [g_a, g_b],
        "audio_start_wall": 0.5 * (t_a + t_b),
        "audio_start_game": 0.5 * (g_a + g_b),
        "bed": bed,
        "bed_w1": bed_w1,
        "frame_clamp": clamp,
    }
    _STATE["rec"] = rec
    st = drv.status(tail_events=8, tail_samples=1)
    return {"rec": rec, "status": st}


def prepare_take(tag, winners=(0, 0), seed=0, dilation=0.3, flow=None):
    """Apply the capture settings and start the audio recording before rule typing.

    The arena take starts on the rule panel, so the recording begins there and runs
    continuously through typing and the match instead of being cut at the panel close.
    """
    w0, w1 = worlds()
    _disable_app_volume()
    clamp = _set_max_undilated_frame_time((w0, w1), 2.0)
    unreal.GameplayStatics.set_global_time_dilation(w0, dilation)
    unreal.GameplayStatics.set_global_time_dilation(w1, dilation)
    unreal.GameplayStatics.set_global_pitch_modulation(w0, dilation, 0.0)
    unreal.GameplayStatics.set_global_pitch_modulation(w1, dilation, 0.0)
    bed = _prep_music_bed(w0, dilation)
    bed_w1 = _prep_music_bed(w1, dilation)
    t_a, t_b, g_a, g_b = _start_recording(w0, tag, 900.0)
    rec = {
        "tag": tag,
        "dilation": dilation,
        "kind": "take",
        "winners": [int(v) for v in winners],
        "seed": seed,
        "audio_call_wall": [t_a, t_b],
        "audio_call_game": [g_a, g_b],
        "audio_start_wall": 0.5 * (t_a + t_b),
        "audio_start_game": 0.5 * (g_a + g_b),
        "bed": bed,
        "bed_w1": bed_w1,
        "frame_clamp": clamp,
        "flow": flow or {},
    }
    _STATE["rec"] = rec
    _STATE["finished"] = None
    return rec


def start_match_driver(tag, winners=(0, 0), seed=0, omega=0.82, auto_tail=3.5, flow=None, close_panel=False):
    """Starts the two-player match driver on the already-recording take."""
    import wc_clip_driver as drv
    rec = _STATE.get("rec") or {"tag": tag, "kind": "take", "dilation": 0.3}
    if flow is not None:
        rec["flow"] = flow
    _STATE["rec"] = rec
    drv.start(winners=winners, omega=omega, dilation=rec.get("dilation", 0.3), seed=seed,
              close_panel=close_panel)
    drv._S["auto_tag"] = tag
    drv._S["auto_tail"] = auto_tail
    drv._S["auto_finished"] = False
    drv._S["flow"] = rec.get("flow", {})
    w0, _w1 = worlds()
    try:
        gs0 = unreal.GameplayStatics.get_game_state(w0)
        rec["driver_start_game"] = float(gs0.get_server_world_time_seconds())
    except Exception:
        rec["driver_start_game"] = None
    rec["driver_start_wall"] = time.time()
    return {"rec": rec, "status": drv.status(tail_events=8, tail_samples=1)}


def finish_take_from_tick(tag, s):
    """Called from the driver's slate tick once the match has ended: stops the audio
    recording and writes the driver log + timing json without needing any Python call
    from outside the game thread (so the take runs at a constant dilation throughout)."""
    w0, _w1 = worlds()
    rec = _STATE.get("rec") or {"tag": tag, "kind": "take"}
    t_a, t_b, g_a, g_b = _stop_recording(w0, tag)
    rec["audio_end_call_wall"] = [t_a, t_b]
    rec["audio_end_call_game"] = [g_a, g_b]
    rec["audio_end_wall"] = 0.5 * (t_a + t_b)
    rec["audio_end_game"] = 0.5 * (g_a + g_b)
    rec["wall_seconds"] = rec["audio_end_wall"] - rec["audio_start_wall"]
    rec["game_seconds"] = rec["audio_end_game"] - rec["audio_start_game"]
    if rec["wall_seconds"] > 0:
        rec["slope"] = rec["game_seconds"] / rec["wall_seconds"]
    rec["wav"] = "Saved/BouncedWavFiles/%s/%s.wav" % (WAV_FOLDER, tag)
    _STATE["rec"] = rec
    log = {
        "t0": s.get("t0"),
        "events": s.get("events", []),
        "samples": s.get("samples", []),
        "loadouts": s.get("loadouts", []),
        "flow": rec.get("flow", {}),
        "take": rec,
    }
    _write_json("PortfolioClips/%s_driver_log.json" % tag, log)
    _write_json("PortfolioClips/%s_audio_timing.json" % tag, rec)
    if rec.get("flow"):
        _write_json("PortfolioClips/%s_flow_log.json" % tag, rec.get("flow"))
    _STATE["finished"] = tag
    return rec


def end_take(tag):
    import wc_clip_driver as drv
    w0, w1 = worlds()
    rec = _STATE.get("rec") or {"tag": tag, "kind": "take"}
    t_a, t_b, g_a, g_b = _stop_recording(w0, tag)
    rec["audio_end_call_wall"] = [t_a, t_b]
    rec["audio_end_call_game"] = [g_a, g_b]
    rec["audio_end_wall"] = 0.5 * (t_a + t_b)
    rec["audio_end_game"] = 0.5 * (g_a + g_b)
    rec["wall_seconds"] = rec["audio_end_wall"] - rec["audio_start_wall"]
    rec["game_seconds"] = rec["audio_end_game"] - rec["audio_start_game"]
    if rec["wall_seconds"] > 0:
        rec["slope"] = rec["game_seconds"] / rec["wall_seconds"]
    rec["wav"] = "Saved/BouncedWavFiles/%s/%s.wav" % (WAV_FOLDER, tag)
    _STATE["rec"] = rec
    log = drv.full_log()
    log["loadouts"] = drv._S.get("loadouts", []) if drv._S else []
    log["flow"] = (drv._S.get("flow", {}) if drv._S else {})
    log["take"] = rec
    log_path = _write_json("PortfolioClips/%s_driver_log.json" % tag, log)
    timing_path = _write_json("PortfolioClips/%s_audio_timing.json" % tag, rec)
    try:
        drv.stop()
    except Exception:
        pass
    return {
        "rec": rec,
        "log_path": log_path,
        "timing_path": timing_path,
        "events_tail": log["events"][-14:],
    }


def abort_recording(tag, reason=""):
    """Stops and exports a take that failed before the match driver started."""
    w0, _w1 = worlds()
    rec = _STATE.get("rec") or {"tag": tag, "kind": "take"}
    try:
        if rec.get("audio_end_wall") is None:
            t_a, t_b, g_a, g_b = _stop_recording(w0, tag)
            rec["audio_end_call_wall"] = [t_a, t_b]
            rec["audio_end_call_game"] = [g_a, g_b]
            rec["audio_end_wall"] = 0.5 * (t_a + t_b)
            rec["audio_end_game"] = 0.5 * (g_a + g_b)
            rec["wall_seconds"] = rec["audio_end_wall"] - rec.get("audio_start_wall", rec["audio_end_wall"])
            rec["game_seconds"] = rec["audio_end_game"] - rec.get("audio_start_game", rec["audio_end_game"])
            if rec["wall_seconds"] > 0:
                rec["slope"] = rec["game_seconds"] / rec["wall_seconds"]
            rec["wav"] = "Saved/BouncedWavFiles/%s/%s.wav" % (WAV_FOLDER, tag)
        rec["aborted"] = reason
        _STATE["rec"] = rec
        _write_json("PortfolioClips/%s_audio_timing.json" % tag, rec)
    except Exception as exc:
        rec["abort_error"] = repr(exc)
    return rec


def state():
    return _STATE

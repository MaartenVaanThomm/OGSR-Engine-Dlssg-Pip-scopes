"""Verify N5 Vulkan live-world resize, minimize/suspend, restore/resume, and 1440p recovery runs.

Author: Gemini 4 Hydrogen Medium. CPU only.

Usage:
    py -3.11 -B check_world_window.py RUN_DIR
"""

import argparse
from datetime import datetime
import json
from pathlib import Path
import re
import sys

REQUIRED_ARGS = frozenset({
    "-renderer_r5_vk",
    "-vk_validation",
    "-vk_controls",
    "-vk_world",
    "-vk_textures",
    "-vk_surface",
    "-vk_live",
    "-vk_foliage",
    "-vk_atmosphere",
    "-immersion_replay",
})

ALLOWED_LOADER_WARNING = re.compile(
    r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? "
    r"does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*"
)
RE_TS = re.compile(r"^\[(\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3})\]")
RE_READY = re.compile(r"R5VK game ready hwnd=([0-9a-fA-F]+) slots=2 validation=1\b")
RE_RECORDED = re.compile(
    r"R5VK world recorded generation=(\d+) extent=(\d+x\d+) "
    r"draws=(\d+) triangles=(\d+) slot=(\d+) serial=(\d+)\b"
)
RE_PRESENTED = re.compile(r"R5VK world presented generation=(\d+) serial=(\d+)\b")
RE_LIVE = re.compile(
    r"R5VK live (suspended|resumed) frame=(\d+) iconic=([01]) client=(\d+x\d+)\b"
)
RE_CORDON = re.compile(
    r"CORDONLIVE play=(\d+) dev=(\d+) .* invalid=(\d+)\b"
)
RE_SWAPCHAIN = re.compile(
    r"R5VK game vkwsi: swapchain (\d+x\d+) \S+ \S+ images=\d+ retired=([01])\b"
)
RE_RETIRED_DESTROYED = re.compile(
    r"R5VK game vkwsi: retired swapchain destroyed after (\d+) presents\b"
)
RE_VKWSI_DESTROYED = re.compile(
    r"R5VK game vkwsi: destroyed \(swapchains created=(\d+) destroyed=(\d+)\)"
)

FRAME_COUNT = 2551
COMPLETED_FRAMES = FRAME_COUNT + 10


def require(condition, reason):
    """Raise ValueError with a pathless reason when condition is false."""
    if not condition:
        raise ValueError(reason)


def _read_json(path, label):
    require(path.is_file(), f"missing {label}")
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise ValueError(f"invalid {label}: {type(exc).__name__}") from exc
    require(isinstance(data, dict), f"invalid {label}: expected object")
    return data


def _parse_ts(line, label):
    m = RE_TS.match(line)
    require(m is not None, f"missing timestamp on {label}")
    return datetime.strptime(m.group(1), "%d.%m.%y %H:%M:%S.%f")


def _parse_counters(text, prefix):
    matches = re.findall(re.escape(prefix) + r"([^\r\n]+)", text)
    require(len(matches) == 1, f"expected single {prefix.strip()} line, found {len(matches)}")
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", matches[0])}


def _check_run_json(run):
    require(run.get("exit") == 0, "run.json exit is not 0")
    require(run.get("expected", 0) == 0, "run.json expected is not 0")
    require(run.get("restored") is True, "run.json restored is not true")
    require(not run.get("windowError"), "run.json windowError present")
    args = run.get("args")
    require(isinstance(args, str) and bool(args.strip()), "run.json missing args")
    tokens = set(args.split())
    missing = sorted(REQUIRED_ARGS - tokens)
    require(not missing, f"run.json missing required flags: {' '.join(missing)}")
    return len(tokens)


def _check_window_json(win, ready_hwnd_hex):
    require(win.get("schema") == "vk_world_window_v1", "window.json unexpected schema")
    hwnd_str = win.get("hwnd")
    require(isinstance(hwnd_str, str) and bool(hwnd_str.strip()), "window.json missing hwnd")
    try:
        win_hwnd = int(hwnd_str, 16)
        log_hwnd = int(ready_hwnd_hex, 16)
    except ValueError as exc:
        raise ValueError("invalid hwnd hex") from exc
    require(win_hwnd != 0 and win_hwnd == log_hwnd, "hwnd mismatch between window.json and game.log")

    elapsed_ms = win.get("elapsedMs")
    require(isinstance(elapsed_ms, int) and elapsed_ms >= 0, "window.json invalid elapsedMs")

    rd = win.get("readiness")
    require(isinstance(rd, dict), "window.json missing readiness")
    require(isinstance(rd.get("play"), int) and rd["play"] >= 100, "readiness play < 100")
    require(isinstance(rd.get("dev"), int) and rd["dev"] >= 0, "readiness invalid dev")
    require(rd.get("client") == [2560, 1440], "readiness client is not 2560x1440")
    require(isinstance(rd.get("matched1440Count"), int) and rd["matched1440Count"] >= 3, "readiness matched1440Count < 3")
    require(isinstance(rd.get("firstSerial"), int) and isinstance(rd.get("lastSerial"), int)
            and 0 <= rd["firstSerial"] <= rd["lastSerial"], "readiness invalid serial range")
    require(isinstance(rd.get("elapsedMs"), int) and 0 <= rd["elapsedMs"] <= elapsed_ms, "readiness invalid elapsedMs")

    r720 = win.get("resizeTo720")
    require(isinstance(r720, dict), "window.json missing resizeTo720")
    require(r720.get("initialClient") == [2560, 1440], "resizeTo720 initialClient is not 2560x1440")
    require(r720.get("finalClient") == [1280, 720], "resizeTo720 finalClient is not 1280x720")
    require(r720.get("extent") == "1280x720", "resizeTo720 extent is not 1280x720")
    require(isinstance(r720.get("matchedCount"), int) and r720["matchedCount"] >= 2, "resizeTo720 matchedCount < 2")
    require(rd["elapsedMs"] <= r720["startMs"] <= r720["clientObservedMs"] <= r720["renderedMs"],
            "resizeTo720 timestamps out of order")
    require(rd["lastSerial"] < r720["firstSerial"] <= r720["lastSerial"], "resizeTo720 invalid serial range")

    mr = win.get("minimizeAndRestore")
    require(isinstance(mr, dict), "window.json missing minimizeAndRestore")
    require(mr.get("initialIconic") is False, "minimizeAndRestore initialIconic is not false")
    require(mr.get("minimizedIconic") is True, "minimizeAndRestore minimizedIconic is not true")
    require(mr.get("heldIconic") is True, "minimizeAndRestore heldIconic is not true")
    require(mr.get("restoredIconic") is False, "minimizeAndRestore restoredIconic is not false")
    require(mr.get("restoredClient") == [1280, 720], "minimizeAndRestore restoredClient is not 1280x720")
    require(isinstance(mr.get("dwellMs"), int) and mr["dwellMs"] >= 450, "minimizeAndRestore dwellMs < 450")
    require(r720["renderedMs"] <= mr["minimizeStartMs"] <= mr["suspendedObservedMs"]
            <= mr["restoreStartMs"] <= mr["resumedObservedMs"], "minimizeAndRestore timestamps out of order")
    require(mr.get("sameDevFrame") is True, "minimizeAndRestore sameDevFrame is not true")

    susp_m = mr.get("suspendedMarker")
    res_m = mr.get("resumedMarker")
    require(isinstance(susp_m, dict) and isinstance(res_m, dict), "minimizeAndRestore missing markers")
    require(susp_m.get("iconic") == 1, "suspendedMarker iconic is not 1")
    require(res_m.get("iconic") == 0, "resumedMarker iconic is not 0")
    require(res_m.get("client") == "1280x720", "resumedMarker client is not 1280x720")
    require(susp_m.get("frame") == res_m.get("frame"), "suspendedMarker and resumedMarker frame mismatch")
    require(mr.get("fresh720Extent") == "1280x720", "fresh720Extent is not 1280x720")
    require(isinstance(mr.get("fresh720MatchedCount"), int) and mr["fresh720MatchedCount"] >= 2,
            "fresh720MatchedCount < 2")
    require(r720["lastSerial"] < mr["fresh720FirstSerial"] <= mr["fresh720LastSerial"],
            "fresh720 invalid serial range")

    r1440 = win.get("resizeTo1440")
    require(isinstance(r1440, dict), "window.json missing resizeTo1440")
    require(r1440.get("initialClient") == [1280, 720], "resizeTo1440 initialClient is not 1280x720")
    require(r1440.get("finalClient") == [2560, 1440], "resizeTo1440 finalClient is not 2560x1440")
    require(r1440.get("extent") == "2560x1440", "resizeTo1440 extent is not 2560x1440")
    require(isinstance(r1440.get("matchedCount"), int) and r1440["matchedCount"] >= 2, "resizeTo1440 matchedCount < 2")
    require(mr["resumedObservedMs"] <= r1440["startMs"] <= r1440["clientObservedMs"]
            <= r1440["renderedMs"] <= elapsed_ms, "resizeTo1440 timestamps out of order")
    require(mr["fresh720LastSerial"] < r1440["firstSerial"] <= r1440["lastSerial"],
            "resizeTo1440 invalid serial range")


def _check_serial_range(by_serial, first_s, last_s, expected_extent, min_count, label):
    require(first_s in by_serial and last_s in by_serial, f"{label} serial bounds missing in game.log")
    matched = [by_serial[s] for s in range(first_s, last_s + 1) if s in by_serial]
    require(len(matched) == (last_s - first_s + 1), f"{label} serial gap inside range")
    require(len(matched) >= min_count, f"{label} matched count {len(matched)} < {min_count}")
    for entry in matched:
        require(entry["extent"] == expected_extent,
                f"{label} serial {entry['serial']} extent {entry['extent']} != {expected_extent}")
    return matched


def check(run_dir):
    """Validate a Vulkan world-window run directory and return a pathless summary dict."""
    folder = Path(run_dir)
    require(folder.is_dir(), "run directory does not exist")

    run = _read_json(folder / "run.json", "run.json")
    flag_count = _check_run_json(run)

    log_path = folder / "game.log"
    require(log_path.is_file(), "missing game.log")
    text = log_path.read_text(encoding="utf-8", errors="replace")

    require(
        not re.search(r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|R5VK game validation error", text),
        "fatal error, validation error, or forbidden D3D in game.log",
    )
    notices = re.findall(r"R5VK game validation warning: (.*)", text)
    for notice in notices:
        require(ALLOWED_LOADER_WARNING.fullmatch(notice), "unexpected validation warning in game.log")

    for marker in (
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation",
        "slots=2 validation=1",
        "R5VK live entering object creation",
        f"immersion_replay: done frames={COMPLETED_FRAMES} ",
        "R5VK world unloaded generation=1",
        "R5VK game closing",
        "R5VK game exit=0",
    ):
        require(marker in text, f"missing log marker: {marker}")

    ready_matches = RE_READY.findall(text)
    require(len(ready_matches) == 1, f"expected 1 R5VK game ready line, found {len(ready_matches)}")
    ready_hwnd_hex = ready_matches[0]

    win = _read_json(folder / "window.json", "window.json")
    _check_window_json(win, ready_hwnd_hex)

    vkui_td = _parse_counters(text, "VKUI teardown ")
    ui_td = _parse_counters(text, "R5VK game UI teardown ")
    game_td = _parse_counters(text, "R5VK game teardown ")
    require(vkui_td["drawFailures"] == 0, "VKUI drawFailures != 0")
    require(game_td["validationErrors"] == 0 and game_td["validationWarnings"] == 0,
            "teardown validationErrors or validationWarnings != 0")
    require(ui_td["uiFrames"] == ui_td["uiPresented"] > 0, "unbalanced UI presents")
    require(game_td["begun"] == game_td["presented"] > ui_td["uiPresented"],
            "unbalanced total presents")

    vkwsi_dest = RE_VKWSI_DESTROYED.findall(text)
    require(len(vkwsi_dest) == 1, f"expected 1 vkwsi destroyed line, found {len(vkwsi_dest)}")
    wsi_created, wsi_destroyed = int(vkwsi_dest[0][0]), int(vkwsi_dest[0][1])
    require(
        game_td["swapchainsCreated"] == game_td["swapchainsDestroyed"] == wsi_created == wsi_destroyed,
        "swapchain create/destroy mismatch",
    )

    lines = text.splitlines()
    swapchains = []
    retired_destroyed = 0
    recorded = []
    presented = []
    live_events = []
    cordon_plays = []

    for idx, line in enumerate(lines):
        if "R5VK game vkwsi: swapchain " in line:
            m = RE_SWAPCHAIN.search(line)
            require(m is not None, f"malformed swapchain line at {idx + 1}")
            swapchains.append({"line": idx, "extent": m.group(1), "retired": int(m.group(2))})
        elif "R5VK game vkwsi: retired swapchain destroyed" in line:
            m = RE_RETIRED_DESTROYED.search(line)
            require(m is not None, f"malformed retired swapchain line at {idx + 1}")
            retired_destroyed += 1
        elif "R5VK world recorded " in line:
            m = RE_RECORDED.search(line)
            require(m is not None, f"malformed world recorded line at {idx + 1}")
            recorded.append({
                "line": idx,
                "generation": int(m.group(1)),
                "extent": m.group(2),
                "draws": int(m.group(3)),
                "triangles": int(m.group(4)),
                "slot": int(m.group(5)),
                "serial": int(m.group(6)),
            })
        elif "R5VK world presented " in line:
            m = RE_PRESENTED.search(line)
            require(m is not None, f"malformed world presented line at {idx + 1}")
            presented.append({
                "line": idx,
                "ts": _parse_ts(line, "world presented"),
                "generation": int(m.group(1)),
                "serial": int(m.group(2)),
            })
        elif "R5VK live suspended " in line or "R5VK live resumed " in line:
            m = RE_LIVE.search(line)
            require(m is not None, f"malformed live transition line at {idx + 1}")
            live_events.append({
                "line": idx,
                "state": m.group(1),
                "frame": int(m.group(2)),
                "iconic": int(m.group(3)),
                "client": m.group(4),
            })
        elif "CORDONLIVE " in line:
            m = RE_CORDON.search(line)
            require(m is not None, f"malformed CORDONLIVE line at {idx + 1}")
            require(int(m.group(3)) == 0, f"CORDONLIVE invalid != 0 at {idx + 1}")
            cordon_plays.append({
                "line": idx,
                "play": int(m.group(1)),
                "dev": int(m.group(2)),
            })

    # Swapchain creates / retires / destroys
    require(len(swapchains) == wsi_created >= 3, "expected at least 3 swapchain creations (1440->720->1440)")
    require(swapchains[0]["retired"] == 0 and swapchains[0]["extent"] == "2560x1440",
            "initial swapchain must be 2560x1440 with retired=0")
    require(all(s["retired"] == 1 for s in swapchains[1:]), "subsequent swapchains must have retired=1")
    require(retired_destroyed == len(swapchains) - 1, "retired swapchain destroy count mismatch")

    # Continuous CORDONLIVE plays 0..2550
    require(len(cordon_plays) == FRAME_COUNT, f"expected {FRAME_COUNT} CORDONLIVE lines, found {len(cordon_plays)}")
    base_dev = cordon_plays[0]["dev"]
    for i, c in enumerate(cordon_plays):
        require(c["play"] == i, f"CORDONLIVE play discontinuity at {i}")
        require(c["dev"] == base_dev + i, f"CORDONLIVE dev discontinuity at {i}")

    rd = win["readiness"]
    require(cordon_plays[rd["play"]]["dev"] == rd["dev"], "readiness play/dev mismatch with CORDONLIVE")

    # Recorded/presented pairs, serials, balanced present totals
    require(len(recorded) == len(presented) > 0, "world recorded/presented count mismatch")
    require(ui_td["uiPresented"] + len(recorded) == game_td["begun"],
            "loading UI prefix + world presents != begun")
    expected_serials = list(range(ui_td["uiPresented"], game_td["begun"]))
    by_serial = {}
    for idx, (rec, pres) in enumerate(zip(recorded, presented)):
        require(rec["generation"] == pres["generation"] == 1, f"generation mismatch at world frame {idx}")
        require(rec["serial"] == pres["serial"] == expected_serials[idx], f"serial mismatch at world frame {idx}")
        require(pres["line"] > rec["line"], f"world presented before recorded at serial {rec['serial']}")
        if idx > 0:
            require(pres["ts"] >= presented[idx - 1]["ts"], "non-monotonic world presented timestamp")
        by_serial[rec["serial"]] = {
            "serial": rec["serial"],
            "extent": rec["extent"],
            "rec_line": rec["line"],
            "pres_line": pres["line"],
        }

    # Exactly one suspended and one resumed on same frame with no world/replay progression between
    susp_events = [e for e in live_events if e["state"] == "suspended"]
    res_events = [e for e in live_events if e["state"] == "resumed"]
    require(len(susp_events) == 1 and len(res_events) == 1,
            f"expected 1 suspended and 1 resumed event, found {len(susp_events)}/{len(res_events)}")
    susp, res = susp_events[0], res_events[0]
    require(susp["line"] < res["line"], "resumed appeared before suspended")
    require(susp["frame"] == res["frame"], "suspended/resumed frame mismatch in game.log")

    mr = win["minimizeAndRestore"]
    require(
        susp["frame"] == mr["suspendedMarker"]["frame"]
        and susp["iconic"] == mr["suspendedMarker"]["iconic"]
        and susp["client"] == mr["suspendedMarker"]["client"],
        "suspended marker mismatch between window.json and game.log",
    )
    require(
        res["frame"] == mr["resumedMarker"]["frame"]
        and res["iconic"] == mr["resumedMarker"]["iconic"]
        and res["client"] == mr["resumedMarker"]["client"],
        "resumed marker mismatch between window.json and game.log",
    )

    for entry in recorded:
        require(not (susp["line"] < entry["line"] < res["line"]), "world recorded during suspension")
    for entry in presented:
        require(not (susp["line"] < entry["line"] < res["line"]), "world presented during suspension")
    for entry in cordon_plays:
        require(not (susp["line"] < entry["line"] < res["line"]), "CORDONLIVE progressed during suspension")

    # Cross-check receipt serial ranges and swapchain ordering
    r720 = win["resizeTo720"]
    r1440 = win["resizeTo1440"]
    m_ready = _check_serial_range(by_serial, rd["firstSerial"], rd["lastSerial"], "2560x1440", rd["matched1440Count"], "readiness")
    m_720 = _check_serial_range(by_serial, r720["firstSerial"], r720["lastSerial"], "1280x720", r720["matchedCount"], "resizeTo720")
    m_fresh = _check_serial_range(by_serial, mr["fresh720FirstSerial"], mr["fresh720LastSerial"], "1280x720", mr["fresh720MatchedCount"], "fresh720")
    m_1440 = _check_serial_range(by_serial, r1440["firstSerial"], r1440["lastSerial"], "2560x1440", r1440["matchedCount"], "resizeTo1440")

    require(m_720[-1]["pres_line"] < susp["line"], "resizeTo720 did not complete before suspension")
    require(m_fresh[0]["rec_line"] > res["line"], "fresh720 world render did not occur after restore")
    require(m_1440[0]["rec_line"] > m_fresh[-1]["pres_line"], "resizeTo1440 did not occur after fresh720")

    sw_720 = [s for s in swapchains if s["extent"] == "1280x720" and m_ready[-1]["pres_line"] < s["line"] < m_720[0]["rec_line"]]
    require(len(sw_720) >= 1, "missing 1280x720 swapchain before resizeTo720 render")
    sw_1440_back = [s for s in swapchains if s["extent"] == "2560x1440" and m_fresh[-1]["pres_line"] < s["line"] < m_1440[0]["rec_line"]]
    require(len(sw_1440_back) >= 1, "missing 2560x1440 swapchain before resizeTo1440 render")

    # Compute consecutive world present timestamp gaps excluding intentional suspension
    bracketing_idx = None
    for i in range(len(presented) - 1):
        if presented[i]["line"] < susp["line"] < res["line"] < presented[i + 1]["line"]:
            bracketing_idx = i
            break
    require(bracketing_idx is not None, "could not locate world presents bracketing suspension")

    bracketing_gap_ms = round(
        (presented[bracketing_idx + 1]["ts"] - presented[bracketing_idx]["ts"]).total_seconds() * 1000.0,
        3,
    )
    non_susp_gaps = [
        (presented[i + 1]["ts"] - presented[i]["ts"]).total_seconds() * 1000.0
        for i in range(len(presented) - 1)
        if i != bracketing_idx
    ]
    max_present_gap_ms = round(max(non_susp_gaps), 3) if non_susp_gaps else 0.0

    return {
        "ok": True,
        "flags": flag_count,
        "cordonPlays": len(cordon_plays),
        "uiPresents": ui_td["uiPresented"],
        "worldPresents": len(presented),
        "totalPresents": game_td["presented"],
        "swapchainsCreated": wsi_created,
        "swapchainsRetired": len(swapchains) - 1,
        "swapchainsDestroyed": wsi_destroyed,
        "loaderNotices": len(notices),
        "readinessPlay": rd["play"],
        "dwellMs": mr["dwellMs"],
        "suspendFrame": susp["frame"],
        "maxPresentGapMs": max_present_gap_ms,
        "bracketingGapMs": bracketing_gap_ms,
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description="Verify Vulkan world window run")
    parser.add_argument("run_dir", type=Path, help="Run directory containing run.json, window.json, and game.log")
    args = parser.parse_args(argv)
    try:
        summary = check(args.run_dir)
    except (ValueError, OSError, KeyError, json.JSONDecodeError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}, indent=2))
        return 1
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())

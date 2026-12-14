"""Verify a private N5.1 Vulkan live walk input run (-vk_walk, no replay).

Author: Gemini 4 Hydrogen (Medium), December 2026.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re

# Verified from ogsr_engine/xrGame/actor_defs.h (ACTOR_DEFS::EMoveCommand).
MC_FWD = 1 << 0
MC_BACK = 1 << 1
MC_LSTRAFE = 1 << 2
MC_RSTRAFE = 1 << 3
MC_ANY_MOVE = MC_FWD | MC_BACK | MC_LSTRAFE | MC_RSTRAFE

VKWALK_RE = re.compile(
    r"VKWALK dev=(\d+) ready=(\d+) alive=(\d+) paused=(\d+) precache=(\d+) "
    r"finite=(\d+) sector=(-?\d+) mstate=0x([0-9a-fA-F]+) "
    r"actor=([^\s]+) cam=([^\s]+) dir=([^\s]+) range=([^\s\r\n]+)"
)

MIN_SEGMENT_MOVE_M = 0.05
MIN_TURN_RAD = 0.0087  # ~0.5 degrees


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def parse_vec3(raw):
    if raw == "none":
        return None
    parts = raw.split(",")
    if len(parts) != 3:
        raise ValueError(f"invalid vec3: {raw}")
    vals = tuple(float(p) for p in parts)
    if not all(math.isfinite(v) for v in vals):
        raise ValueError(f"non-finite vec3: {raw}")
    return vals


def vec3_dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def vec3_angle(a, b):
    na = math.sqrt(sum(x * x for x in a))
    nb = math.sqrt(sum(x * x for x in b))
    if na <= 1e-8 or nb <= 1e-8:
        return 0.0
    dot = sum(x * y for x, y in zip(a, b)) / (na * nb)
    dot = max(-1.0, min(1.0, dot))
    return math.acos(dot)


def parse_vkwalk_samples(text):
    samples = []
    prev_dev = None
    for line in text.splitlines():
        if "VKWALK " not in line:
            continue
        m = VKWALK_RE.search(line)
        require(m is not None, f"malformed VKWALK line: {line}")
        dev = int(m.group(1))
        if prev_dev is not None:
            require(dev > prev_dev, f"non-monotonic VKWALK dev: {prev_dev} -> {dev}")
        prev_dev = dev
        ready = int(m.group(2))
        alive = int(m.group(3))
        paused = int(m.group(4))
        precache = int(m.group(5))
        finite = int(m.group(6))
        sector = int(m.group(7))
        mstate = int(m.group(8), 16)
        actor = parse_vec3(m.group(9))
        cam = parse_vec3(m.group(10))
        cam_dir = parse_vec3(m.group(11))
        range_raw = m.group(12)
        forward_range = None if range_raw == "none" else float(range_raw)
        if forward_range is not None:
            require(math.isfinite(forward_range) and forward_range >= 0.0, f"invalid range: {range_raw}")
        samples.append(
            dict(
                dev=dev,
                ready=ready,
                alive=alive,
                paused=paused,
                precache=precache,
                finite=finite,
                sector=sector,
                mstate=mstate,
                actor=actor,
                cam=cam,
                dir=cam_dir,
                range=forward_range,
            )
        )
    return samples


def segment_samples(samples, start_dev, end_dev):
    return [s for s in samples if start_dev <= s["dev"] <= end_dev]


def max_displacement(segs, field):
    origin = segs[0][field]
    return max(vec3_dist(origin, s[field]) for s in segs[1:])


def max_turn_angle(segs):
    origin = segs[0]["dir"]
    return max(vec3_angle(origin, s["dir"]) for s in segs[1:])


def check(folder):
    folder = Path(folder)
    run_data = json.loads((folder / "run.json").read_bytes())
    require(run_data.get("exit") == 0 and run_data.get("restored") is True, "exit or restoration")

    args_tokens = str(run_data.get("args", "")).split()
    for required_flag in ("-renderer_r5_vk", "-vk_world", "-vk_live", "-vk_walk"):
        require(required_flag in args_tokens, f"missing required arg {required_flag}")
    for forbidden_flag in ("-immersion_replay", "-immersion_sim", "-immersion_reference"):
        require(forbidden_flag not in args_tokens, f"forbidden replay/sim arg {forbidden_flag}")

    window = json.loads((folder / "window.json").read_bytes())
    require(window.get("schema") == "vk_walk_input_v1", "unexpected window.json schema")
    require(window.get("success") is True and window.get("error") is None, "window.json did not succeed")
    require(isinstance(window.get("pid"), int) and window["pid"] > 0, "invalid pid in window.json")
    hwnd_str = window.get("hwnd", "")
    require(bool(re.fullmatch(r"0x[0-9a-fA-F]+", hwnd_str)), "invalid hwnd in window.json")
    start_dev = window.get("startDev")
    end_dev = window.get("endDev")
    require(isinstance(start_dev, int) and isinstance(end_dev, int) and end_dev > start_dev,
            "invalid startDev/endDev progression in window.json")
    require(window.get("devAdvanced") == end_dev - start_dev, "devAdvanced mismatch in window.json")

    timeline = window.get("timeline")
    require(isinstance(timeline, list) and len(timeline) >= 5, "missing or short timeline")
    prev_end_ms = -1
    by_name = {}
    order = []
    for step in timeline:
        name = step.get("name")
        require(isinstance(name, str) and name not in by_name, f"duplicate or invalid timeline step {name}")
        s_ms, e_ms = step.get("startMs"), step.get("endMs")
        s_dev, e_dev = step.get("startDev"), step.get("endDev")
        require(isinstance(s_ms, int) and isinstance(e_ms, int) and s_ms >= prev_end_ms and e_ms >= s_ms,
                f"non-monotonic timeline ms at {name}")
        require(isinstance(s_dev, int) and isinstance(e_dev, int) and e_dev >= s_dev,
                f"non-monotonic timeline dev at {name}")
        prev_end_ms = e_ms
        by_name[name] = step
        order.append(name)

    expected_sequence = ["hold_s", "hold_w", "mouse_turn", "hold_d", "wm_close"]
    seq_indices = []
    for req_name in expected_sequence:
        require(req_name in by_name, f"missing timeline step {req_name}")
        seq_indices.append(order.index(req_name))
    require(seq_indices == sorted(seq_indices), "timeline steps out of order")

    raw = (folder / "game.log").read_bytes()
    text = raw.decode(errors="replace")
    require(
        not re.search(
            r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|"
            r"R5VK game validation error|immersion_replay|ImmersionReplay|R5VK game loading canceled",
            text,
        ),
        "failure, R4, replay, or loading cancellation marker in game.log",
    )

    notices = re.findall(r"R5VK game validation warning: (.*)", text)
    for notice in notices:
        require(
            re.fullmatch(
                r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*",
                notice,
            ),
            f"unexpected validation warning: {notice}",
        )

    hwnd_match = re.search(r"R5VK game ready hwnd=([0-9a-fA-F]+) slots=", text)
    require(hwnd_match is not None, "missing R5VK game ready hwnd")
    require(int(hwnd_match.group(1), 16) == int(hwnd_str, 16), "window.json hwnd mismatch with game.log")

    pos = 0
    for marker in (
        "R5VK requested=renderer_r5_vk mode=game",
        "validation layer VK_LAYER_KHRONOS_validation",
        "R5VK game ready hwnd=",
        "VKWALK ",
        "R5VK game closing",
        "R5VK game teardown ",
        "R5VK game exit=0",
    ):
        idx = text.find(marker, pos)
        require(idx != -1, f"missing or unordered marker: {marker}")
        pos = idx + len(marker)

    teardown_lines = re.findall(r"R5VK game teardown ([^\r\n]+)", text)
    require(len(teardown_lines) == 1, "missing or duplicate R5VK game teardown")
    teardown = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", teardown_lines[0])}
    require(teardown.get("validationErrors") == 0 and teardown.get("validationWarnings") == 0,
            "nonzero validation errors or warnings in teardown")
    require(teardown.get("begun", 0) > 0 and teardown.get("begun") == teardown.get("presented"),
            "present balance mismatch in teardown")

    samples = parse_vkwalk_samples(text)
    require(len(samples) > 0, "no VKWALK samples in game.log")
    active_samples = segment_samples(samples, start_dev, end_dev)
    require(len(active_samples) >= 4, "insufficient VKWALK samples in active input window")
    for s in active_samples:
        require(
            s["ready"] == 1 and s["alive"] == 1 and s["paused"] == 0 and s["precache"] == 0 and s["finite"] == 1,
            f"invalid VKWALK state at dev={s['dev']}",
        )
        require(s["actor"] is not None and s["cam"] is not None and s["dir"] is not None,
                f"missing VKWALK vectors at dev={s['dev']}")

    segment_metrics = {}
    for seg_name, expected_bit in (("hold_s", MC_BACK), ("hold_w", MC_FWD), ("hold_d", MC_RSTRAFE)):
        step = by_name[seg_name]
        require(step["endDev"] > step["startDev"], f"no dev advancement in {seg_name}")
        segs = segment_samples(active_samples, step["startDev"], step["endDev"])
        require(len(segs) >= 2, f"insufficient VKWALK samples in {seg_name}")
        require(any((s["mstate"] & expected_bit) != 0 for s in segs),
                f"expected mstate bit 0x{expected_bit:x} not observed in {seg_name}")
        actor_move = max_displacement(segs, "actor")
        cam_move = max_displacement(segs, "cam")
        require(actor_move >= MIN_SEGMENT_MOVE_M, f"insufficient actor movement in {seg_name}: {actor_move:.4f}m")
        require(cam_move >= MIN_SEGMENT_MOVE_M, f"insufficient camera movement in {seg_name}: {cam_move:.4f}m")
        segment_metrics[seg_name] = dict(
            samples=len(segs),
            actor_move_m=round(actor_move, 4),
            cam_move_m=round(cam_move, 4),
            observed_mstate_bits=sorted({s["mstate"] for s in segs}),
        )

    turn_step = by_name["mouse_turn"]
    require(turn_step["endDev"] > turn_step["startDev"], "no dev advancement in mouse_turn")
    turn_segs = segment_samples(active_samples, turn_step["startDev"], turn_step["endDev"])
    require(len(turn_segs) >= 2, "insufficient VKWALK samples in mouse_turn")
    turn_rad = max_turn_angle(turn_segs)
    require(turn_rad >= MIN_TURN_RAD, f"insufficient camera turn in mouse_turn: {turn_rad:.4f} rad")
    segment_metrics["mouse_turn"] = dict(
        samples=len(turn_segs),
        turn_rad=round(turn_rad, 4),
        turn_deg=round(math.degrees(turn_rad), 2),
    )

    return dict(
        log_sha256=hashlib.sha256(raw).hexdigest(),
        vkwalk_samples=len(samples),
        active_samples=len(active_samples),
        start_dev=start_dev,
        end_dev=end_dev,
        teardown=teardown,
        segments=segment_metrics,
        general_notices=len(notices),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    print(json.dumps(check(parser.parse_args().run_dir), indent=2))

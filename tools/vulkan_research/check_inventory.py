#!/usr/bin/env python3
"""Offline N6.3 inventory UI interaction and state verifier (R4 vs Vulkan).

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only, Python standard library only.
Updated for N6.3 LEVELUILOGO verification by Gemini 4 Hydrogen (Medium).

Reused/ported credits:
- Portable receipt parser and FNV-1a64 helpers ported from
  tools/vulkan_research/check_flat_cordon.py (Author: Gemini 4 Hydrogen (Medium)) and
  tools/renderer_research/level_ui/level_ui.py (Author: Mistral Vibe).
- Log/route verification structure modeled on
  tools/renderer_research/level_action/level_action.py (Author: MiMo-V2.6-Pro) and
  tools/vulkan_research/check_live_cordon.py (Author: GPT-6.3 Astra).

Usage:
    py -3.11 -B check_inventory.py R4_RUN VK_RUN
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

ROLE_ARTWORK, ROLE_GLYPH, ROLE_INVERSE, ROLE_RETICLE, ROLE_MOVIE, ROLE_TINTEDGLYPH = 1, 2, 3, 4, 5, 6
ROLE_NAMES = {
    1: "Artwork",
    2: "Glyph",
    3: "Inverse",
    4: "Reticle",
    5: "Movie",
    6: "TintedGlyph",
}
FONT_ROLES = (ROLE_GLYPH, ROLE_INVERSE, ROLE_TINTEDGLYPH)

MAX_DIM = 16384
MAX_DRAWS = 4096
MAX_VERTICES = 262144
MAX_LOG_BYTES = 256 * 1024 * 1024
MAX_RUN_JSON_BYTES = 1024 * 1024
MAX_ROUTE_BYTES = 64 * 1024 * 1024
MAX_RECEIPT_BYTES = (MAX_DRAWS * 14 + MAX_VERTICES * 5) * 4 + 4096
MAX_U32 = 0xFFFFFFFF

EXPECTED_LEVEL = "l01_escape"
PLAY_FIRST, PLAY_LAST = 0, 60
PLAY0_DEV = 397
FIXED_DT_MS = 10.0
OPEN_PLAY_START, OPEN_PLAY_END = 5, 35  # inclusive start, exclusive end (plays 5..34)

CLOSED_DEVS = (398, 435, 450)
OPEN_DEVS = (405, 420)
SAMPLED_DEVS = (398, 405, 420, 435, 450)

KEY_FIXTURE = (
    (5, "down", 1, 0, "none", 1, "inventory"),
    (7, "up", 1, 1, "inventory", 1, "inventory"),
    (35, "down", 1, 1, "inventory", 0, "none"),
    (37, "up", 0, 0, "none", 0, "none"),
)

UINT = r"(?:0|[1-9][0-9]*)"
POS_UINT = r"[1-9][0-9]*"
BOOL = r"(?:0|1)"
RECV = r"(?:none|inventory|other)"
HEX16 = r"[0-9a-f]{16}"
INT_RE = re.compile(r"-?(?:0|[1-9][0-9]*)")
UINT_RE = re.compile(UINT)
FLOAT_RE = re.compile(r"-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][-+]?[0-9]+)?")

LOG_PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] (?:\[\d+\] )?")

INVKEY_RE = re.compile(
    rf"LEVELINVKEY ({UINT}) ({UINT}) (down|up) ({POS_UINT}) ({BOOL}) ({BOOL}) ({RECV}) ({BOOL}) ({RECV})"
)
INVKEY_ERR_RE = re.compile(rf"LEVELINVKEY error ({UINT}) ({UINT}) (down|up) (\S+)")
INV_RE = re.compile(rf"LEVELINVENTORY ({UINT}) ({UINT}) ({BOOL}) ({RECV})")
INV_ERR_RE = re.compile(rf"LEVELINVENTORY error ({UINT}) ({UINT}) (\S+)")

CORDONLIVE_RE = re.compile(
    rf"CORDONLIVE play=({UINT}) dev=({UINT}) sector=({UINT}) sectors=({UINT}) traversal=({HEX16}) "
    rf"candidates=({UINT}) visible=({HEX16}) skipped=({UINT}) progressive=({UINT}) empty=({UINT}) "
    rf"lod=({HEX16}) draws=({UINT}) issued=({HEX16}) invalid=0"
)
LEVELUI_RE = re.compile(
    rf"LEVELUI ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ({UINT}) ({HEX16}) ([01])"
)
LEVELUITAP_RE = re.compile(
    rf"LEVELUITAP ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ([01])"
)
LEVELUIREF_RE = re.compile(rf"LEVELUIREF ({UINT}) ({UINT}) ({HEX16})")
LEVELUILOGO_RE = re.compile(rf"LEVELUILOGO choices=({UINT}) index=({UINT})")
DONE_RE = re.compile(rf"immersion_replay: done frames=({UINT}) ")

REQUIRED_ROUTE_COLUMNS = ["play_frame", "flash", "marker", "script_t_ms", "dev_frame", "level"]


def fnv1a64(data: bytes) -> int:
    h = FNV_OFFSET
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


def hex16(value: int) -> str:
    return f"{value & MASK64:016x}"


def receipt_digest(data: bytes) -> str:
    return hex16(fnv1a64(data))


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _detail(problems: list[str], good: str) -> str:
    if not problems:
        return good
    head = "; ".join(problems[:5])
    if len(problems) > 5:
        head += f" (+{len(problems) - 5} more)"
    return head


def _read_bounded(path: Path, cap: int, label: str) -> bytes:
    if not path.is_file():
        raise ValueError(f"{label}: missing file")
    size = path.stat().st_size
    if size > cap:
        raise ValueError(f"{label}: size {size} exceeds cap {cap}")
    return path.read_bytes()


def _sanitize_value(val, forbidden_tokens: tuple[str, ...]):
    if isinstance(val, dict):
        return {k: _sanitize_value(v, forbidden_tokens) for k, v in val.items()}
    if isinstance(val, list):
        return [_sanitize_value(v, forbidden_tokens) for v in val]
    if isinstance(val, str):
        out = val
        for tok in forbidden_tokens:
            if tok:
                out = out.replace(tok, "<redacted>")
        out = re.sub(r"[A-Za-z]:[/\\][^\s\"']+", "<path>", out)
        out = re.sub(r"(?:^|(?<=\s))/(?:[^\s/\"']+/)*[^\s/\"']+", "<path>", out)
        return out
    return val


def parse_receipt(data: bytes):
    """Parse draws.bin (stdlib only). Returns (draws, problems)."""
    problems = []
    if len(data) % 4 != 0:
        return None, [f"receipt size {len(data)} is not a whole number of LE words"]
    words = struct.unpack(f"<{len(data) // 4}I", data)
    draws, pos, total_vertices = [], 0, 0
    ordinal = 0
    while pos < len(words):
        if pos + 14 > len(words):
            problems.append(f"truncated draw header at word {pos}")
            break
        (ord_, role, shadow, cl, ct, cr, cb, nh_lo, nh_hi,
         iw, ih, ih_lo, ih_hi, vcount) = words[pos:pos + 14]
        pos += 14
        if ord_ != ordinal:
            problems.append(f"draw {ordinal}: ordinal field {ord_} != {ordinal}")
        if role not in ROLE_NAMES:
            problems.append(f"draw {ordinal}: unknown role {role}")
            role = 0
        if shadow not in (0, 1):
            problems.append(f"draw {ordinal}: shadow must be 0/1, got {shadow}")
        if shadow and role not in FONT_ROLES:
            problems.append(f"draw {ordinal}: shadow only allowed for font roles, role {role}")
        if not (0 <= cl <= cr <= MAX_DIM and 0 <= ct <= cb <= MAX_DIM):
            problems.append(f"draw {ordinal}: invalid clip [{cl},{ct},{cr},{cb}]")
        if pos + vcount * 5 > len(words):
            problems.append(f"draw {ordinal}: truncated vertex data")
            break
        pos += vcount * 5
        total_vertices += vcount
        if total_vertices > MAX_VERTICES:
            problems.append(f"vertex count exceeds {MAX_VERTICES}")
            break
        draws.append({
            "ordinal": ordinal,
            "role": role,
            "shadow": shadow,
            "clip": (cl, ct, cr, cb),
            "name_hash": (nh_hi << 32) | nh_lo,
            "image": (iw, ih, (ih_hi << 32) | ih_lo),
            "vcount": vcount,
        })
        ordinal += 1
        if len(draws) > MAX_DRAWS:
            problems.append(f"draw count exceeds {MAX_DRAWS}")
            break
    return draws, problems


def _check_run_json(run_dir: Path, side: str) -> tuple[bool, str, str]:
    try:
        raw = _read_bounded(run_dir / "run.json", MAX_RUN_JSON_BYTES, f"{side}.run.json")
        data = json.loads(raw.decode("utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError, ValueError) as exc:
        return False, f"{side} run.json invalid: {type(exc).__name__}", ""

    if not isinstance(data, dict):
        return False, f"{side} run.json is not a JSON object", ""
    if data.get("exit") != 0:
        return False, f"{side} run.json exit != 0", ""
    if data.get("expected", 0) != 0:
        return False, f"{side} run.json expected != 0", ""
    if data.get("restored") is not True:
        return False, f"{side} run.json restored is not true", ""
    if data.get("windowError"):
        return False, f"{side} run.json windowError present", ""

    args_str = data.get("args")
    if not isinstance(args_str, str) or not args_str.strip():
        return False, f"{side} run.json missing args", ""

    tokens = set(args_str.split())
    required = {"-level_hands", "-level_ui", "-level_ui_inventory"}
    missing = sorted(required - tokens)
    if missing:
        return False, f"{side} run.json missing flags: {' '.join(missing)}", ""
    if "-level_ui_exit_menu" in tokens:
        return False, f"{side} run.json has conflicting flag -level_ui_exit_menu", ""

    return True, f"{side} run.json ok", sha256_hex(raw)


def _load_route(run_dir: Path, side: str):
    matches = sorted(run_dir.glob("*.route.csv"))
    if len(matches) != 1:
        raise ValueError(f"{side}: expected exactly 1 *.route.csv, found {len(matches)}")
    raw = _read_bounded(matches[0], MAX_ROUTE_BYTES, f"{side}.route.csv")
    text = raw.decode("utf-8", errors="strict")
    reader = csv.DictReader(text.splitlines())
    fields = reader.fieldnames or []
    missing = [c for c in REQUIRED_ROUTE_COLUMNS if c not in fields]
    if missing:
        raise ValueError(f"{side} route.csv missing columns: {', '.join(missing)}")
    has_dev_time_ms = "dev_time_ms" in fields
    rows = []
    for i, row in enumerate(reader):
        if None in row or any(row.get(c) is None for c in REQUIRED_ROUTE_COLUMNS):
            raise ValueError(f"{side} route.csv row {i + 1}: column count mismatch")
        if row["flash"] not in ("0", "1"):
            raise ValueError(f"{side} route.csv row {i + 1}: invalid flash {row['flash']!r}")
        if not INT_RE.fullmatch(row["play_frame"]):
            raise ValueError(f"{side} route.csv row {i + 1}: invalid play_frame {row['play_frame']!r}")
        if not UINT_RE.fullmatch(row["dev_frame"]):
            raise ValueError(f"{side} route.csv row {i + 1}: invalid dev_frame {row['dev_frame']!r}")
        if not FLOAT_RE.fullmatch(row["script_t_ms"]):
            raise ValueError(f"{side} route.csv row {i + 1}: invalid script_t_ms {row['script_t_ms']!r}")
        dev_time_ms = None
        if has_dev_time_ms:
            if not UINT_RE.fullmatch(row["dev_time_ms"]):
                raise ValueError(f"{side} route.csv row {i + 1}: invalid dev_time_ms {row['dev_time_ms']!r}")
            dev_time_ms = int(row["dev_time_ms"])
        rows.append({
            "i": i,
            "dev": int(row["dev_frame"]),
            "play": int(row["play_frame"]),
            "flash": row["flash"] == "1",
            "t": float(row["script_t_ms"]),
            "dev_time_ms": dev_time_ms,
            "level": row["level"],
            "marker": row["marker"],
        })
    if not rows:
        raise ValueError(f"{side} route.csv has no rows")
    return rows, raw


def _parse_log(text: str, side: str):
    inv_rows = []
    inv_errors = []
    inv_grammar = []
    cordon_rows = []
    cordon_grammar = []
    ui_rows = []
    ui_errors = []
    ui_grammar = []
    logo_rows = []
    ui_linenos = []
    done_frames = []

    for lineno, line in enumerate(text.splitlines(), 1):
        row = LOG_PREFIX_RE.sub("", line)
        head = row.split(" ", 1)[0] if row else ""

        m_done = DONE_RE.match(row)
        if m_done:
            done_frames.append(int(m_done[1]))
            continue

        if head.startswith("LEVELINV"):
            if head == "LEVELINVKEY" and row.startswith("LEVELINVKEY error "):
                m = INVKEY_ERR_RE.fullmatch(row)
                inv_errors.append({"lineno": lineno, "head": head, "row": row})
                if not m:
                    inv_grammar.append(f"line {lineno}: malformed LEVELINVKEY error row")
                continue
            if head == "LEVELINVENTORY" and row.startswith("LEVELINVENTORY error "):
                m = INV_ERR_RE.fullmatch(row)
                inv_errors.append({"lineno": lineno, "head": head, "row": row})
                if not m:
                    inv_grammar.append(f"line {lineno}: malformed LEVELINVENTORY error row")
                continue
            if head == "LEVELINVKEY":
                m = INVKEY_RE.fullmatch(row)
                if not m:
                    inv_grammar.append(f"line {lineno}: malformed LEVELINVKEY row")
                    continue
                inv_rows.append({
                    "kind": "invkey",
                    "dev": int(m[1]),
                    "play": int(m[2]),
                    "dir": m[3],
                    "dik": int(m[4]),
                    "handled": int(m[5]),
                    "vis_before": int(m[6]),
                    "recv_before": m[7],
                    "vis_after": int(m[8]),
                    "recv_after": m[9],
                    "lineno": lineno,
                })
                continue
            if head == "LEVELINVENTORY":
                m = INV_RE.fullmatch(row)
                if not m:
                    inv_grammar.append(f"line {lineno}: malformed LEVELINVENTORY row")
                    continue
                inv_rows.append({
                    "kind": "inv",
                    "dev": int(m[1]),
                    "play": int(m[2]),
                    "visible": int(m[3]),
                    "receiver": m[4],
                    "lineno": lineno,
                })
                continue
            inv_grammar.append(f"line {lineno}: unknown LEVELINV marker {head!r}")
            continue

        if head == "CORDONLIVE":
            m = CORDONLIVE_RE.fullmatch(row)
            if not m:
                cordon_grammar.append(f"line {lineno}: malformed CORDONLIVE row")
                continue
            cordon_rows.append({
                "play": int(m[1]),
                "dev": int(m[2]),
                "draws": int(m[12]),
                "lineno": lineno,
            })
            continue

        if head.startswith("LEVELUI"):
            if head in ("LEVELUI", "LEVELUITAP", "LEVELUIREF", "LEVELUILOGO") and row.startswith(f"{head} error"):
                ui_errors.append({"lineno": lineno, "head": head})
                continue
            if head == "LEVELUI":
                if side != "vk":
                    ui_grammar.append(f"line {lineno}: unexpected LEVELUI in {side} log")
                    continue
                m = LEVELUI_RE.fullmatch(row)
                if not m:
                    ui_grammar.append(f"line {lineno}: malformed LEVELUI row")
                    continue
                ui_linenos.append(lineno)
                ui_rows.append({
                    "kind": "ui",
                    "dev": int(m[1]),
                    "mode": m[2],
                    "width": int(m[3]),
                    "height": int(m[4]),
                    "draws": int(m[5]),
                    "digest": m[6],
                    "issued": int(m[7]),
                    "issued_digest": m[8],
                    "sample": int(m[9]),
                    "lineno": lineno,
                })
            elif head == "LEVELUITAP":
                if side != "r4":
                    ui_grammar.append(f"line {lineno}: unexpected LEVELUITAP in {side} log")
                    continue
                m = LEVELUITAP_RE.fullmatch(row)
                if not m:
                    ui_grammar.append(f"line {lineno}: malformed LEVELUITAP row")
                    continue
                ui_linenos.append(lineno)
                ui_rows.append({
                    "kind": "tap",
                    "dev": int(m[1]),
                    "mode": m[2],
                    "width": int(m[3]),
                    "height": int(m[4]),
                    "draws": int(m[5]),
                    "digest": m[6],
                    "sample": int(m[7]),
                    "lineno": lineno,
                })
            elif head == "LEVELUIREF":
                if side != "r4":
                    ui_grammar.append(f"line {lineno}: unexpected LEVELUIREF in {side} log")
                    continue
                m = LEVELUIREF_RE.fullmatch(row)
                if not m:
                    ui_grammar.append(f"line {lineno}: malformed LEVELUIREF row")
                    continue
                ui_linenos.append(lineno)
            elif head == "LEVELUILOGO":
                m = LEVELUILOGO_RE.fullmatch(row)
                if not m:
                    ui_grammar.append(f"line {lineno}: malformed LEVELUILOGO row")
                    continue
                choices = int(m[1])
                index = int(m[2])
                if choices > MAX_U32 or index > MAX_U32:
                    ui_grammar.append(f"line {lineno}: LEVELUILOGO choices/index exceeds u32")
                    continue
                logo_rows.append({"choices": choices, "index": index, "lineno": lineno})
            else:
                ui_grammar.append(f"line {lineno}: unknown LEVELUI marker {head!r}")

    return {
        "inv_rows": inv_rows,
        "inv_errors": inv_errors,
        "inv_grammar": inv_grammar,
        "cordon_rows": cordon_rows,
        "cordon_grammar": cordon_grammar,
        "ui_rows": ui_rows,
        "ui_errors": ui_errors,
        "ui_grammar": ui_grammar,
        "logo_rows": logo_rows,
        "ui_linenos": ui_linenos,
        "done_frames": done_frames,
    }


def _verify_side(run_dir: Path, side: str, add):
    rj_ok, rj_detail, rj_sha = _check_run_json(run_dir, side)
    add(f"run_json.{side}", rj_ok, rj_detail)

    try:
        log_raw = _read_bounded(run_dir / "game.log", MAX_LOG_BYTES, f"{side}.game.log")
        log_text = log_raw.decode("utf-8", errors="strict")
    except (OSError, UnicodeDecodeError, ValueError) as exc:
        add(f"load.{side}", False, f"{side} game.log unreadable: {type(exc).__name__}")
        return None

    try:
        route_rows, route_raw = _load_route(run_dir, side)
    except (OSError, UnicodeDecodeError, ValueError) as exc:
        add(f"load.{side}", False, str(exc))
        return None

    parsed = _parse_log(log_text, side)

    # Replay done & fatal
    done_probs = []
    if "FATAL ERROR" in log_text:
        done_probs.append("FATAL ERROR present in game.log")
    if parsed["done_frames"] != [len(route_rows)]:
        done_probs.append(f"immersion_replay done frames {parsed['done_frames']} != [{len(route_rows)}]")
    add(f"replay.done.{side}", not done_probs, _detail(done_probs, f"replay finished cleanly ({len(route_rows)} frames)"))

    # Continuous physical/device/play chronology
    chrono_probs = []
    seen_play = False
    for r in route_rows:
        if r["flash"]:
            if seen_play:
                chrono_probs.append(f"row {r['i'] + 1}: flash after playback")
            if r["play"] != -1 or r["t"] != -1.0 or r["marker"] != "flash":
                chrono_probs.append(f"row {r['i'] + 1}: invalid flash fields")
        else:
            seen_play = True
            if r["marker"] == "flash":
                chrono_probs.append(f"row {r['i'] + 1}: non-flash row carries flash marker")
            expected_t = r["play"] * FIXED_DT_MS
            if abs(r["t"] - expected_t) > 1e-6:
                chrono_probs.append(f"row {r['i'] + 1}: script_t_ms {r['t']} != {expected_t}")
        if r["level"] != EXPECTED_LEVEL:
            chrono_probs.append(f"row {r['i'] + 1}: level {r['level']!r} != {EXPECTED_LEVEL!r}")

    for a, b in zip(route_rows, route_rows[1:]):
        if b["dev"] != a["dev"] + 1:
            chrono_probs.append(f"rows {a['i'] + 1}->{b['i'] + 1}: dev {a['dev']}->{b['dev']} not +1")
        if a["dev_time_ms"] is not None and b["dev_time_ms"] is not None:
            if b["dev_time_ms"] != a["dev_time_ms"] + int(FIXED_DT_MS):
                chrono_probs.append(
                    f"rows {a['i'] + 1}->{b['i'] + 1}: dev_time_ms {a['dev_time_ms']}->{b['dev_time_ms']} not +10"
                )

    play_rows = [r for r in route_rows if not r["flash"]]
    plays = [r["play"] for r in play_rows]
    expected_plays = list(range(PLAY_FIRST, PLAY_LAST + 1))
    if plays != expected_plays:
        chrono_probs.append(f"non-flash plays {plays[:3]}..{plays[-3:] if plays else []} != {PLAY_FIRST}..{PLAY_LAST}")
    if play_rows and play_rows[0]["dev"] != PLAY0_DEV:
        chrono_probs.append(f"play0 dev {play_rows[0]['dev']} != {PLAY0_DEV}")
    add(
        f"route.chronology.{side}",
        not chrono_probs,
        _detail(chrono_probs, f"play {PLAY_FIRST}..{PLAY_LAST} at dev {PLAY0_DEV}..{PLAY0_DEV + PLAY_LAST}, +1 dev / +10ms"),
    )

    play_by_dev = {r["dev"]: r for r in play_rows}

    # CORDONLIVE binding
    cordon_probs = list(parsed["cordon_grammar"])
    cordon_rows = parsed["cordon_rows"]
    if len(cordon_rows) != len(expected_plays):
        cordon_probs.append(f"CORDONLIVE count {len(cordon_rows)} != {len(expected_plays)}")
    for idx, cr in enumerate(cordon_rows):
        exp_dev = PLAY0_DEV + idx
        if cr["play"] != idx or cr["dev"] != exp_dev:
            cordon_probs.append(f"CORDONLIVE[{idx}] play={cr['play']} dev={cr['dev']} != ({idx}, {exp_dev})")
    add(f"cordonlive.{side}", not cordon_probs, _detail(cordon_probs, f"{len(cordon_rows)} CORDONLIVE rows bound to play 0..60"))

    # Gameplay LEVELUITAP / LEVELUI binding
    ui_probs = list(parsed["ui_grammar"])
    if parsed["ui_errors"]:
        ui_probs.append(f"{len(parsed['ui_errors'])} LEVELUI error rows")
    ui_rows = parsed["ui_rows"]
    ui_by_dev = {}
    for ur in ui_rows:
        if ur["dev"] in ui_by_dev:
            ui_probs.append(f"duplicate UI marker at dev {ur['dev']}")
        ui_by_dev[ur["dev"]] = ur
        if ur["mode"] != "game":
            ui_probs.append(f"dev {ur['dev']}: UI mode {ur['mode']!r} != 'game'")
        if side == "vk" and (ur["issued"] != ur["draws"] or ur["issued_digest"] != ur["digest"]):
            ui_probs.append(f"vk dev {ur['dev']}: issued {ur['issued']}/{ur['issued_digest']} != source {ur['draws']}/{ur['digest']}")
    ui_devs = [ur["dev"] for ur in ui_rows]
    if ui_devs != sorted(ui_devs):
        ui_probs.append("UI marker devs not monotonic")
    for dev in range(PLAY0_DEV, PLAY0_DEV + PLAY_LAST + 1):
        if dev not in ui_by_dev:
            ui_probs.append(f"missing UI marker at play dev {dev}")
    sampled_actual = [ur["dev"] for ur in ui_rows if ur["sample"] == 1]
    if tuple(sampled_actual) != SAMPLED_DEVS:
        ui_probs.append(f"sampled devs {sampled_actual} != {list(SAMPLED_DEVS)}")
    add(f"ui_markers.{side}", not ui_probs, _detail(ui_probs, f"gameplay UI markers & samples {list(SAMPLED_DEVS)} verified"))

    # LEVELUILOGO marker validation
    logo_probs = []
    logo_rows = parsed["logo_rows"]
    verified_side_logo = None
    if len(logo_rows) == 0:
        logo_probs.append(f"{side}: missing LEVELUILOGO marker")
    elif len(logo_rows) > 1:
        logo_probs.append(f"{side}: expected 1 LEVELUILOGO marker, found {len(logo_rows)}")
    else:
        logo = logo_rows[0]
        if logo["choices"] == 0:
            logo_probs.append(f"{side}: LEVELUILOGO choices must be > 0")
        elif not (0 <= logo["index"] < logo["choices"]):
            logo_probs.append(f"{side}: LEVELUILOGO index {logo['index']} out of bounds for choices={logo['choices']}")
        if parsed["ui_linenos"]:
            first_ui = min(parsed["ui_linenos"])
            if logo["lineno"] >= first_ui:
                logo_probs.append(
                    f"{side}: LEVELUILOGO line {logo['lineno']} did not precede first UI marker (line {first_ui})"
                )
        if not logo_probs:
            verified_side_logo = {"choices": logo["choices"], "index": logo["index"]}
    logo_ok = not logo_probs and not parsed["ui_grammar"] and not parsed["ui_errors"]
    if not logo_ok and not logo_probs:
        logo_probs.append(f"{side}: LEVELUI log grammar or error rows prevent verified LEVELUILOGO")
    add(
        f"logo.{side}",
        not logo_probs,
        _detail(
            logo_probs,
            f"LEVELUILOGO choices={verified_side_logo['choices']} index={verified_side_logo['index']}"
            if verified_side_logo
            else "LEVELUILOGO",
        ),
    )

    # Inventory marker grammar & duplicates
    inv_rows = parsed["inv_rows"]
    gram_probs = list(parsed["inv_grammar"])
    if parsed["inv_errors"]:
        gram_probs.extend(f"line {e['lineno']}: {e['row']}" for e in parsed["inv_errors"])
    seen_inv = {}
    for r in inv_rows:
        key = (r["kind"], r["dev"], r["play"], r.get("dir"))
        if key in seen_inv:
            gram_probs.append(f"line {r['lineno']} duplicates line {seen_inv[key]}")
        else:
            seen_inv[key] = r["lineno"]
    add(f"inv_markers.grammar.{side}", not gram_probs, _detail(gram_probs, f"{len(inv_rows)} inventory marker rows match strict grammar"))

    # Inventory marker chronology & binding to route, CORDONLIVE, and UI markers
    inv_chrono_probs = []
    cordon_by_dev = {cr["dev"]: cr for cr in cordon_rows}
    for r in inv_rows:
        rr = play_by_dev.get(r["dev"])
        if rr is None:
            inv_chrono_probs.append(f"line {r['lineno']}: dev {r['dev']} not in playback route")
        elif rr["play"] != r["play"]:
            inv_chrono_probs.append(f"line {r['lineno']}: play {r['play']} != route play {rr['play']} at dev {r['dev']}")
        if r["dev"] not in cordon_by_dev:
            inv_chrono_probs.append(f"line {r['lineno']}: dev {r['dev']} missing CORDONLIVE")
        ur = ui_by_dev.get(r["dev"])
        if ur is None or ur["mode"] != "game":
            inv_chrono_probs.append(f"line {r['lineno']}: dev {r['dev']} missing gameplay UI marker")

    for a, b in zip(inv_rows, inv_rows[1:]):
        if b["dev"] < a["dev"] or (b["dev"] == a["dev"] and b["play"] < a["play"]):
            inv_chrono_probs.append(f"line {b['lineno']} dev={b['dev']} regresses after line {a['lineno']} dev={a['dev']}")
        if b["dev"] == a["dev"] and a["kind"] == "inv" and b["kind"] == "invkey":
            inv_chrono_probs.append(f"line {b['lineno']}: LEVELINVKEY emitted after LEVELINVENTORY on dev {b['dev']}")
    add(f"inv_markers.chronology.{side}", not inv_chrono_probs, _detail(inv_chrono_probs, "inventory markers ordered & bound to route, CORDONLIVE, and UI"))

    # Key pairs & actual UI shown + receiver proof
    key_rows = [r for r in inv_rows if r["kind"] == "invkey"]
    key_probs = []
    if len(key_rows) != len(KEY_FIXTURE):
        key_probs.append(f"expected {len(KEY_FIXTURE)} LEVELINVKEY rows, got {len(key_rows)}")
    diks = {r["dik"] for r in key_rows}
    if len(key_rows) > 0 and len(diks) != 1:
        key_probs.append(f"inconsistent kINVENTORY DIKs: {sorted(diks)}")
    for idx, (kr, exp) in enumerate(zip(key_rows, KEY_FIXTURE)):
        exp_play, exp_dir, exp_handled, exp_vb, exp_rb, exp_va, exp_ra = exp
        if kr["play"] != exp_play or kr["dir"] != exp_dir:
            key_probs.append(f"key[{idx}] ({kr['play']}, {kr['dir']}) != ({exp_play}, {exp_dir})")
        if kr["handled"] != exp_handled:
            key_probs.append(f"key[{idx}] play {kr['play']} {kr['dir']}: handled={kr['handled']} != {exp_handled}")
        if (kr["vis_before"], kr["recv_before"]) != (exp_vb, exp_rb):
            key_probs.append(
                f"key[{idx}] play {kr['play']} {kr['dir']}: before=({kr['vis_before']}, {kr['recv_before']}) "
                f"!= ({exp_vb}, {exp_rb})"
            )
        if (kr["vis_after"], kr["recv_after"]) != (exp_va, exp_ra):
            key_probs.append(
                f"key[{idx}] play {kr['play']} {kr['dir']}: after=({kr['vis_after']}, {kr['recv_after']}) "
                f"!= ({exp_va}, {exp_ra})"
            )
    add(f"inv_keys.{side}", not key_probs, _detail(key_probs, f"2 key pairs (4 events) DIK={sorted(diks)[0] if len(diks) == 1 else '?'} & receiver transitions verified"))

    # Per-play visible & receiver state
    state_rows = [r for r in inv_rows if r["kind"] == "inv"]
    state_probs = []
    if [r["play"] for r in state_rows] != expected_plays:
        state_probs.append(f"LEVELINVENTORY plays do not cover {PLAY_FIRST}..{PLAY_LAST} once each")
    else:
        for sr in state_rows:
            is_open = OPEN_PLAY_START <= sr["play"] < OPEN_PLAY_END
            exp_vis = 1 if is_open else 0
            exp_recv = "inventory" if is_open else "none"
            if sr["visible"] != exp_vis or sr["receiver"] != exp_recv:
                state_probs.append(
                    f"play {sr['play']} (dev {sr['dev']}): state=({sr['visible']}, {sr['receiver']}) != ({exp_vis}, {exp_recv})"
                )
    add(f"inv_states.{side}", not state_probs, _detail(state_probs, "all 61 play frames match expected inventory visible/receiver state"))

    # Receipt content change for inventory (stdlib draws.bin)
    receipt_probs = []
    receipts = {}
    draw_counts = {}
    draw_digests = {}
    for dev in SAMPLED_DEVS:
        rec_path = run_dir / "world" / "flat" / f"d{dev}" / "draws.bin"
        try:
            rec_bytes = _read_bounded(rec_path, MAX_RECEIPT_BYTES, f"{side}.d{dev}.draws.bin")
        except (OSError, ValueError) as exc:
            receipt_probs.append(str(exc))
            continue
        draws, rprobs = parse_receipt(rec_bytes)
        if rprobs:
            receipt_probs.extend(f"d{dev}: {p}" for p in rprobs)
            continue
        dig = receipt_digest(rec_bytes)
        ur = ui_by_dev.get(dev)
        if ur is not None:
            if ur["draws"] != len(draws):
                receipt_probs.append(f"d{dev}: marker draws {ur['draws']} != receipt {len(draws)}")
            if ur["digest"] != dig:
                receipt_probs.append(f"d{dev}: marker digest {ur['digest']} != receipt {dig}")
        receipts[dev] = rec_bytes
        draw_counts[dev] = len(draws)
        draw_digests[dev] = dig
        if dev in OPEN_DEVS:
            roles = {d["role"] for d in draws}
            if ROLE_ARTWORK not in roles:
                receipt_probs.append(f"d{dev} (open): receipt lacks Artwork draws")
            if not any(r in roles for r in FONT_ROLES):
                receipt_probs.append(f"d{dev} (open): receipt lacks font glyph draws")

    if all(dev in draw_counts for dev in SAMPLED_DEVS):
        for odev in OPEN_DEVS:
            for cdev in CLOSED_DEVS:
                if draw_counts[odev] <= draw_counts[cdev]:
                    receipt_probs.append(
                        f"open d{odev} draws ({draw_counts[odev]}) <= closed d{cdev} draws ({draw_counts[cdev]})"
                    )
                if draw_digests[odev] == draw_digests[cdev] or receipts[odev] == receipts[cdev]:
                    receipt_probs.append(f"open d{odev} receipt identical to closed d{cdev}")

    add(
        f"receipts.content.{side}",
        not receipt_probs,
        _detail(receipt_probs, f"inventory open {list(OPEN_DEVS)} receipts show added UI draws & distinct digests vs closed {list(CLOSED_DEVS)}"),
    )

    return {
        "run_json_sha256": rj_sha,
        "log_sha256": sha256_hex(log_raw),
        "route_sha256": sha256_hex(route_raw),
        "key_rows": key_rows,
        "state_rows": state_rows,
        "ui_by_dev": ui_by_dev,
        "logo": verified_side_logo if logo_ok else None,
        "receipts": receipts,
        "draw_counts": draw_counts,
        "draw_digests": draw_digests,
    }


def verify(r4_dir: Path, vk_dir: Path) -> dict:
    checks = []

    def add(cid: str, ok: bool, detail: str):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    r4 = _verify_side(r4_dir, "r4", add)
    vk = _verify_side(vk_dir, "vk", add)

    verified_logo = None
    if r4 is not None and vk is not None:
        # Paired LEVELUILOGO agreement
        r4_logo = r4["logo"]
        vk_logo = vk["logo"]
        logo_pair_probs = []
        if r4_logo is None or vk_logo is None:
            logo_pair_probs.append("LEVELUILOGO missing or invalid on one or both sides")
        elif r4_logo != vk_logo:
            logo_pair_probs.append(
                f"LEVELUILOGO mismatch r4=({r4_logo['choices']}, {r4_logo['index']}) != "
                f"vk=({vk_logo['choices']}, {vk_logo['index']})"
            )
        else:
            verified_logo = r4_logo
        add(
            "pair.logo",
            not logo_pair_probs,
            _detail(
                logo_pair_probs,
                f"R4 and VK LEVELUILOGO match (choices={verified_logo['choices']}, index={verified_logo['index']})"
                if verified_logo
                else "LEVELUILOGO pair check",
            ),
        )

        # Paired key agreement
        r4_keys = [(r["dev"], r["play"], r["dir"], r["dik"], r["handled"], r["vis_before"], r["recv_before"], r["vis_after"], r["recv_after"]) for r in r4["key_rows"]]
        vk_keys = [(r["dev"], r["play"], r["dir"], r["dik"], r["handled"], r["vis_before"], r["recv_before"], r["vis_after"], r["recv_after"]) for r in vk["key_rows"]]
        add("pair.keys", r4_keys == vk_keys, "R4 and VK LEVELINVKEY sequences match" if r4_keys == vk_keys else "R4 vs VK LEVELINVKEY mismatch")

        # Paired state agreement
        r4_states = [(r["dev"], r["play"], r["visible"], r["receiver"]) for r in r4["state_rows"]]
        vk_states = [(r["dev"], r["play"], r["visible"], r["receiver"]) for r in vk["state_rows"]]
        add("pair.states", r4_states == vk_states, "R4 and VK LEVELINVENTORY states match" if r4_states == vk_states else "R4 vs VK LEVELINVENTORY mismatch")

        # Paired UI marker agreement over play range
        ui_pair_probs = []
        for dev in range(PLAY0_DEV, PLAY0_DEV + PLAY_LAST + 1):
            ru = r4["ui_by_dev"].get(dev)
            vu = vk["ui_by_dev"].get(dev)
            if ru is None or vu is None:
                ui_pair_probs.append(f"dev {dev}: missing UI marker on one side")
                continue
            for field in ("mode", "width", "height", "draws", "digest", "sample"):
                if ru[field] != vu[field]:
                    ui_pair_probs.append(f"dev {dev}: {field} r4={ru[field]} != vk={vu[field]}")
        add("pair.ui_markers", not ui_pair_probs, _detail(ui_pair_probs, "R4 LEVELUITAP and VK LEVELUI match across dev 397..457"))

        # Paired receipt byte equality
        rec_pair_probs = []
        for dev in SAMPLED_DEVS:
            rb = r4["receipts"].get(dev)
            vb = vk["receipts"].get(dev)
            if rb is None or vb is None:
                rec_pair_probs.append(f"d{dev}: missing draws.bin on one side")
            elif rb != vb:
                rec_pair_probs.append(f"d{dev}: draws.bin bytes differ between R4 and VK")
        add("pair.receipts", not rec_pair_probs, _detail(rec_pair_probs, f"R4 and VK draws.bin byte-exact for {list(SAMPLED_DEVS)}"))

    passed = sum(1 for c in checks if c["ok"])
    report = {
        "tool": "check_inventory",
        "ok": passed == len(checks) and len(checks) > 0,
        "expected_plays": [PLAY_FIRST, PLAY_LAST],
        "play0_dev": PLAY0_DEV,
        "open_devs": list(OPEN_DEVS),
        "closed_devs": list(CLOSED_DEVS),
        "logo": verified_logo,
        "checks": checks,
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
        "samples": {
            "r4_draw_counts": r4["draw_counts"] if r4 else {},
            "vk_draw_counts": vk["draw_counts"] if vk else {},
            "r4_digests": r4["draw_digests"] if r4 else {},
            "vk_digests": vk["draw_digests"] if vk else {},
        },
    }
    forbidden = (str(r4_dir), str(vk_dir), r4_dir.as_posix(), vk_dir.as_posix())
    return _sanitize_value(report, forbidden)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Verify paired R4 vs Vulkan N6.3 inventory UI interaction runs.")
    parser.add_argument("r4_run", type=Path, help="R4 run directory")
    parser.add_argument("vk_run", type=Path, help="Vulkan run directory")
    args = parser.parse_args(argv)

    report = verify(args.r4_run, args.vk_run)
    print(json.dumps(report, indent=2, sort_keys=True, allow_nan=False))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Offline N6.3 flat UI Cordon pair verifier (R4 vs Vulkan).

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only.
Updated for N6.3 LEVELUILOGO verification by Gemini 4 Hydrogen (Medium).

Reused/ported credits:
- Stock portable receipt parser, FNV-1a64 helpers, content_problems, and bounded
  read caps ported from tools/renderer_research/level_ui/level_ui.py
  (Author: Mistral Vibe (mistral-large-4-0-1, T3 Code)).
- Vulkan R5VK teardown, serial balance, and Galaxy loader notice checks follow
  tools/vulkan_research/check_world_window.py
  (Author: Gemini 4 Hydrogen Medium).

Usage:
    py -3.11 -B check_flat_cordon.py R4_RUN VK_RUN --size 2560x1440|1280x720 --mode menu|inventory
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

import numpy as np

# ---------------------------------------------------------------- constants & caps (from level_ui.py)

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
MAX_NAME_BYTES = 255
MAX_IMAGE_BYTES = 128 * 1024 * 1024
MAX_LOG_BYTES = 256 * 1024 * 1024
MAX_RUN_JSON_BYTES = 1024 * 1024
MAX_RECEIPT_BYTES = (MAX_DRAWS * 14 + MAX_VERTICES * 5) * 4 + 4096
MAX_IMAGE_FILES = 4096
MAX_DEV = 0xFFFFFFFF
MAX_IMAGE_TOTAL_BYTES = 512 * 1024 * 1024
MAX_PIXEL_TOTAL_BYTES = 2 * 1024 * 1024 * 1024

MENU_SAMPLES = (300, 398, 399, 400, 405)
MENU_SAMPLE_MODES = {300: "game", 398: "game", 399: "game", 400: "menu", 405: "menu"}
MENU_TAIL_DEVS = (400, 401, 402, 403, 404, 405)

INVENTORY_SAMPLES = (398, 405, 420, 435, 450)
INVENTORY_SAMPLE_MODES = {dev: "game" for dev in INVENTORY_SAMPLES}

VALID_SIZES = {"2560x1440": (2560, 1440), "1280x720": (1280, 720)}
VALID_MODES = ("menu", "inventory")

UINT = r"(?:0|[1-9][0-9]*)"
HEX16 = r"[0-9a-f]{16}"

LOG_PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] (?:\[\d+\] )?")
LEVELUI_RE = re.compile(
    rf"LEVELUI ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ({UINT}) ({HEX16}) ([01])"
)
LEVELUITAP_RE = re.compile(
    rf"LEVELUITAP ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ([01])"
)
LEVELUIREF_RE = re.compile(rf"LEVELUIREF ({UINT}) ({UINT}) ({HEX16})")
LEVELUILOGO_RE = re.compile(rf"LEVELUILOGO choices=({UINT}) index=({UINT})")

RE_FLAT_PRESENTED = re.compile(
    rf"R5VK flat presented dev=({UINT}) serial=({UINT}) menu=([01]) count=({UINT})$"
)
RE_WORLD_RECORDED = re.compile(
    rf"R5VK world recorded generation=({UINT}) extent=({UINT}x{UINT}) "
    rf"draws=({UINT}) triangles=({UINT}) slot=({UINT}) serial=({UINT})$"
)
RE_WORLD_PRESENTED = re.compile(
    rf"R5VK world presented generation=({UINT}) serial=({UINT})$"
)
ALLOWED_LOADER_WARNING = re.compile(
    r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? "
    r"does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*"
)
MAX_GALAXY_NOTICES = 3

ASSUMPTIONS = [
    "Menu cursor last is verified as draws[-1].role == Artwork (1) because level_ui::Role has no dedicated Cursor enum.",
    "Menu tail 400..405 is verified as contiguous menu rows at devices 400..405 with all prior UI rows in game mode.",
]


# ---------------------------------------------------------------- ported helpers (from level_ui.py)

def fnv1a64(data: bytes) -> int:
    """FNV-1a 64 over bytes, standard offset basis and prime."""
    h = FNV_OFFSET
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


def hex16(value: int) -> str:
    return f"{value & MASK64:016x}"


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def receipt_digest(data: bytes) -> str:
    return hex16(fnv1a64(data))


def _detail(problems: list[str], good: str) -> str:
    if not problems:
        return good
    head = "; ".join(problems[:5])
    if len(problems) > 5:
        head += f" (+{len(problems) - 5} more)"
    return head


def parse_receipt(data: bytes, width: int, height: int):
    """Parse draws.bin exactly. Returns (draws, problems). Floats are bit-exact."""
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
            problems.append(
                f"draw {ordinal}: shadow only allowed for font roles (Glyph/Inverse/TintedGlyph), role {role}"
            )
        if not (0 <= cl <= cr <= width and 0 <= ct <= cb <= height):
            problems.append(
                f"draw {ordinal}: clip [{cl},{ct},{cr},{cb}] outside [0,0,{width},{height}] half-open"
            )
        name_hash = (nh_hi << 32) | nh_lo
        image_hash = (ih_hi << 32) | ih_lo
        is_reticle = role == ROLE_RETICLE
        if is_reticle:
            if name_hash != 0 or iw != 0 or ih != 0 or image_hash != 0:
                problems.append(f"draw {ordinal}: reticle must carry zero name/image fields")
            if vcount == 0 or vcount % 2 != 0:
                problems.append(
                    f"draw {ordinal}: reticle needs a positive even line vertex count, got {vcount}"
                )
        else:
            if name_hash == 0:
                problems.append(f"draw {ordinal}: non-reticle draw has zero name hash")
            if not (1 <= iw <= MAX_DIM and 1 <= ih <= MAX_DIM):
                problems.append(f"draw {ordinal}: image size {iw}x{ih} outside 1..{MAX_DIM}")
            if iw * ih * 4 > MAX_IMAGE_BYTES:
                problems.append(f"draw {ordinal}: image {iw}x{ih} exceeds 128 MiB")
            if image_hash == 0:
                problems.append(f"draw {ordinal}: non-reticle draw has zero image hash")
            if vcount == 0 or vcount % 3 != 0:
                problems.append(
                    f"draw {ordinal}: triangle list needs positive multiple of 3 vertices, got {vcount}"
                )
            if role in FONT_ROLES and vcount % 6 != 0:
                problems.append(
                    f"draw {ordinal}: font role (Glyph/Inverse/TintedGlyph) needs multiple of 6 vertices, got {vcount}"
                )
        if pos + vcount * 5 > len(words):
            problems.append(f"draw {ordinal}: truncated vertex data")
            break
        verts = []
        for i in range(vcount):
            x, y, color, u, v = words[pos:pos + 5]
            pos += 5
            fx, fy = struct.unpack("<2f", struct.pack("<2I", x, y))
            fu, fv = struct.unpack("<2f", struct.pack("<2I", u, v))
            if not all(f == f and abs(f) != float("inf") for f in (fx, fy, fu, fv)):
                problems.append(f"draw {ordinal} vertex {i}: non-finite xyuv")
            verts.append({
                "x": fx, "y": fy, "color": color, "u": fu, "v": fv,
                "x_bits": x, "y_bits": y, "u_bits": u, "v_bits": v,
            })
        total_vertices += vcount
        if len(draws) >= MAX_DRAWS:
            problems.append(f"more than {MAX_DRAWS} draws")
            break
        draws.append({
            "ordinal": ordinal,
            "role": role,
            "shadow": shadow,
            "clip": (cl, ct, cr, cb),
            "name_hash": name_hash,
            "image": (iw, ih, image_hash),
            "vertices": verts,
        })
        ordinal += 1
    if total_vertices > MAX_VERTICES:
        problems.append(f"total vertices {total_vertices} exceeds {MAX_VERTICES}")
    return draws, problems


def content_problems(draws: list[dict], width: int, height: int, mode: str, require_menu_content: bool) -> list[str]:
    """Structural honesty checks on one frame's parsed draws (from level_ui.py)."""
    problems = []
    roles = [d["role"] for d in draws]
    if mode == "game":
        if ROLE_ARTWORK not in roles:
            problems.append("game frame has no Artwork draw")
    if require_menu_content and mode == "menu":
        if not draws or draws[0]["role"] != ROLE_MOVIE:
            problems.append("menu frame must start with a Movie draw")
        if ROLE_ARTWORK not in roles:
            problems.append("menu frame has no Artwork draw")
    pair_found = False
    for i, d in enumerate(draws):
        if not (d["shadow"] and d["role"] in FONT_ROLES):
            continue
        nxt = draws[i + 1] if i + 1 < len(draws) else None
        if (
            nxt is not None
            and not nxt["shadow"]
            and nxt["role"] == d["role"]
            and nxt["name_hash"] == d["name_hash"]
            and nxt["image"] == d["image"]
            and len(nxt["vertices"]) >= len(d["vertices"])
        ):
            pair_found = True
        else:
            problems.append(
                f"draw {d['ordinal']}: {ROLE_NAMES[d['role']]} shadow is not immediately followed "
                f"by a matching foreground (same role/name/atlas, foreground vertices >= shadow)"
            )
    if draws and not pair_found:
        problems.append("no adjacent shadow-then-foreground font pair in this frame")
    return problems


# ---------------------------------------------------------------- flat cordon content & IO

def flat_content_problems(draws: list[dict], width: int, height: int, frame_mode: str, route_mode: str) -> list[str]:
    """Check stock level_ui content rules plus N6.3 flat cordon content rules."""
    problems = content_problems(draws, width, height, frame_mode, require_menu_content=True)
    roles = [d["role"] for d in draws]

    tinted_pair = False
    for i, d in enumerate(draws):
        if d["shadow"] and d["role"] == ROLE_TINTEDGLYPH:
            nxt = draws[i + 1] if i + 1 < len(draws) else None
            if (
                nxt is not None
                and not nxt["shadow"]
                and nxt["role"] == ROLE_TINTEDGLYPH
                and nxt["name_hash"] == d["name_hash"]
                and nxt["image"] == d["image"]
                and len(nxt["vertices"]) >= len(d["vertices"])
            ):
                tinted_pair = True
                break
    if not tinted_pair:
        problems.append("no adjacent TintedGlyph shadow-then-foreground pair in this frame")

    if frame_mode == "menu":
        if not draws or draws[-1]["role"] != ROLE_ARTWORK:
            problems.append("menu frame must end with an Artwork cursor draw")
    elif route_mode == "menu":
        if ROLE_RETICLE not in roles:
            problems.append("menu-route game sample has no Reticle draw")

    return problems


def _read_bounded(path: Path, cap: int, label: str | None = None) -> bytes:
    name = label or path.name
    if not path.is_file():
        raise ValueError(f"missing {name}")
    size = path.stat().st_size
    if size > cap:
        raise ValueError(f"{name}: size {size} exceeds cap {cap}")
    return path.read_bytes()


def _check_run_json(run_dir: Path, side: str, route_mode: str) -> tuple[bool, str, str]:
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
    mode_flag = "-level_ui_exit_menu" if route_mode == "menu" else "-level_ui_inventory"
    other_flag = "-level_ui_inventory" if route_mode == "menu" else "-level_ui_exit_menu"
    required = {"-level_hands", "-level_ui", mode_flag}
    missing = sorted(required - tokens)
    if missing:
        return False, f"{side} run.json missing flags: {' '.join(missing)}", ""
    if other_flag in tokens:
        return False, f"{side} run.json has conflicting flag {other_flag}", ""

    return True, f"{side} run.json ok (exit=0, restored=true, required flags present)", sha256_hex(raw)


# ---------------------------------------------------------------- log parsing & validation

def parse_run_log(text: str, side: str):
    """Parse LEVELUI / LEVELUITAP / LEVELUIREF / LEVELUILOGO and check side ownership & grammar."""
    rows = []
    problems = []
    error_rows = []
    for lineno, line in enumerate(text.splitlines(), 1):
        row = line
        prefix = LOG_PREFIX_RE.match(row)
        if prefix:
            row = row[prefix.end():]
        head = row.split(" ", 1)[0] if row else ""
        if not head.startswith("LEVELUI"):
            continue

        if head in ("LEVELUI", "LEVELUITAP", "LEVELUIREF", "LEVELUILOGO") and row.startswith(f"{head} error"):
            error_rows.append({"lineno": lineno, "head": head})
            continue

        if head == "LEVELUI":
            if side != "vk":
                problems.append(f"line {lineno}: unexpected LEVELUI marker in {side} log")
                continue
            m = LEVELUI_RE.fullmatch(row)
            if not m:
                problems.append(f"line {lineno}: malformed LEVELUI row")
                continue
            rows.append({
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
                problems.append(f"line {lineno}: unexpected LEVELUITAP marker in {side} log")
                continue
            m = LEVELUITAP_RE.fullmatch(row)
            if not m:
                problems.append(f"line {lineno}: malformed LEVELUITAP row")
                continue
            rows.append({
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
                problems.append(f"line {lineno}: unexpected LEVELUIREF marker in {side} log")
                continue
            m = LEVELUIREF_RE.fullmatch(row)
            if not m:
                problems.append(f"line {lineno}: malformed LEVELUIREF row")
                continue
            rows.append({
                "kind": "uiref",
                "dev": int(m[1]),
                "issued": int(m[2]),
                "issued_digest": m[3],
                "lineno": lineno,
            })
        elif head == "LEVELUILOGO":
            m = LEVELUILOGO_RE.fullmatch(row)
            if not m:
                problems.append(f"line {lineno}: malformed LEVELUILOGO row")
                continue
            choices = int(m[1])
            index = int(m[2])
            if choices > MAX_DEV or index > MAX_DEV:
                problems.append(f"line {lineno}: LEVELUILOGO choices/index exceeds u32")
                continue
            rows.append({
                "kind": "logo",
                "choices": choices,
                "index": index,
                "lineno": lineno,
            })
        else:
            problems.append(f"line {lineno}: unknown LEVELUI marker {head}")
    return rows, problems, error_rows


def _parse_counters(text: str, prefix: str) -> dict[str, int]:
    matches = re.findall(re.escape(prefix) + r"([^\r\n]+)", text)
    if len(matches) != 1:
        raise ValueError(f"expected single {prefix.strip()} line, found {len(matches)}")
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", matches[0])}


def check_vk_runtime(text: str, ui_rows: list[dict], width: int, height: int):
    """Validate Vulkan R5VK flat/world/loading balance and error/notice rules."""
    problems = []

    if re.search(
        r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|"
        r"R5VK game validation error|! R5VK game failed:",
        text,
    ):
        problems.append("fatal error, validation error, or forbidden D3D line in vk game.log")

    if "R5VK game exit=0" not in text:
        problems.append("missing R5VK game exit=0 in vk game.log")

    notices = re.findall(r"R5VK game validation warning: (.*)", text)
    if len(notices) > MAX_GALAXY_NOTICES:
        problems.append(f"too many validation warnings ({len(notices)} > {MAX_GALAXY_NOTICES})")
    for notice in notices:
        if not ALLOWED_LOADER_WARNING.fullmatch(notice):
            problems.append("unexpected validation warning in vk game.log")
            break

    flat_presented = []
    world_recorded = []
    world_presented = []
    for lineno, line in enumerate(text.splitlines(), 1):
        stripped = LOG_PREFIX_RE.sub("", line)
        if stripped.startswith("R5VK flat presented "):
            m = RE_FLAT_PRESENTED.fullmatch(stripped)
            if not m:
                problems.append(f"line {lineno}: malformed R5VK flat presented")
            else:
                flat_presented.append({
                    "lineno": lineno,
                    "dev": int(m[1]),
                    "serial": int(m[2]),
                    "menu": int(m[3]),
                    "count": int(m[4]),
                })
        elif stripped.startswith("R5VK world recorded "):
            m = RE_WORLD_RECORDED.fullmatch(stripped)
            if not m:
                problems.append(f"line {lineno}: malformed R5VK world recorded")
            else:
                world_recorded.append({
                    "lineno": lineno,
                    "generation": int(m[1]),
                    "extent": m[2],
                    "draws": int(m[3]),
                    "triangles": int(m[4]),
                    "slot": int(m[5]),
                    "serial": int(m[6]),
                })
        elif stripped.startswith("R5VK world presented "):
            m = RE_WORLD_PRESENTED.fullmatch(stripped)
            if not m:
                problems.append(f"line {lineno}: malformed R5VK world presented")
            else:
                world_presented.append({
                    "lineno": lineno,
                    "generation": int(m[1]),
                    "serial": int(m[2]),
                })

    stats = {
        "flat_presented_count": len(flat_presented),
        "world_recorded_count": len(world_recorded),
        "world_presented_count": len(world_presented),
        "ui_loading_presented": 0,
        "begun": 0,
        "presented": 0,
        "general_notices": len(notices),
    }

    try:
        vkui_td = _parse_counters(text, "VKUI teardown ")
        ui_td = _parse_counters(text, "R5VK game UI teardown ")
        game_td = _parse_counters(text, "R5VK game teardown ")
    except ValueError as exc:
        problems.append(str(exc))
        return problems, stats

    if vkui_td.get("drawFailures") != 0:
        problems.append("VKUI drawFailures != 0")
    if game_td.get("validationErrors") != 0 or game_td.get("validationWarnings") != 0:
        problems.append("teardown validationErrors or validationWarnings != 0")
    if not (ui_td.get("uiFrames") == ui_td.get("uiPresented") and ui_td.get("uiPresented", 0) > 0):
        problems.append("unbalanced or zero loading UI presents")
    if not (game_td.get("begun") == game_td.get("presented")):
        problems.append("unbalanced game begun/presented counts")
    if not (game_td.get("swapchainsCreated") == game_td.get("swapchainsDestroyed") and game_td.get("swapchainsCreated", 0) > 0):
        problems.append("swapchain create/destroy mismatch or zero")

    ui_loading = ui_td.get("uiPresented", 0)
    begun = game_td.get("begun", 0)
    stats["ui_loading_presented"] = ui_loading
    stats["begun"] = begun
    stats["presented"] = game_td.get("presented", 0)

    if ui_loading + len(flat_presented) != begun:
        problems.append(
            f"loading UI ({ui_loading}) + flat presented ({len(flat_presented)}) != begun ({begun})"
        )

    if len(flat_presented) != len(ui_rows):
        problems.append(
            f"R5VK flat presented count {len(flat_presented)} != LEVELUI count {len(ui_rows)}"
        )
    else:
        expected_serials = list(range(ui_loading, ui_loading + len(flat_presented)))
        for idx, (fp, ui) in enumerate(zip(flat_presented, ui_rows)):
            expected_menu = 1 if ui["mode"] == "menu" else 0
            if fp["dev"] != ui["dev"]:
                problems.append(f"flat presented[{idx}] dev {fp['dev']} != LEVELUI dev {ui['dev']}")
            if fp["menu"] != expected_menu:
                problems.append(f"flat presented dev {fp['dev']} menu={fp['menu']} != {expected_menu}")
            if fp["count"] != ui["issued"]:
                problems.append(f"flat presented dev {fp['dev']} count={fp['count']} != LEVELUI issued {ui['issued']}")
            if fp["serial"] != expected_serials[idx]:
                problems.append(
                    f"flat presented dev {fp['dev']} serial={fp['serial']} != expected {expected_serials[idx]}"
                )
            if fp["lineno"] >= ui["lineno"]:
                problems.append(f"R5VK flat presented dev {fp['dev']} did not precede LEVELUI")

    expected_extent = f"{width}x{height}"
    game_fps = [fp for fp in flat_presented if fp["menu"] == 0]
    menu_fps = [fp for fp in flat_presented if fp["menu"] == 1]

    if len(world_recorded) != len(world_presented) or len(world_recorded) != len(game_fps):
        problems.append(
            f"world recorded ({len(world_recorded)}) / presented ({len(world_presented)}) "
            f"!= gameplay flat frames ({len(game_fps)})"
        )
    else:
        fp_by_serial = {fp["serial"]: fp for fp in game_fps}
        menu_serials = {fp["serial"] for fp in menu_fps}
        for idx, (rec, pres) in enumerate(zip(world_recorded, world_presented)):
            if rec["serial"] in menu_serials or pres["serial"] in menu_serials:
                problems.append(f"world recorded/presented on menu serial {rec['serial']}")
            if rec["serial"] != pres["serial"]:
                problems.append(f"world recorded serial {rec['serial']} != presented serial {pres['serial']}")
            if rec["generation"] != pres["generation"]:
                problems.append(f"world generation mismatch at serial {rec['serial']}")
            if rec["extent"] != expected_extent:
                problems.append(f"world recorded extent {rec['extent']} != {expected_extent}")
            fp = fp_by_serial.get(rec["serial"])
            if fp is None:
                problems.append(f"world serial {rec['serial']} has no matching gameplay flat presented")
            else:
                if not (rec["lineno"] < pres["lineno"] < fp["lineno"]):
                    problems.append(
                        f"world recorded/presented did not precede gameplay flat presented at serial {rec['serial']}"
                    )

    return problems, stats


# ---------------------------------------------------------------- dump loading & pixel comparison

def load_flat_dump(
    run_dir: Path,
    side: str,
    sampled_devs: tuple[int, ...],
    sampled_modes: dict[int, str],
    width: int,
    height: int,
):
    """Load and structurally validate world/flat/ and world/f<dev>/main.color.raw."""
    problems = []
    flat_root = run_dir / "world" / "flat"
    if not flat_root.is_dir():
        raise ValueError(f"{side}: missing world/flat directory")

    expected_dirs = {f"d{dev}" for dev in sampled_devs} | {"images"}
    actual = {p.name for p in flat_root.iterdir()}
    missing = sorted(expected_dirs - actual)
    extra = sorted(actual - expected_dirs)
    if missing:
        problems.append(f"{side} world/flat missing entries: {missing}")
    if extra:
        problems.append(f"{side} world/flat has extraneous entries: {extra}")

    frame_bytes = width * height * 4
    data = {}
    referenced_hashes: dict[str, tuple[int, int, int]] = {}
    pixel_total = 0

    for dev in sampled_devs:
        ddir = flat_root / f"d{dev}"
        if not ddir.is_dir():
            continue
        expected_files = {"draws.bin", "before.raw", "after.raw"}
        actual_files = {p.name for p in ddir.iterdir()}
        if actual_files != expected_files:
            problems.append(f"{side} d{dev}: files {sorted(actual_files)} != {sorted(expected_files)}")
            continue

        draws_bin = _read_bounded(ddir / "draws.bin", MAX_RECEIPT_BYTES, f"{side}.d{dev}.draws.bin")
        before = _read_bounded(ddir / "before.raw", frame_bytes, f"{side}.d{dev}.before.raw")
        after = _read_bounded(ddir / "after.raw", frame_bytes, f"{side}.d{dev}.after.raw")
        pixel_total += len(before) + len(after)

        world_color = None
        if sampled_modes[dev] == "game":
            wc_path = run_dir / "world" / f"f{dev}" / "main.color.raw"
            world_color = _read_bounded(wc_path, frame_bytes, f"{side}.f{dev}.main.color.raw")
            pixel_total += len(world_color)
            if len(world_color) != frame_bytes:
                problems.append(f"{side} f{dev}: main.color.raw is {len(world_color)} bytes, expected {frame_bytes}")

        if pixel_total > MAX_PIXEL_TOTAL_BYTES:
            raise ValueError(f"{side}: pixel reads total {pixel_total} exceeds cap {MAX_PIXEL_TOTAL_BYTES}")

        if len(before) != frame_bytes:
            problems.append(f"{side} d{dev}: before.raw is {len(before)} bytes, expected {frame_bytes}")
        if len(after) != frame_bytes:
            problems.append(f"{side} d{dev}: after.raw is {len(after)} bytes, expected {frame_bytes}")

        draws, rproblems = parse_receipt(draws_bin, width, height)
        for d in draws or []:
            if d["role"] == ROLE_RETICLE:
                continue
            iw, ih, ihash = d["image"]
            key = hex16(ihash)
            prev = referenced_hashes.get(key)
            if prev is not None and prev != (iw, ih, ihash):
                problems.append(
                    f"{side} d{dev} draw {d['ordinal']}: image {key} dimension conflict "
                    f"{iw}x{ih} != {prev[0]}x{prev[1]}"
                )
            else:
                referenced_hashes[key] = (iw, ih, ihash)

        data[dev] = {
            "draws_bin": draws_bin,
            "before": before,
            "after": after,
            "world_color": world_color,
            "draws": draws,
            "receipt_problems": rproblems,
        }

    images = {}
    img_total = 0
    img_dir = flat_root / "images"
    if img_dir.is_dir():
        files = sorted(img_dir.iterdir())
        if len(files) > MAX_IMAGE_FILES:
            raise ValueError(f"{side} images/ holds more than {MAX_IMAGE_FILES} files")
        names = [p.name for p in files]
        for n in names:
            if not re.fullmatch(rf"{HEX16}\.rgba", n):
                problems.append(f"{side} images/: non-rgba or malformed entry {n!r}")
        expected_imgs = {f"{h}.rgba" for h in referenced_hashes}
        if set(names) != expected_imgs:
            problems.append(
                f"{side} images/ differs from receipt hashes: {sorted(set(names) ^ expected_imgs)}"
            )
        for p in files:
            if p.name in expected_imgs:
                blob = _read_bounded(p, MAX_IMAGE_BYTES, f"{side}.images.{p.name}")
                img_total += len(blob)
                if img_total > MAX_IMAGE_TOTAL_BYTES:
                    raise ValueError(f"{side}: images/ total {img_total} exceeds cap {MAX_IMAGE_TOTAL_BYTES}")
                images[p.stem] = blob

    return data, images, referenced_hashes, problems


def _pixel_diff(a_bytes: bytes, b_bytes: bytes, width: int, height: int) -> tuple[int, int]:
    """Return (changed_pixel_count, max_channel_delta) between two RGBA8 buffers."""
    a = np.frombuffer(a_bytes, dtype=np.uint8).reshape(height, width, 4)
    b = np.frombuffer(b_bytes, dtype=np.uint8).reshape(height, width, 4)
    diff_px = int(np.count_nonzero(np.any(a != b, axis=2)))
    if diff_px == 0:
        return 0, 0
    delta = np.abs(a.astype(np.int16) - b.astype(np.int16))
    return diff_px, int(delta.max())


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
        return out
    return val


# ---------------------------------------------------------------- verification

def verify(r4_dir: Path, vk_dir: Path, width: int, height: int, route_mode: str) -> dict:
    checks = []

    def add(cid: str, ok: bool, detail: str):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    sampled_devs = MENU_SAMPLES if route_mode == "menu" else INVENTORY_SAMPLES
    sampled_modes = MENU_SAMPLE_MODES if route_mode == "menu" else INVENTORY_SAMPLE_MODES

    r4_ok, r4_detail, r4_run_sha = _check_run_json(r4_dir, "r4", route_mode)
    vk_ok, vk_detail, vk_run_sha = _check_run_json(vk_dir, "vk", route_mode)
    add("run_json.r4", r4_ok, r4_detail)
    add("run_json.vk", vk_ok, vk_detail)

    try:
        r4_log_raw = _read_bounded(r4_dir / "game.log", MAX_LOG_BYTES, "r4.game.log")
        r4_text = r4_log_raw.decode("utf-8", errors="strict")
    except (OSError, UnicodeDecodeError, ValueError) as exc:
        add("log.load.r4", False, f"r4 game.log unreadable: {exc}")
        return _report(checks, {}, {}, route_mode, width, height, sampled_devs, r4_dir, vk_dir)

    try:
        vk_log_raw = _read_bounded(vk_dir / "game.log", MAX_LOG_BYTES, "vk.game.log")
        vk_text = vk_log_raw.decode("utf-8", errors="strict")
    except (OSError, UnicodeDecodeError, ValueError) as exc:
        add("log.load.vk", False, f"vk game.log unreadable: {exc}")
        return _report(checks, {}, {}, route_mode, width, height, sampled_devs, r4_dir, vk_dir)

    r4_rows, r4_grammar, r4_errors = parse_run_log(r4_text, "r4")
    vk_rows, vk_grammar, vk_errors = parse_run_log(vk_text, "vk")

    r4_fatal = bool(re.search(r"FATAL ERROR", r4_text))
    add(
        "log.r4.grammar_and_errors",
        not r4_grammar and not r4_errors and not r4_fatal,
        _detail(
            r4_grammar
            + [f"line {e['lineno']}: {e['head']} error" for e in r4_errors]
            + (["FATAL ERROR in r4 game.log"] if r4_fatal else []),
            f"r4 log clean: {sum(1 for r in r4_rows if r['kind'] == 'tap')} LEVELUITAP, "
            f"{sum(1 for r in r4_rows if r['kind'] == 'uiref')} LEVELUIREF",
        ),
    )
    add(
        "log.vk.grammar_and_errors",
        not vk_grammar and not vk_errors,
        _detail(
            vk_grammar + [f"line {e['lineno']}: {e['head']} error" for e in vk_errors],
            f"vk log clean: {len(vk_rows)} LEVELUI rows",
        ),
    )

    r4_taps = [r for r in r4_rows if r["kind"] == "tap"]
    r4_refs = [r for r in r4_rows if r["kind"] == "uiref"]
    r4_logos = [r for r in r4_rows if r["kind"] == "logo"]
    vk_uis = [r for r in vk_rows if r["kind"] == "ui"]
    vk_logos = [r for r in vk_rows if r["kind"] == "logo"]

    def _check_side_logo(logos: list[dict], ui_rows_side: list[dict], side: str):
        probs = []
        if len(logos) == 0:
            probs.append(f"{side}: missing LEVELUILOGO marker")
            return probs, None
        if len(logos) > 1:
            probs.append(f"{side}: expected 1 LEVELUILOGO marker, found {len(logos)}")
            return probs, None
        logo = logos[0]
        if logo["choices"] == 0:
            probs.append(f"{side}: LEVELUILOGO choices must be > 0")
        elif not (0 <= logo["index"] < logo["choices"]):
            probs.append(f"{side}: LEVELUILOGO index {logo['index']} out of bounds for choices={logo['choices']}")
        if ui_rows_side:
            first_ui_lineno = min(r["lineno"] for r in ui_rows_side)
            if logo["lineno"] >= first_ui_lineno:
                probs.append(
                    f"{side}: LEVELUILOGO line {logo['lineno']} did not precede first UI marker (line {first_ui_lineno})"
                )
        if probs:
            return probs, None
        return probs, {"choices": logo["choices"], "index": logo["index"]}

    r4_logo_probs, r4_logo = _check_side_logo(r4_logos, [r for r in r4_rows if r["kind"] != "logo"], "r4")
    vk_logo_probs, vk_logo = _check_side_logo(vk_logos, [r for r in vk_rows if r["kind"] != "logo"], "vk")
    if r4_grammar or r4_errors:
        r4_logo_clean = r4_logo if not r4_logo_probs else None
    else:
        r4_logo_clean = r4_logo
    if vk_grammar or vk_errors:
        vk_logo_clean = vk_logo if not vk_logo_probs else None
    else:
        vk_logo_clean = vk_logo

    add(
        "log.r4.logo",
        not r4_logo_probs,
        _detail(
            r4_logo_probs,
            f"r4 LEVELUILOGO choices={r4_logo['choices']} index={r4_logo['index']}" if r4_logo else "r4 LEVELUILOGO",
        ),
    )
    add(
        "log.vk.logo",
        not vk_logo_probs,
        _detail(
            vk_logo_probs,
            f"vk LEVELUILOGO choices={vk_logo['choices']} index={vk_logo['index']}" if vk_logo else "vk LEVELUILOGO",
        ),
    )
    logo_pair_probs = []
    verified_logo = None
    if r4_logo_clean is None or vk_logo_clean is None or r4_grammar or r4_errors or vk_grammar or vk_errors:
        if r4_logo_clean is None or vk_logo_clean is None:
            logo_pair_probs.append("LEVELUILOGO missing or invalid on one or both sides")
        else:
            logo_pair_probs.append("LEVELUI log grammar or error rows prevent verified LEVELUILOGO")
    elif r4_logo_clean != vk_logo_clean:
        logo_pair_probs.append(
            f"LEVELUILOGO mismatch r4=({r4_logo_clean['choices']}, {r4_logo_clean['index']}) != "
            f"vk=({vk_logo_clean['choices']}, {vk_logo_clean['index']})"
        )
    else:
        verified_logo = r4_logo_clean
    add(
        "log.logo_agreement",
        not logo_pair_probs,
        _detail(
            logo_pair_probs,
            f"R4 and VK LEVELUILOGO match (choices={verified_logo['choices']}, index={verified_logo['index']})"
            if verified_logo
            else "LEVELUILOGO pair check",
        ),
    )

    # Device ordering and bounds
    order_problems = []
    r4_devs = [r["dev"] for r in r4_taps]
    vk_devs = [r["dev"] for r in vk_uis]
    if r4_devs != sorted(set(r4_devs)) or any(not (1 <= d <= MAX_DEV) for d in r4_devs):
        order_problems.append("r4 LEVELUITAP device frames not strictly increasing positive u32")
    if vk_devs != sorted(set(vk_devs)) or any(not (1 <= d <= MAX_DEV) for d in vk_devs):
        order_problems.append("vk LEVELUI device frames not strictly increasing positive u32")
    if r4_devs != vk_devs:
        order_problems.append(f"r4 devices ({len(r4_devs)}) != vk devices ({len(vk_devs)})")
    if not r4_devs:
        order_problems.append("no UI marker rows found")
    add("log.device_order", not order_problems, _detail(order_problems, f"{len(vk_devs)} ordered devices match across R4 and VK"))

    # Exact marker source field agreement, dimensions, counts, native actual == source
    marker_problems = []
    for r in r4_taps:
        if (r["width"], r["height"]) != (width, height):
            marker_problems.append(f"r4 line {r['lineno']}: size {r['width']}x{r['height']} != {width}x{height}")
        if r["draws"] > MAX_DRAWS:
            marker_problems.append(f"r4 line {r['lineno']}: draws {r['draws']} > {MAX_DRAWS}")
    for r in vk_uis:
        if (r["width"], r["height"]) != (width, height):
            marker_problems.append(f"vk line {r['lineno']}: size {r['width']}x{r['height']} != {width}x{height}")
        if r["draws"] > MAX_DRAWS or r["issued"] > MAX_DRAWS:
            marker_problems.append(f"vk line {r['lineno']}: draws/issued exceeds {MAX_DRAWS}")
        if r["issued"] != r["draws"] or r["issued_digest"] != r["digest"]:
            marker_problems.append(f"vk dev {r['dev']}: native actual {r['issued']}/{r['issued_digest']} != source {r['draws']}/{r['digest']}")

    if len(r4_taps) == len(vk_uis):
        for r4_r, vk_r in zip(r4_taps, vk_uis):
            for field in ("dev", "mode", "width", "height", "draws", "digest", "sample"):
                if r4_r[field] != vk_r[field]:
                    marker_problems.append(
                        f"dev {vk_r['dev']}: field {field} mismatch r4={r4_r[field]} != vk={vk_r[field]}"
                    )
    add("log.marker_agreement", not marker_problems, _detail(marker_problems, "all source marker fields, dimensions, counts, and native actual==source match"))

    # R4 reference pairing
    ref_problems = []
    consumed_refs = set()
    r4_sampled_devs = [r["dev"] for r in r4_taps if r["sample"] == 1]
    for i, r in enumerate(r4_rows):
        if r["kind"] == "uiref":
            prev = r4_rows[i - 1] if i > 0 else None
            if prev is None or prev["kind"] != "tap" or prev["dev"] != r["dev"]:
                ref_problems.append(f"r4 line {r['lineno']}: LEVELUIREF dev {r['dev']} not immediately after LEVELUITAP")
                continue
            if prev["sample"] != 1:
                ref_problems.append(f"r4 line {r['lineno']}: LEVELUIREF on unsampled dev {r['dev']}")
            if r["dev"] in consumed_refs:
                ref_problems.append(f"r4 line {r['lineno']}: duplicate LEVELUIREF for dev {r['dev']}")
            consumed_refs.add(r["dev"])
            if r["issued"] != prev["draws"] or r["issued_digest"] != prev["digest"]:
                ref_problems.append(
                    f"r4 dev {r['dev']}: LEVELUIREF {r['issued']}/{r['issued_digest']} != source {prev['draws']}/{prev['digest']}"
                )
    missing_refs = sorted(set(r4_sampled_devs) - consumed_refs)
    if missing_refs:
        ref_problems.append(f"r4 sampled devs missing LEVELUIREF: {missing_refs}")
    add("log.r4.ref_pairing", not ref_problems, _detail(ref_problems, f"{len(r4_refs)} LEVELUIREF rows paired immediately to samples and == source"))

    # Sample list & mode-specific tail checks
    sample_problems = []
    vk_sampled_devs = [r["dev"] for r in vk_uis if r["sample"] == 1]
    if tuple(vk_sampled_devs) != sampled_devs:
        sample_problems.append(f"vk sampled devs {vk_sampled_devs} != expected {list(sampled_devs)}")
    if tuple(r4_sampled_devs) != sampled_devs:
        sample_problems.append(f"r4 sampled devs {r4_sampled_devs} != expected {list(sampled_devs)}")

    vk_by_dev = {r["dev"]: r for r in vk_uis}
    r4_by_dev = {r["dev"]: r for r in r4_taps}
    for dev in sampled_devs:
        exp_mode = sampled_modes[dev]
        if dev in vk_by_dev and vk_by_dev[dev]["mode"] != exp_mode:
            sample_problems.append(f"vk dev {dev} mode {vk_by_dev[dev]['mode']} != {exp_mode}")
        if dev in r4_by_dev and r4_by_dev[dev]["mode"] != exp_mode:
            sample_problems.append(f"r4 dev {dev} mode {r4_by_dev[dev]['mode']} != {exp_mode}")

    if route_mode == "menu":
        for side_name, rows_list in (("r4", r4_taps), ("vk", vk_uis)):
            menu_devs = tuple(r["dev"] for r in rows_list if r["mode"] == "menu")
            if menu_devs != MENU_TAIL_DEVS:
                sample_problems.append(f"{side_name} menu devs {list(menu_devs)} != exact tail {list(MENU_TAIL_DEVS)}")
            tail_slice = tuple(r["dev"] for r in rows_list[-len(MENU_TAIL_DEVS):])
            if tail_slice != MENU_TAIL_DEVS or any(r["mode"] != "menu" for r in rows_list[-len(MENU_TAIL_DEVS):]):
                sample_problems.append(f"{side_name} stream tail is not menu 400..405")
    else:
        for side_name, rows_list in (("r4", r4_taps), ("vk", vk_uis)):
            if any(r["mode"] != "game" for r in rows_list):
                sample_problems.append(f"{side_name} inventory route contains unexpected menu rows")

    add("log.samples_and_mode", not sample_problems, _detail(sample_problems, f"mode={route_mode} samples {list(sampled_devs)} verified"))

    # Vulkan R5VK runtime checks
    vk_rt_problems, vk_stats = check_vk_runtime(vk_text, vk_uis, width, height)
    add("log.vk.runtime_balance", not vk_rt_problems, _detail(vk_rt_problems, "R5VK flat/world/loading balance, serials, and validation notices verified"))

    # Dump loading on both sides
    try:
        r4_data, r4_imgs, r4_img_meta, r4_dump_probs = load_flat_dump(
            r4_dir, "r4", sampled_devs, sampled_modes, width, height
        )
        vk_data, vk_imgs, vk_img_meta, vk_dump_probs = load_flat_dump(
            vk_dir, "vk", sampled_devs, sampled_modes, width, height
        )
    except (OSError, ValueError) as exc:
        add("dump.load", False, str(exc))
        runs_info = {
            "r4": {"ui_count": len(r4_taps), "ref_count": len(r4_refs), "logo": r4_logo_clean, "log_sha256": sha256_hex(r4_log_raw), "run_json_sha256": r4_run_sha},
            "vk": {"ui_count": len(vk_uis), "logo": vk_logo_clean, **vk_stats, "log_sha256": sha256_hex(vk_log_raw), "run_json_sha256": vk_run_sha},
        }
        return _report(checks, runs_info, {}, route_mode, width, height, sampled_devs, r4_dir, vk_dir, logo=verified_logo)

    add(
        "dump.inventory",
        not r4_dump_probs and not vk_dump_probs,
        _detail(r4_dump_probs + vk_dump_probs, "both world/flat/ trees contain exact sampled d<dev> and images/ sets"),
    )

    # Image FNV & pairwise image equality
    img_problems = []
    for side_name, data, imgs in (("r4", r4_data, r4_imgs), ("vk", vk_data, vk_imgs)):
        fnv_cache = {}
        for dev in sampled_devs:
            fr = data.get(dev)
            if fr is None or fr["draws"] is None:
                continue
            for d in fr["draws"]:
                if d["role"] == ROLE_RETICLE:
                    continue
                iw, ih, ihash = d["image"]
                key = hex16(ihash)
                blob = imgs.get(key)
                if blob is None:
                    img_problems.append(f"{side_name} d{dev} draw {d['ordinal']}: missing images/{key}.rgba")
                    continue
                if len(blob) != iw * ih * 4:
                    img_problems.append(f"{side_name} images/{key}.rgba len {len(blob)} != {iw * ih * 4}")
                    continue
                if key not in fnv_cache:
                    fnv_cache[key] = fnv1a64(blob)
                if fnv_cache[key] != ihash:
                    img_problems.append(f"{side_name} images/{key}.rgba FNV1a64 mismatch")

    if set(r4_imgs.keys()) != set(vk_imgs.keys()):
        img_problems.append(f"paired image hash sets differ: {sorted(set(r4_imgs.keys()) ^ set(vk_imgs.keys()))}")
    else:
        for k in sorted(r4_imgs.keys()):
            if r4_imgs[k] != vk_imgs[k]:
                img_problems.append(f"paired images/{k}.rgba bytes differ between R4 and VK")

    add("dump.images", not img_problems, _detail(img_problems, f"{len(vk_imgs)} images verified by size, FNV1a64, and R4/VK byte equality"))

    # Per-sample receipt, content, pixel, world-before, and pair checks
    samples_report = {}
    agg_hasher = hashlib.sha256()
    agg_hasher.update(r4_run_sha.encode() + vk_run_sha.encode())
    agg_hasher.update(sha256_hex(r4_log_raw).encode() + sha256_hex(vk_log_raw).encode())

    for dev in sampled_devs:
        r4_fr = r4_data.get(dev)
        vk_fr = vk_data.get(dev)
        if r4_fr is None or vk_fr is None:
            add(f"sample.{dev}.present", False, f"sample d{dev} missing on one or both sides")
            continue

        exp_mode = sampled_modes[dev]
        # Receipts & content
        rec_probs = []
        for side_name, fr, by_dev in (("r4", r4_fr, r4_by_dev), ("vk", vk_fr, vk_by_dev)):
            rec_probs.extend(f"{side_name}: {p}" for p in fr["receipt_problems"])
            marker = by_dev.get(dev)
            if marker is not None and fr["draws"] is not None:
                if marker["draws"] != len(fr["draws"]):
                    rec_probs.append(f"{side_name}: marker draws {marker['draws']} != receipt {len(fr['draws'])}")
                dig = receipt_digest(fr["draws_bin"])
                if marker["digest"] != dig:
                    rec_probs.append(f"{side_name}: marker digest {marker['digest']} != receipt {dig}")
            if fr["draws"] is not None:
                rec_probs.extend(
                    f"{side_name}: {p}"
                    for p in flat_content_problems(fr["draws"], width, height, exp_mode, route_mode)
                )

        if r4_fr["draws_bin"] != vk_fr["draws_bin"]:
            rec_probs.append("paired draws.bin bytes differ between R4 and VK")

        add(
            f"sample.{dev}.receipt_and_content",
            not rec_probs,
            _detail(rec_probs, f"d{dev} ({exp_mode}) receipt, digest, content, and R4/VK draws.bin byte equality verified"),
        )

        # Pixels & world before
        pix_probs = []
        frame_bytes = width * height * 4
        changed_r4 = 0
        changed_vk = 0
        pair_before_diff, pair_before_max = 0, 0
        pair_after_diff, pair_after_max = 0, 0

        if (
            len(r4_fr["before"]) == frame_bytes
            and len(r4_fr["after"]) == frame_bytes
            and len(vk_fr["before"]) == frame_bytes
            and len(vk_fr["after"]) == frame_bytes
        ):
            for side_name, fr in (("r4", r4_fr), ("vk", vk_fr)):
                bef = np.frombuffer(fr["before"], dtype=np.uint8).reshape(height, width, 4)
                aft = np.frombuffer(fr["after"], dtype=np.uint8).reshape(height, width, 4)
                if not np.all(bef[:, :, 3] == 255):
                    pix_probs.append(f"{side_name}: before.raw alpha != 255")
                if not np.all(aft[:, :, 3] == 255):
                    pix_probs.append(f"{side_name}: after.raw alpha != 255")
                if exp_mode == "menu":
                    if not np.all(bef == np.array([0, 0, 0, 255], dtype=np.uint8)):
                        pix_probs.append(f"{side_name}: menu before.raw not opaque black")
                else:
                    if fr["world_color"] is not None and fr["before"] != fr["world_color"]:
                        wd, wmax = _pixel_diff(fr["before"], fr["world_color"], width, height)
                        pix_probs.append(
                            f"{side_name}: before.raw != world/f{dev}/main.color.raw "
                            f"(diff_pixels={wd}, max_delta={wmax})"
                        )
                chg = int(np.count_nonzero(np.any(bef != aft, axis=2)))
                if chg == 0:
                    pix_probs.append(f"{side_name}: before.raw == after.raw (no UI change)")
                if side_name == "r4":
                    changed_r4 = chg
                else:
                    changed_vk = chg

            pair_before_diff, pair_before_max = _pixel_diff(r4_fr["before"], vk_fr["before"], width, height)
            if pair_before_diff > 0:
                pix_probs.append(
                    f"paired before.raw drift (changed_pixels={pair_before_diff}, max_delta={pair_before_max})"
                )
            pair_after_diff, pair_after_max = _pixel_diff(r4_fr["after"], vk_fr["after"], width, height)
            if pair_after_diff > 0:
                pix_probs.append(
                    f"paired after.raw drift (changed_pixels={pair_after_diff}, max_delta={pair_after_max})"
                )

        add(
            f"sample.{dev}.pixels",
            not pix_probs,
            _detail(
                pix_probs,
                f"d{dev} ({exp_mode}) changed_pixels={changed_vk}, alpha=255, R4==VK before/after byte-exact",
            ),
        )

        # Role counts / order, reticle data, SHA256
        draws_list = vk_fr["draws"] or []
        role_counts = {name: 0 for name in ROLE_NAMES.values()}
        role_order = []
        reticle_ordinals = []
        reticle_verts = 0
        sample_img_shas = {}
        for d in draws_list:
            rname = ROLE_NAMES.get(d["role"], f"Unknown({d['role']})")
            role_counts[rname] = role_counts.get(rname, 0) + 1
            role_order.append(rname)
            if d["role"] == ROLE_RETICLE:
                reticle_ordinals.append(d["ordinal"])
                reticle_verts += len(d["vertices"])
            else:
                k = hex16(d["image"][2])
                if k in vk_imgs and k not in sample_img_shas:
                    sample_img_shas[k] = sha256_hex(vk_imgs[k])

        sha_dict = {
            "r4_draws": sha256_hex(r4_fr["draws_bin"]),
            "vk_draws": sha256_hex(vk_fr["draws_bin"]),
            "r4_before": sha256_hex(r4_fr["before"]),
            "vk_before": sha256_hex(vk_fr["before"]),
            "r4_after": sha256_hex(r4_fr["after"]),
            "vk_after": sha256_hex(vk_fr["after"]),
            "r4_world_color": sha256_hex(r4_fr["world_color"]) if r4_fr["world_color"] is not None else None,
            "vk_world_color": sha256_hex(vk_fr["world_color"]) if vk_fr["world_color"] is not None else None,
            "images": sample_img_shas,
        }
        sample_agg = sha256_hex(json.dumps(sha_dict, sort_keys=True, separators=(",", ":")).encode("utf-8"))
        sha_dict["sample_aggregate"] = sample_agg
        agg_hasher.update(sample_agg.encode("utf-8"))

        samples_report[str(dev)] = {
            "mode": exp_mode,
            "draws": len(draws_list),
            "role_counts": role_counts,
            "role_order": role_order,
            "changed_pixels_r4": changed_r4,
            "changed_pixels_vk": changed_vk,
            "pair_before_diff_pixels": pair_before_diff,
            "pair_before_max_delta": pair_before_max,
            "pair_after_diff_pixels": pair_after_diff,
            "pair_after_max_delta": pair_after_max,
            "reticle": {
                "draw_count": len(reticle_ordinals),
                "vertex_count": reticle_verts,
                "ordinals": reticle_ordinals,
            },
            "sha256": sha_dict,
        }

    runs_info = {
        "r4": {
            "ui_count": len(r4_taps),
            "ref_count": len(r4_refs),
            "logo": r4_logo_clean,
            "log_sha256": sha256_hex(r4_log_raw),
            "run_json_sha256": r4_run_sha,
        },
        "vk": {
            "ui_count": len(vk_uis),
            "logo": vk_logo_clean,
            **vk_stats,
            "log_sha256": sha256_hex(vk_log_raw),
            "run_json_sha256": vk_run_sha,
        },
    }
    return _report(
        checks,
        runs_info,
        samples_report,
        route_mode,
        width,
        height,
        sampled_devs,
        r4_dir,
        vk_dir,
        aggregate_sha256=agg_hasher.hexdigest(),
        logo=verified_logo,
    )


def _report(
    checks: list[dict],
    runs_info: dict,
    samples_report: dict,
    route_mode: str,
    width: int,
    height: int,
    sampled_devs: tuple[int, ...],
    r4_dir: Path,
    vk_dir: Path,
    aggregate_sha256: str = "",
    logo: dict | None = None,
) -> dict:
    passed = sum(1 for c in checks if c["ok"])
    raw = {
        "tool": "check_flat_cordon",
        "ok": passed == len(checks) and len(checks) > 0,
        "mode": route_mode,
        "size": [width, height],
        "expected_samples": list(sampled_devs),
        "logo": logo,
        "assumptions": ASSUMPTIONS,
        "checks": checks,
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
        "runs": runs_info,
        "samples": samples_report,
        "aggregate_sha256": aggregate_sha256,
    }
    forbidden = (str(r4_dir), str(vk_dir), r4_dir.as_posix(), vk_dir.as_posix())
    return _sanitize_value(raw, forbidden)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Verify paired R4 vs Vulkan N6.3 flat UI Cordon runs.")
    parser.add_argument("r4_run", type=Path, help="R4 run directory")
    parser.add_argument("vk_run", type=Path, help="Vulkan run directory")
    parser.add_argument("--size", required=True, choices=sorted(VALID_SIZES.keys()), help="Display size WxH")
    parser.add_argument("--mode", required=True, choices=VALID_MODES, help="Cordon flat mode")
    args = parser.parse_args(argv)

    width, height = VALID_SIZES[args.size]
    report = verify(args.r4_run, args.vk_run, width, height, args.mode)
    print(json.dumps(report, indent=2, sort_keys=True, allow_nan=False))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

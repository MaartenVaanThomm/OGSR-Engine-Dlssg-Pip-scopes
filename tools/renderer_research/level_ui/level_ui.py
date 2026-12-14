#!/usr/bin/env python3
"""Offline -level_ui capture verifier (N6 M4 worker E).

Author: Mistral Vibe (mistral-large-4-0-1, T3 Code).

API-independent: Python 3.11 standard library plus numpy only. No graphics API, no vendor
SDK, no engine code, no game, GPU or device. Reads one engine log and one -level_ui dump
root produced by the opt-in -level_ui diagnostic mode and verifies them strictly offline.

Log rows (single spaces, canonical unsigned decimals, lowercase 16 hex digests, bools
0/1), bare or behind the engine log decoration ([dd.mm.yy hh:mm:ss.mmm] [tid] ):

    LEVELUI <dev> <game|menu> <width> <height> <draws> <digest16> <issued> <issuedDigest16> <sample>
    LEVELUIREF <dev> <issued> <issuedDigest16>
    LEVELUI error <token> ...                       (always fails the run)

A LEVELUIREF row must immediately follow its sampled LEVELUI row within the filtered marker
rows. LEVELIVE present <dev> rows are world evidence: every game row needs a LEVELIVE
present for the same device frame (either order within the frame; a previous frame is not
accepted), and a LEVELIVE present must not coexist with a menu row for that dev; menu rows
carry no world. --frames is the sampled list only: the log may hold many other non-sampled
LEVELUI rows, and all rows are validated. The requested sample list (--frames) must be
exactly the rows with sample=1.

Dump root layout: one directory d<dev> per selected frame holding draws.bin (the B
receipt, LE words), before.raw, after.raw and, for samples only, reference.raw; plus a
common images/ subdirectory with one <hash16>.rgba per distinct image hash used in
samples. draws.bin is a sequence of draw records, each a 14-word header
(ordinal, role, shadow, clip l t r b, name FNV64 lo hi, image width height, image hash
lo hi, vertex count) followed by 5 words per vertex (x, y, color, u, v, bit exact).

Exit codes: 0 = all checks pass, 1 = at least one check failed, 2 = usage error or an
input that cannot be loaded.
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

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

ROLE_ARTWORK, ROLE_GLYPH, ROLE_INVERSE, ROLE_RETICLE, ROLE_MOVIE, ROLE_TINTEDGLYPH = 1, 2, 3, 4, 5, 6
ROLE_NAMES = {1: "Artwork", 2: "Glyph", 3: "Inverse", 4: "Reticle", 5: "Movie", 6: "TintedGlyph"}
FONT_ROLES = (ROLE_GLYPH, ROLE_INVERSE, ROLE_TINTEDGLYPH)

MAX_DIM = 16384
MAX_DRAWS = 4096
MAX_VERTICES = 262144
MAX_NAME_BYTES = 255
MAX_IMAGE_BYTES = 128 * 1024 * 1024
# Robust read caps, checked before any file is read into memory.
MAX_LOG_BYTES = 256 * 1024 * 1024
MAX_RECEIPT_BYTES = (MAX_DRAWS * 14 + MAX_VERTICES * 5) * 4 + 4096
MAX_IMAGE_FILES = 4096
MAX_DEV = 0xFFFFFFFF
# Cumulative read caps per invocation, enforced before/while reading.
MAX_IMAGE_TOTAL_BYTES = 512 * 1024 * 1024
MAX_PIXEL_TOTAL_BYTES = 2 * 1024 * 1024 * 1024

UINT = r"(?:0|[1-9][0-9]*)"
HEX16 = r"[0-9a-f]{16}"
LEVELUI_RE = re.compile(
    rf"LEVELUI ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ({UINT}) ({HEX16}) ([01])")
LEVELUIREF_RE = re.compile(rf"LEVELUIREF ({UINT}) ({UINT}) ({HEX16})")
LEVELIVE_PRESENT_RE = re.compile(rf"LEVELIVE present ({UINT})(?: |$)")
LOG_PREFIX_RE = re.compile(r"\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[\d+\] ")
UINT_RE = re.compile(UINT)
SIZE_RE = re.compile(rf"({UINT})x({UINT})")


def fnv1a64(data):
    """FNV-1a 64 over bytes, standard offset basis and prime (pure Python, chunked loop)."""
    h = FNV_OFFSET
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


def hex16(value):
    return f"{value & MASK64:016x}"


def sha256_hex(data):
    return hashlib.sha256(data).hexdigest()


def _detail(problems, good):
    if not problems:
        return good
    head = "; ".join(problems[:5])
    if len(problems) > 5:
        head += f" (+{len(problems) - 5} more)"
    return head


# ---------------------------------------------------------------- log parsing

def parse_log(text):
    """Split a log into filtered marker rows, grammar problems and error rows.

    Returns (rows, problems, error_rows). `rows` keeps LEVELUI, LEVELUIREF and
    LEVELIVE present rows in log order; every other line is noise.
    """
    rows, problems, error_rows = [], [], []
    for lineno, line in enumerate(text.splitlines(), 1):
        row = line
        prefix = LOG_PREFIX_RE.match(row)
        if prefix:
            row = row[prefix.end():]
        head = row.split(" ", 1)[0]
        if head.startswith("LEVELUI"):
            if row.startswith("LEVELUI error"):
                error_rows.append({"lineno": lineno, "line": row})
                continue
            if head not in ("LEVELUI", "LEVELUIREF"):
                problems.append(f"line {lineno}: unknown LEVELUI marker: {row!r}")
                continue
            if head == "LEVELUI":
                m = LEVELUI_RE.fullmatch(row)
                if m:
                    rows.append({"kind": "ui", "dev": int(m[1]), "mode": m[2],
                                 "width": int(m[3]), "height": int(m[4]), "draws": int(m[5]),
                                 "digest": m[6], "issued": int(m[7]), "issued_digest": m[8],
                                 "sample": int(m[9]), "lineno": lineno, "line": row})
                else:
                    problems.append(f"line {lineno}: malformed LEVELUI row: {row!r}")
            else:
                m = LEVELUIREF_RE.fullmatch(row)
                if m:
                    rows.append({"kind": "uiref", "dev": int(m[1]), "issued": int(m[2]),
                                 "issued_digest": m[3], "lineno": lineno, "line": row})
                else:
                    problems.append(f"line {lineno}: malformed LEVELUIREF row: {row!r}")
            continue
        if head == "LEVELIVE":
            m = LEVELIVE_PRESENT_RE.match(row)
            if m:
                rows.append({"kind": "ive", "dev": int(m[1]), "lineno": lineno, "line": row})
            continue
    return rows, problems, error_rows


# ---------------------------------------------------------------- receipt

def parse_receipt(data, width, height):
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
            problems.append(f"draw {ordinal}: shadow only allowed for font roles (Glyph/Inverse/TintedGlyph), role {role}")
        if not (0 <= cl <= cr <= width and 0 <= ct <= cb <= height):
            problems.append(f"draw {ordinal}: clip [{cl},{ct},{cr},{cb}] outside [0,0,{width},{height}] half-open")
        name_hash = (nh_hi << 32) | nh_lo
        image_hash = (ih_hi << 32) | ih_lo
        is_reticle = role == ROLE_RETICLE
        if is_reticle:
            if name_hash != 0 or iw != 0 or ih != 0 or image_hash != 0:
                problems.append(f"draw {ordinal}: reticle must carry zero name/image fields")
            if vcount == 0 or vcount % 2 != 0:
                problems.append(f"draw {ordinal}: reticle needs a positive even line vertex count, got {vcount}")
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
                problems.append(f"draw {ordinal}: triangle list needs positive multiple of 3 vertices, got {vcount}")
            if role in FONT_ROLES and vcount % 6 != 0:
                problems.append(f"draw {ordinal}: font role (Glyph/Inverse/TintedGlyph) needs multiple of 6 vertices, got {vcount}")
        if pos + vcount * 5 > len(words):
            problems.append(f"draw {ordinal}: truncated vertex data")
            break
        verts = []
        for i in range(vcount):
            x, y, color, u, v = words[pos:pos + 5]
            pos += 5
            fx, fy = struct.unpack("<2f", struct.pack("<2I", x, y))
            fu, fv = struct.unpack("<2f", struct.pack("<2I", u, v))
            if not all(map(lambda f: f == f and abs(f) != float("inf"), (fx, fy, fu, fv))):
                problems.append(f"draw {ordinal} vertex {i}: non-finite xyuv")
            verts.append({"x": fx, "y": fy, "color": color, "u": fu, "v": fv,
                          "x_bits": x, "y_bits": y, "u_bits": u, "v_bits": v})
        total_vertices += vcount
        if len(draws) >= MAX_DRAWS:
            problems.append(f"more than {MAX_DRAWS} draws")
            break
        draws.append({"ordinal": ordinal, "role": role, "shadow": shadow,
                      "clip": (cl, ct, cr, cb), "name_hash": name_hash,
                      "image": (iw, ih, image_hash), "vertices": verts})
        ordinal += 1
    if total_vertices > MAX_VERTICES:
        problems.append(f"total vertices {total_vertices} exceeds {MAX_VERTICES}")
    return draws, problems


def receipt_digest(data):
    return hex16(fnv1a64(data))


# ---------------------------------------------------------------- content checks

def content_problems(draws, width, height, mode, require_menu_content):
    """Structural honesty checks on one frame's parsed draws."""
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
    # Adjacent shadow-then-foreground pairs: every font shadow must be immediately
    # followed by a matching foreground (same role, logical name hash, image hash,
    # foreground vertex count >= shadow vertex count), and at least one such pair
    # must exist in the frame. Standalone foregrounds are allowed; swapped or
    # displaced pairs are rejected even when another valid pair exists.
    pair_found = False
    for i, d in enumerate(draws):
        if not (d["shadow"] and d["role"] in FONT_ROLES):
            continue
        nxt = draws[i + 1] if i + 1 < len(draws) else None
        if (nxt is not None and not nxt["shadow"] and nxt["role"] == d["role"]
                and nxt["name_hash"] == d["name_hash"] and nxt["image"] == d["image"]
                and len(nxt["vertices"]) >= len(d["vertices"])):
            pair_found = True
        else:
            problems.append(
                f"draw {d['ordinal']}: {ROLE_NAMES[d['role']]} shadow is not immediately followed "
                f"by a matching foreground (same role/name/atlas, foreground vertices >= shadow)")
    if draws and not pair_found:
        problems.append("no adjacent shadow-then-foreground font pair in this frame")
    return problems


# ---------------------------------------------------------------- dump loading

def _read_bounded(path, cap):
    size = path.stat().st_size
    if size > cap:
        raise ValueError(f"{path.name}: size {size} exceeds cap {cap}")
    return path.read_bytes()


def load_dump(dump_root, frames, width, height, sampled):
    """Load and structurally validate the dump tree. Returns (data, problems).

    data: {dev: {"draws_bin", "before", "after", "reference", "draws", "receipt_problems"}}
    plus "images": {hash16: bytes}.
    """
    problems = []
    root = Path(dump_root)
    if not root.is_dir():
        raise ValueError(f"dump root {root} is not a directory")
    expected_dirs = {f"d{dev}" for dev in frames} | {"images"}
    actual = {p.name for p in root.iterdir()}
    missing = sorted(expected_dirs - actual)
    extra = sorted(actual - expected_dirs)
    if missing:
        problems.append(f"dump root missing entries: {missing}")
    if extra:
        problems.append(f"dump root has extra entries: {extra}")

    data = {}
    referenced_hashes = set()
    pixel_total = 0
    for dev in frames:
        ddir = root / f"d{dev}"
        if not ddir.is_dir():
            continue
        is_sample = dev in sampled
        expected_files = {"draws.bin", "before.raw", "after.raw"} | ({"reference.raw"} if is_sample else set())
        actual_files = {p.name for p in ddir.iterdir()}
        if actual_files != expected_files:
            problems.append(f"d{dev}: files {sorted(actual_files)} != expected {sorted(expected_files)}")
            continue
        frame_bytes = width * height * 4
        draws_bin = _read_bounded(ddir / "draws.bin", MAX_RECEIPT_BYTES)
        before = _read_bounded(ddir / "before.raw", frame_bytes)
        after = _read_bounded(ddir / "after.raw", frame_bytes)
        reference = _read_bounded(ddir / "reference.raw", frame_bytes) if is_sample else None
        pixel_total += len(before) + len(after) + (len(reference) if reference else 0)
        if pixel_total > MAX_PIXEL_TOTAL_BYTES:
            raise ValueError(f"before+after+reference reads total {pixel_total} bytes, "
                             f"cap {MAX_PIXEL_TOTAL_BYTES}")
        if len(before) != frame_bytes:
            problems.append(f"d{dev}: before.raw is {len(before)} bytes, expected {frame_bytes}")
        if len(after) != frame_bytes:
            problems.append(f"d{dev}: after.raw is {len(after)} bytes, expected {frame_bytes}")
        if reference is not None and len(reference) != frame_bytes:
            problems.append(f"d{dev}: reference.raw is {len(reference)} bytes, expected {frame_bytes}")
        draws, rproblems = parse_receipt(draws_bin, width, height)
        for h in (d["image"][2] for d in (draws or []) if d["role"] != ROLE_RETICLE):
            if dev in sampled:
                referenced_hashes.add(hex16(h))
        data[dev] = {"draws_bin": draws_bin, "before": before, "after": after,
                     "reference": reference, "draws": draws, "receipt_problems": rproblems}

    images = {}
    img_total = 0
    img_dir = root / "images"
    if img_dir.is_dir():
        files = sorted(p for p in img_dir.iterdir())
        if len(files) > MAX_IMAGE_FILES:
            raise ValueError(f"images/ holds more than {MAX_IMAGE_FILES} files")
        names = [p.name for p in files]
        for n in names:
            if not re.fullmatch(rf"{HEX16}\.rgba", n):
                problems.append(f"images/: malformed image file name {n!r}")
        expected_imgs = {f"{h}.rgba" for h in referenced_hashes}
        if set(names) != expected_imgs:
            problems.append(f"images/ holds {sorted(set(names) ^ expected_imgs)} differing from the "
                            f"hashes used in samples ({len(expected_imgs)} expected)")
        for p in files:
            if p.name in expected_imgs:
                blob = _read_bounded(p, MAX_IMAGE_BYTES)
                img_total += len(blob)
                if img_total > MAX_IMAGE_TOTAL_BYTES:
                    raise ValueError(f"images/ reads total {img_total} bytes, "
                                     f"cap {MAX_IMAGE_TOTAL_BYTES}")
                images[p.stem] = blob
    return data, images, problems


# ---------------------------------------------------------------- verification

def verify(log_text, dump_root, frames, width, height, require_menu):
    """Run all checks; return a deterministic report dict."""
    checks = []

    def add(cid, ok, detail):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    rows, grammar_problems, error_rows = parse_log(log_text)
    add("log.marker_grammar", not grammar_problems,
        _detail(grammar_problems, f"{sum(1 for r in rows if r['kind'] == 'ui')} LEVELUI and "
                f"{sum(1 for r in rows if r['kind'] == 'uiref')} LEVELUIREF rows match the strict grammar"))
    add("log.no_error_rows", not error_rows,
        "no LEVELUI error rows" if not error_rows
        else f"{len(error_rows)} LEVELUI error rows: " + "; ".join(f"line {e['lineno']}" for e in error_rows[:5]))

    ui_rows = [r for r in rows if r["kind"] == "ui"]
    ref_rows = [r for r in rows if r["kind"] == "uiref"]

    # One row per collected frame, strictly increasing unique positive u32 device
    # frames. --frames is the sampled list only: the log may hold many other
    # non-sampled LEVELUI rows, and all of them are validated here.
    devs = [r["dev"] for r in ui_rows]
    order_problems = []
    if devs != sorted(set(devs)):
        order_problems.append(f"LEVELUI device frames are not strictly increasing and unique: {devs[:10]}")
    add("log.frame_order", not order_problems,
        _detail(order_problems, f"one LEVELUI row per collected frame, devs strictly increasing: {devs}"))

    # Row field bounds and draw count == issued <= max draws, on every row.
    bound_problems = []
    for r in ui_rows:
        if not (1 <= r["dev"] <= MAX_DEV):
            bound_problems.append(f"line {r['lineno']}: dev {r['dev']} is not a positive u32")
        if not (1 <= r["width"] <= MAX_DIM and 1 <= r["height"] <= MAX_DIM):
            bound_problems.append(f"line {r['lineno']}: size {r['width']}x{r['height']} outside 1..{MAX_DIM}")
        if r["issued"] > MAX_DRAWS:
            bound_problems.append(f"line {r['lineno']}: issued {r['issued']} exceeds {MAX_DRAWS}")
        if r["draws"] != r["issued"]:
            bound_problems.append(f"line {r['lineno']}: draws {r['draws']} != issued {r['issued']}")
    add("log.row_bounds", not bound_problems,
        _detail(bound_problems, f"all {len(ui_rows)} LEVELUI rows within bounds, draws == issued <= {MAX_DRAWS}"))

    # Exactly the requested frames are samples; refs only on samples, paired consecutively.
    sampled = sorted(r["dev"] for r in ui_rows if r["sample"] == 1)
    sample_problems = [] if sampled == sorted(frames) else [
        f"sampled devs {sampled} != requested --frames {sorted(frames)}"]
    add("log.sample_list", not sample_problems,
        _detail(sample_problems, f"sample=1 devs are exactly the requested list {sorted(frames)}"))

    pair_problems, orphan = [], []
    ui_by_dev = {r["dev"]: r for r in ui_rows}
    consumed = set()
    for i, r in enumerate(rows):
        if r["kind"] == "uiref":
            prev = rows[i - 1] if i > 0 else None
            if prev is None or prev["kind"] != "ui" or prev["dev"] != r["dev"]:
                orphan.append(f"line {r['lineno']}: LEVELUIREF dev {r['dev']} is not consecutive after its LEVELUI row")
                continue
            consumed.add(r["dev"])
            if prev["sample"] != 1:
                pair_problems.append(f"line {r['lineno']}: LEVELUIREF on unsampled dev {r['dev']}")
            if r["issued"] != prev["issued"] or r["issued_digest"] != prev["issued_digest"]:
                pair_problems.append(f"line {r['lineno']}: LEVELUIREF issued {r['issued']}/{r['issued_digest']} "
                                     f"!= LEVELUI {prev['issued']}/{prev['issued_digest']}")
    missing_ref = sorted(set(sampled) - consumed)
    if missing_ref:
        pair_problems.append(f"sampled devs without LEVELUIREF: {missing_ref}")
    ref_devs = [r["dev"] for r in ref_rows]
    if len(ref_devs) != len(set(ref_devs)):
        pair_problems.append("duplicate LEVELUIREF rows")
    add("log.ref_pairing", not pair_problems and not orphan,
        _detail(pair_problems + orphan,
                f"{len(ref_rows)} LEVELUIREF rows, each consecutive after its sampled LEVELUI row, "
                f"issued counts/digests matching, no orphans"))

    size_problems = [f"line {r['lineno']}: {r['width']}x{r['height']} != {width}x{height}"
                     for r in ui_rows if (r["width"], r["height"]) != (width, height)]
    add("log.size", not size_problems,
        _detail(size_problems, f"every LEVELUI row reports {width}x{height}"))

    # A game row needs a LEVELIVE present for the SAME device frame (either log
    # order within the frame); a previous frame's record is not accepted. A
    # LEVELIVE present must not coexist with a menu row for the same dev.
    ive_devs = {r["dev"] for r in rows if r["kind"] == "ive"}
    world_problems = []
    for r in ui_rows:
        if r["mode"] == "game" and r["dev"] not in ive_devs:
            world_problems.append(f"line {r['lineno']}: game dev {r['dev']} has no same-device "
                                  f"LEVELIVE present")
        if r["mode"] == "menu" and r["dev"] in ive_devs:
            world_problems.append(f"line {r['lineno']}: menu dev {r['dev']} coexists with a "
                                  f"LEVELIVE present for the same frame")
    add("log.gameplay_world", not world_problems,
        _detail(world_problems, f"every game row is tied to a same-device LEVELIVE present and no "
                f"LEVELIVE present coexists with a menu row ({len(ive_devs)} LEVELIVE present devs seen)"))

    # ---- dump side
    try:
        data, images, dump_problems = load_dump(dump_root, frames, width, height, set(sampled))
    except (OSError, ValueError) as exc:
        add("dump.load", False, str(exc))
        return _report(checks, {}, require_menu)
    add("dump.inventory", not dump_problems,
        _detail(dump_problems, f"dump tree holds exactly d{{{','.join('d' + str(f) for f in frames)}}} "
                f"plus images/ with the sampled image hashes"))

    samples_report = {}
    frame_fail = False
    for dev in frames:
        fr = data.get(dev)
        if fr is None:
            continue
        prefix = f"frame.{dev}"
        draws = fr["draws"]
        problems = list(fr["receipt_problems"])
        ui = ui_by_dev.get(dev)
        if ui is not None:
            if draws is not None and ui["draws"] != len(draws):
                problems.append(f"LEVELUI draws {ui['draws']} != receipt draw count {len(draws)}")
            digest = receipt_digest(fr["draws_bin"])
            if ui["digest"] != digest:
                problems.append(f"LEVELUI digest16 {ui['digest']} != recomputed FNV over receipt {digest}")
        if draws is not None:
            mode = ui["mode"] if ui else "game"
            problems += content_problems(draws, width, height, mode, require_menu)
        add(f"{prefix}.receipt", not problems, _detail(problems, "receipt parses exactly, bounds and "
            f"digest match, content structurally honest ({len(draws or [])} draws)"))
        if problems:
            frame_fail = True

        if dev in sampled and fr["before"] is not None and fr["after"] is not None \
                and len(fr["before"]) == width * height * 4 and len(fr["after"]) == width * height * 4:
            before = np.frombuffer(fr["before"], dtype=np.uint8).reshape(height, width, 4)
            after = np.frombuffer(fr["after"], dtype=np.uint8).reshape(height, width, 4)
            mode = ui["mode"] if ui else "game"
            pix_problems = []
            if not np.all(before[:, :, 3] == 255):
                pix_problems.append("before.raw alpha channel is not 255 on every pixel")
            if not np.all(after[:, :, 3] == 255):
                pix_problems.append("after.raw alpha channel is not 255 on every pixel "
                                    "(required even if reference and after were mutated identically)")
            if mode == "menu" and not np.all(before == np.array([0, 0, 0, 255], dtype=np.uint8)):
                pix_problems.append("menu before.raw is not opaque black (0,0,0,255) on every pixel")
            changed = int(np.count_nonzero(np.any(before != after, axis=2)))
            if changed == 0:
                pix_problems.append("before.raw == after.raw (no mutation)")
            ref_ok = True
            if fr["reference"] is None:
                pix_problems.append("sampled frame has no reference.raw")
                ref_ok = False
            elif fr["reference"] != fr["after"]:
                pix_problems.append("after.raw != reference.raw byte exact")
                ref_ok = False
            add(f"{prefix}.pixels", not pix_problems,
                _detail(pix_problems, f"{changed} changed pixels, before!=after, after==reference byte exact, "
                        f"alpha conventions hold" + (", menu before opaque black" if mode == "menu" else "")))
            if pix_problems:
                frame_fail = True
            samples_report[str(dev)] = {
                "mode": mode, "changed_pixels": changed,
                "sha256_before": sha256_hex(fr["before"]), "sha256_after": sha256_hex(fr["after"]),
                "sha256_reference": sha256_hex(fr["reference"]) if fr["reference"] is not None else None,
                "sha256_draws": sha256_hex(fr["draws_bin"]),
            }

    # Image files: byte-exact RGBA, FNV of file bytes equals the draw's image hash.
    # The FNV is computed once per distinct hash per invocation.
    img_problems = []
    fnv_cache = {}
    for dev in sampled:
        fr = data.get(dev)
        if fr is None or fr["draws"] is None:
            continue
        for d in fr["draws"]:
            if d["role"] == ROLE_RETICLE:
                continue
            iw, ih, ihash = d["image"]
            key = hex16(ihash)
            blob = images.get(key)
            if blob is None:
                img_problems.append(f"d{dev} draw {d['ordinal']}: missing images/{key}.rgba")
                continue
            if len(blob) != iw * ih * 4:
                img_problems.append(f"images/{key}.rgba is {len(blob)} bytes, expected {iw * ih * 4}")
                continue
            if key not in fnv_cache:
                fnv_cache[key] = fnv1a64(blob)
            if fnv_cache[key] != ihash:
                img_problems.append(f"images/{key}.rgba FNV1a64 does not match the draw's image hash")
    add("dump.images", not img_problems,
        _detail(img_problems, f"{len(images)} atlas images byte-exact, FNV over raw RGBA matches every draw"))

    reticle_seen = any(d["role"] == ROLE_RETICLE
                       for dev in sampled if dev in data and data[dev]["draws"]
                       for d in data[dev]["draws"] if (ui_by_dev.get(dev) or {}).get("mode") == "game")
    clip_seen = any(d["clip"] != (0, 0, width, height)
                    for dev in sampled if dev in data and data[dev]["draws"]
                    and (ui_by_dev.get(dev) or {}).get("mode") == "game"
                    for d in data[dev]["draws"])
    honest_problems = []
    if not reticle_seen:
        honest_problems.append("no Reticle draw in any sampled gameplay frame")
    if not clip_seen:
        honest_problems.append("no clipped draw in any sampled gameplay frame")
    if require_menu:
        menu_sampled = [dev for dev in sampled if ui_by_dev.get(dev, {}).get("mode") == "menu"]
        if not menu_sampled:
            honest_problems.append("--require-menu: no menu frame in the sample list")
    add("log.honest_gameplay", not honest_problems,
        _detail(honest_problems, "artwork + shadow-before-foreground text per frame checked above; reticle and "
                "clipped draws present in sampled gameplay" + ("; menu sample present" if require_menu else "")))

    return _report(checks, samples_report, require_menu)


def _report(checks, samples_report, require_menu):
    passed = sum(1 for c in checks if c["ok"])
    return {
        "tool": "level_ui",
        "ok": passed == len(checks),
        "checks": checks,
        "samples": samples_report,
        "require_menu": bool(require_menu),
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
    }


# ---------------------------------------------------------------- CLI

def parse_frames(text):
    parts = text.split(",")
    devs = []
    for p in parts:
        if not UINT_RE.fullmatch(p):
            raise ValueError(f"malformed --frames entry {p!r}")
        devs.append(int(p))
    if not devs or len(devs) > 64 or devs != sorted(set(devs)):
        raise ValueError("--frames must be a sorted unique CSV of 1..64 positive device frames")
    return devs


def parse_size(text):
    m = SIZE_RE.fullmatch(text)
    if not m:
        raise ValueError(f"malformed --size {text!r}, expected WxH")
    w, h = int(m[1]), int(m[2])
    if not (1 <= w <= MAX_DIM and 1 <= h <= MAX_DIM):
        raise ValueError(f"--size {w}x{h} outside 1..{MAX_DIM}")
    return w, h


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline -level_ui capture verifier (stdlib + numpy only).")
    parser.add_argument("--log", required=True, help="engine log with LEVELUI/LEVELUIREF rows")
    parser.add_argument("--dump", required=True, help="-level_ui_dir dump root")
    parser.add_argument("--frames", required=True, help="sorted unique device frame CSV (the sample list, max 64)")
    parser.add_argument("--size", required=True, help="WxH display size")
    parser.add_argument("--output", required=True, help="report JSON output path")
    parser.add_argument("--require-menu", action="store_true", help="require a sampled paused-menu frame")
    args = parser.parse_args(argv)

    try:
        frames = parse_frames(args.frames)
        width, height = parse_size(args.size)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    try:
        log_path = Path(args.log)
        if log_path.stat().st_size > MAX_LOG_BYTES:
            raise ValueError(f"{log_path.name}: log exceeds {MAX_LOG_BYTES} bytes")
        log_text = log_path.read_bytes().decode("utf-8")
    except (OSError, ValueError, UnicodeDecodeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    report = verify(log_text, args.dump, frames, width, height, args.require_menu)
    report["log"] = Path(args.log).name
    report["dump"] = str(Path(args.dump))
    report["frames"] = frames
    report["size"] = [width, height]

    out = Path(args.output)
    try:
        out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    except OSError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    for c in report["checks"]:
        print(f"[{'PASS' if c['ok'] else 'FAIL'}] {c['id']}: {c['detail']}")
    print(f"summary: {report['summary']['passed']}/{report['summary']['total']} checks passed -> {out}")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

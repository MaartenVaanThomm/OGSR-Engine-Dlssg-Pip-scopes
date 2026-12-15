#!/usr/bin/env python3
"""Independent offline CPU regression gate for the N7 M4 level receiver.

Author: Flint 1.1 (free)
Review fixes (non-finite PCF uv fails closed) and the synthetic regression
suite: Claude Haiku 5.5 (claude-haiku-5-5), see test_receiver.py and
RECEIVER.md. LEVELSUN fix (every armed view writes its three cascade rows,
sampled views also write LEVELSUNWIND and LEVELRECV): Claude Haiku 5.5
(claude-haiku-5-5).

The receiver gate replays, per sampled view, the frozen N7 M4 level
receiver contract: the three native ``LEVELSUN`` cascade transforms, the
``LEVELSUNWIND`` row, the six ordered ``LEVELRECV`` rows (cascade 0..2,
volume then shadow per cascade) and the independently replayed shadow
lookup. The shadow matrices must match the pinned R4 words bit for bit,
the volume matrices must match ``inv(cameraView) @ LEVELSUN.transform`` to
2e-6 absolute per word, the D24 sun maps must have the pinned edges
(2048/2048/1024) with an all-zero u4 upper byte and the tight camera
``.depth.raw`` must hold finite float32 values in [0, 1]. The frozen
deferred ``PSAccum`` receiver block is replayed in float64: per sampled
pixel the clip-volume cascade select (cascade 0/1 by the volume clip test,
else 2), the mask gate, the shadow lookup with the fixed jitter offset,
the bilinear D24 comparison and the far smoothstep fade, and the direct
term is reused from ``direct._predict`` with the visibility applied as
``L + S * vis**2.2``.

The lighting log rows (``LEVELIVE``/``LEVELLIGHT``/``LEVELLIGHTDATA``/
``LEVELBRDF``) are validated by the sibling ``direct.scan_log`` and
``direct.check_samples``; the dump planes are read with the sibling
``direct._load_view_planes``; ``direct.split_brdf`` and ``direct._predict``
are reused unmodified. No D3D/DXGI/Vulkan or engine APIs; Python 3.11
with NumPy.

Companion to ``direct.py``, ``sun_depth.py`` and the level_lighting
contract docs; no per-light shadowing, submitted counts or R4 image
parity is claimed.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import re
import stat
import sys
from pathlib import Path

import numpy as np

import direct
import local_visibility
from direct import (
    HEX8_RE,
    MAX_FRAMES,
    PREFIX_RE,
    U32_MAX,
    InputError,
    Report,
    _lstat_regular,
    _load_view_planes,
    _predict,
    _read_exact,
    check_samples,
    decode_stream,
    parse_data_row,
    parse_light_row,
    parse_view_row,
    scan_log,
    split_brdf,
)
from inputs import u32_to_f32

TOOL = "level_lighting_receiver"
AUTHOR = "Flint 1.1 (free)"
CONTRACT = "N7 M4 level receiver contract v1"
ANCESTOR = "f95697588"
MODEL_CREDIT = ("Receiver visibility after the N7 M4 level receiver "
                 "(C) PSAccum sun block; the unshadowed direct term is "
                 "reused from direct._predict and scaled by vis**2.2.")
PARITY_NOTE = ("Validates the receiver rows, pinned shadow matrices, "
                "volume matrices, D24 map layout and the replayed "
                "shadowed accumulation; it does not claim per-light "
                "shadowing, submitted counts or R4 image parity.")

DIFF_TOL = 0.001
VOLUME_TOL = 2e-6
DIMS = {0: 2048, 1: 2048, 2: 1024}
CASCADE_EDGES = (2048, 2048, 1024)
JITTER = (0.1235962, 0.14588318)
NORMAL_OFFSET = 0.015
D24_MAX = 16777215
MAX_DIM = 16384
MAX_PIXELS = 33554432
VIEWS = ("main", "pip")
FROZEN_PLAYS = (80, 250, 251, 800, 1775)
FROZEN_VIEWS = {80: ("main",), 250: ("pip", "main"),
                 251: ("pip", "main"), 800: ("main",), 1775: ("main",)}
ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")

# Frozen native row order: per play, per view, cascades 0..2.
EXPECTED_SUN = tuple((play, view, casc)
                     for play in FROZEN_PLAYS
                     for view in FROZEN_VIEWS[play]
                     for casc in (0, 1, 2))


# --------------------------------------------------------------------------- CLI parsing
def _parse_frames(text, what):
    out = []
    for part in text.split(","):
        part = part.strip()
        if not part.isdigit():
            raise InputError(f"{what} must be a comma-separated list of "
                             f"non-negative integers, got {part!r}")
        value = int(part)
        if value > U32_MAX:
            raise InputError(f"{what} entry {part!r} exceeds uint32")
        out.append(value)
    if not out:
        raise InputError(f"{what} must not be empty")
    if len(out) > MAX_FRAMES:
        raise InputError(f"{what} carries {len(out)} frames, at most {MAX_FRAMES}")
    if len(set(out)) != len(out):
        raise InputError(f"{what} carries duplicate entries")
    return out


def _parse_size(text):
    match = re.match(r"^(\d+)x(\d+)$", text.strip())
    if not match or int(match.group(1)) <= 0 or int(match.group(2)) <= 0:
        raise InputError(f"--size must look like WxH with positive integers, got {text!r}")
    width, height = int(match.group(1)), int(match.group(2))
    if width > MAX_DIM or height > MAX_DIM:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_DIM} native axis bound")
    if width * height > MAX_PIXELS:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_PIXELS} native pixel bound")
    return width, height


# --------------------------------------------------------------------------- native row parsing
def _u32_token(token, what):
    if not token.isdigit():
        raise ValueError(f"{what} {token!r} is not a uint32")
    value = int(token)
    if value > U32_MAX:
        raise ValueError(f"{what} {token!r} exceeds uint32")
    return value


def _hex8_token(token):
    if not HEX8_RE.fullmatch(token):
        raise ValueError(f"{token!r} is not lowercase 8-hex")
    return token


def _float_words(tokens, what):
    words = []
    for token in tokens:
        value = u32_to_f32(int(token, 16))
        if not math.isfinite(value):
            raise ValueError(f"non-finite matrix word {token}")
        words.append(token)
    return words


def _parse_sun_row(tokens):
    if len(tokens) != 26:
        raise ValueError(f"LEVELSUN needs 26 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    if not tokens[4].isdigit() or int(tokens[4]) not in (0, 1, 2):
        raise ValueError(f"bad cascade {tokens[4]!r}")
    casc = int(tokens[4])
    for token in tokens[5:10]:
        _u32_token(token, "count")
    words = [_hex8_token(t) for t in tokens[10:26]]
    _float_words(words, "matrix")
    return {"dev": dev, "play": play, "view": view, "casc": casc,
            "counts": tokens[5:10], "words": words}


def _parse_wind_row(tokens):
    if len(tokens) != 14:
        raise ValueError(f"LEVELSUNWIND needs 14 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    _u32_token(tokens[4], "image")
    words = [_hex8_token(t) for t in tokens[5:14]]
    _float_words(words, "wind")
    return {"dev": dev, "play": play, "view": view,
            "image": tokens[4], "words": words}


def _parse_recv_row(tokens):
    if len(tokens) != 22:
        raise ValueError(f"LEVELRECV needs 22 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    if not tokens[4].isdigit() or int(tokens[4]) not in (0, 1, 2):
        raise ValueError(f"bad cascade {tokens[4]!r}")
    casc = int(tokens[4])
    if tokens[5] not in ("volume", "shadow"):
        raise ValueError(f"bad matrix kind {tokens[5]!r}")
    words = [_hex8_token(t) for t in tokens[6:22]]
    _float_words(words, "matrix")
    return {"dev": dev, "play": play, "view": view, "casc": casc,
            "kind": tokens[5], "words": words}


def _log_body(line):
    match = PREFIX_RE.match(line)
    return line[match.end():] if match else line


def _collect_native_rows(text, rep):
    sun_rows = []
    wind_rows = []
    recv_rows = []
    for line in text.splitlines():
        body = _log_body(line)
        tokens = body.split()
        if not tokens:
            continue
        marker = tokens[0]
        if marker not in ("LEVELSUN", "LEVELSUNWIND", "LEVELRECV"):
            continue
        try:
            if marker == "LEVELSUN":
                row = _parse_sun_row(tokens)
            elif marker == "LEVELSUNWIND":
                row = _parse_wind_row(tokens)
            else:
                row = _parse_recv_row(tokens)
        except ValueError as error:
            rep.fail("native_malformed", f"{body[:80]}: {error}")
            continue
        if marker == "LEVELSUN":
            sun_rows.append(row)
        elif marker == "LEVELSUNWIND":
            wind_rows.append(row)
        else:
            recv_rows.append(row)
    return sun_rows, wind_rows, recv_rows


# --------------------------------------------------------------------------- pins
def _load_pins(rep, path):
    entry, problem = _lstat_regular(path)
    if problem is not None:
        raise InputError(f"--pins {problem}")
    if entry.st_size > (1 << 20):
        raise InputError(f"--pins {entry.st_size} bytes exceed the 1 MiB cap")
    try:
        pins = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, ValueError) as error:
        raise InputError(f"--pins is not valid JSON: {error}")
    if not isinstance(pins, dict) or not isinstance(pins.get("R4"), dict) \
            or not isinstance(pins["R4"].get("maps"), list):
        rep.fail("pins_malformed", "pins file needs an R4.maps list", target="pins")
        return None
    maps = {}
    order = []
    for index, item in enumerate(pins["R4"]["maps"]):
        where = f"pins.R4.maps[{index}]"
        if not isinstance(item, dict):
            rep.fail("pins_malformed", f"{where} is not an object", target="pins")
            return None
        play, view = item.get("play"), item.get("view")
        casc, dev = item.get("cascade"), item.get("dev")
        shadow = item.get("shadow")
        if play not in FROZEN_PLAYS or view not in VIEWS \
                or casc not in (0, 1, 2) or not isinstance(dev, int) \
                or not isinstance(shadow, list) or len(shadow) != 16 \
                or any(not isinstance(t, str) or not HEX8_RE.fullmatch(t)
                       for t in shadow):
            rep.fail("pins_malformed", f"{where} has a bad key/dev/shadow", target="pins")
            return None
        key = (play, view, casc)
        if key in maps:
            rep.fail("pins_duplicate", f"{where} repeats {key}", target="pins")
            return None
        maps[key] = {"dev": dev, "shadow": shadow}
        order.append(key)
    if order != list(EXPECTED_SUN):
        rep.fail("pins_order", "R4.maps are not in frozen order", target="pins")
        return None
    return maps


# --------------------------------------------------------------------------- matrix helpers
def _row_vec_mat(v, m):
    return np.asarray(v, dtype=np.float64) @ np.asarray(m, dtype=np.float64)


def _matrix_from_words(words):
    return np.array([u32_to_f32(int(t, 16)) for t in words],
                     dtype=np.float64).reshape(4, 4)


def _matrix_from_floats(values):
    return np.array(values, dtype=np.float64).reshape(4, 4)


def _num(value, digits=9):
    if value is None:
        return None
    number = float(value)
    if not math.isfinite(number):
        return None
    return round(number, digits)


# --------------------------------------------------------------------------- dump readers
def _load_sun_maps(rep, dump, play, view):
    folder = dump / f"f{play}"
    target = f"f{play}/{view}"
    maps = {}
    for casc in (0, 1, 2):
        name = f"{view}.sun{casc}.raw"
        path = folder / name
        want = DIMS[casc] * DIMS[casc] * 4
        data = _read_exact(path, f"f{play}/{name}", want, rep, target)
        if data is None:
            return None
        codes = np.frombuffer(data, dtype="<u4")
        if codes.shape != (DIMS[casc] * DIMS[casc],):
            rep.fail("raw_length", f"{target}/{name}: decoded {codes.shape} words",
                     target)
            return None
        if bool(((codes >> 24) != 0).any()):
            rep.fail("stencil_nonzero", f"{target}/{name}: upper byte is not all zero",
                     target)
            return None
        maps[casc] = codes.astype(np.int64).reshape(DIMS[casc], DIMS[casc])
    return maps


def _load_tight_depth(rep, dump, play, view, count, target):
    folder = dump / f"f{play}"
    name = f"{view}.depth.raw"
    path = folder / name
    want = count * 4
    data = _read_exact(path, f"f{play}/{name}", want, rep, target)
    if data is None:
        return None
    values = np.frombuffer(data, dtype="<f4")
    if values.shape != (count,):
        rep.fail("raw_length", f"{target}/{name}: decoded {values.shape} values",
                 target)
        return None
    if not bool(np.isfinite(values).all()) \
            or bool(((values < 0.0) | (values > 1.0)).any()):
        rep.fail("depth_range", f"{target}: {name} must be finite in [0, 1]", target)
        return None
    return values.astype(np.float64)


# --------------------------------------------------------------------------- geometry helpers
def _decode_normal(gb):
    xy = gb[:, :2] * 2 - 1
    nz = 1 - np.abs(xy).sum(axis=1)
    sign = np.where(xy < 0, -1.0, 1.0)
    vectors = np.column_stack((xy + np.minimum(nz, 0.0)[:, None] * sign, nz))
    length = np.sqrt((vectors * vectors).sum(axis=1))
    return vectors / np.maximum(length, 1e-6)[:, None]


def _reconstruct_points(x, y, depth, proj, width, height):
    """N7ReconstructViewPos port: ndc from the pixel center, depth the view z."""
    x = np.asarray(x, dtype=np.float64)
    y = np.asarray(y, dtype=np.float64)
    ndc_x = 2.0 * (x + 0.5) / width - 1.0
    ndc_y = 1.0 - 2.0 * (y + 0.5) / height
    xv = (ndc_x * depth - depth * proj[2, 0] - proj[3, 0]) / proj[0, 0]
    yv = (ndc_y * depth - depth * proj[2, 1] - proj[3, 1]) / proj[1, 1]
    return np.column_stack((xv, yv, depth))


def _smoothstep_unit(t):
    """smoothstep(0, 0.1, t): s = clamp(t*10, 0, 1); result = s*s*(3-2*s)."""
    s = min(max(t * 10.0, 0.0), 1.0)
    return s * (3.0 - 2.0 * s) * s


def _pcf_visibility(map_codes, uv, z, edge, far=False):
    """Bilinear 2x2 D24 comparison.

    Raw texel coords are fx = uv.x*edge - 0.5 and fy = uv.y*edge - 0.5.
    The base index is floor(fx)/floor(fy) (unbounded); tx/fy weights come
    from the fractional parts. Each of the four taps is looked up at
    (floor(fx), floor(fy)) etc.; a tap index outside [0, edge-1] is
    clamped to the edge, except for the far cascade where out-of-range
    taps use the white border (code D24_MAX) and count as hit. A texel
    is hit (1) when z <= code/D24_MAX.
    """
    fx = uv[0] * edge - 0.5
    fy = uv[1] * edge - 0.5
    if not (math.isfinite(fx) and math.isfinite(fy)):
        return 0.0  # fail closed: math.floor(inf) would raise, not classify
    x_base = math.floor(fx)
    y_base = math.floor(fy)
    tx = fx - x_base
    ty = fy - y_base

    def tap(col, row):
        if 0 <= col < edge and 0 <= row < edge:
            code = int(map_codes[row][col])
        else:
            if not far:
                col = min(max(col, 0), edge - 1)
                row = min(max(row, 0), edge - 1)
            code = D24_MAX if far else int(map_codes[row][col])
        return 1.0 if z <= code / D24_MAX else 0.0

    w00 = (1.0 - tx) * (1.0 - ty)
    w01 = tx * (1.0 - ty)
    w10 = (1.0 - tx) * ty
    w11 = tx * ty
    return float(w00 * tap(x_base, y_base)
                  + w01 * tap(x_base + 1, y_base)
                  + w10 * tap(x_base, y_base + 1)
                  + w11 * tap(x_base + 1, y_base + 1))


# --------------------------------------------------------------------------- visibility model
def _view_visibility(idx, gb, x, y, stream, volume, shadow, sun_maps,
                     depth_raw, width, height):
    """Per sampled pixel visibility of the frozen PSAccum receiver block."""
    n = len(idx)
    proj = _matrix_from_floats(stream["projection"])
    # P from the packed position depth.
    z = gb[:, 2]
    P = _reconstruct_points(x.astype(np.float64), y.astype(np.float64),
                            z, proj, width, height)
    # Pcascade: replace the depth with the hardware camera depth where usable.
    denom = depth_raw - proj[2, 2]
    usable = denom != 0.0
    safe = np.where(usable, denom, 1.0)
    hw = proj[3, 2] / safe
    P_h = _reconstruct_points(x.astype(np.float64), y.astype(np.float64),
                              np.where(usable, hw, z), proj, width, height)
    Pcascade = np.where(usable[:, None], P_h, P)
    N = _decode_normal(gb)
    sun_dir = np.asarray(stream["sun_direction"][:3], dtype=np.float64)
    to_sun = -sun_dir
    to_sun = to_sun / max(math.sqrt(float(np.dot(to_sun, to_sun))), 1e-6)
    sun_rgb = np.asarray(stream["sun_color"][:3], dtype=np.float64)
    mask_const = math.sqrt(float(np.dot(sun_rgb, np.array([0.3, 0.48, 0.22])))
                            + 1e-5)
    vis = np.zeros(n, dtype=np.float64)
    for i in range(n):
        mask = float(np.dot(to_sun, N[i])) * mask_const
        if mask < 0.1 / 255.0:
            continue
        cascade = 2
        for c in (0, 1):
            clip = _row_vec_mat(np.append(Pcascade[i], 1.0), volume[c])
            if (abs(clip[0]) <= clip[3] and abs(clip[1]) <= clip[3]
                    and clip[2] >= 0.7 * clip[3] and clip[2] <= clip[3]):
                cascade = c
                break
        Ps = P[i] + N[i] * NORMAL_OFFSET
        sh = _row_vec_mat(np.append(Ps, 1.0), shadow[cascade])
        w = float(sh[3])
        if w == 0.0 or not math.isfinite(w):
            continue
        uvz = sh[:3] / w
        if not bool(np.isfinite(uvz).all()):
            continue
        edge = CASCADE_EDGES[cascade]
        uv = uvz[:2] + np.array(JITTER) / edge
        zcmp = float(uvz[2])
        value = _pcf_visibility(sun_maps[cascade], uv, zcmp, edge,
                                far=(cascade == 2))
        if cascade == 2:
            u, v = float(uvz[0]), float(uvz[1])
            fade = (_smoothstep_unit(u) * _smoothstep_unit(1.0 - u)
                    * _smoothstep_unit(v) * _smoothstep_unit(1.0 - v))
            value = 1.0 - (1.0 - value) * fade
        vis[i] = value
    return vis


# --------------------------------------------------------------------------- log / dump checks
def _check_dump_root(dump, rep, frames):
    try:
        entry = os.lstat(dump)
    except OSError as error:
        rep.fail("dir_missing", f"dump root {dump}: {error}", None)
        return
    if stat.S_ISLNK(entry.st_mode) or not stat.S_ISDIR(entry.st_mode):
        rep.fail("dir_not_regular", f"dump root {dump} is not a directory", None)
        return
    try:
        children = sorted(child.name for child in dump.iterdir())
    except OSError as error:
        rep.fail("dir_missing", f"dump root {dump}: {error}", None)
        return
    want = sorted(f"f{play}" for play in frames)
    got = sorted(name for name in children
                 if name.startswith("f") and name[1:].isdigit())
    other = sorted(name for name in children if name not in got)
    missing = [name for name in want if name not in got]
    extra = [name for name in got if name not in want]
    if missing:
        rep.fail("frame_dir_missing", f"dump root: missing folders {missing}", None)
    if extra or other:
        rep.fail("extra_frame", f"dump root: unexpected entries {extra + other}",
                 None)


def _check_sun_structure(rep, sun_rows):
    """Structure of the full ordered LEVELSUN list, before the sampled filter.

    The native log writes one contiguous triple (cascade 0, 1, 2) for every
    armed active view, including views outside the frozen table. Each triple
    must share one dev, play and view and appear only once per (dev, play,
    view). This check does not depend on frozen views, pins or samples. A bad
    window reports once per run of bad windows and the scan resyncs by one row.
    """
    seen = set()
    in_bad_run = False
    index = 0
    while index + 3 <= len(sun_rows):
        group = sun_rows[index:index + 3]
        head = group[0]
        same = all((r["dev"], r["play"], r["view"])
                   == (head["dev"], head["play"], head["view"]) for r in group)
        if not same or [r["casc"] for r in group] != [0, 1, 2]:
            if not in_bad_run:
                rep.fail("sun_group",
                         f"LEVELSUN rows at {index}: not a contiguous cascade "
                         "0,1,2 triple of one dev/play/view", None)
            in_bad_run = True
            index += 1
            continue
        in_bad_run = False
        key = (head["dev"], head["play"], head["view"])
        if key in seen:
            rep.fail("sun_duplicate",
                     f"LEVELSUN triple dev{key[0]} f{key[1]}/{key[2]} appears "
                     "more than once", None)
        seen.add(key)
        index += 3
    if index < len(sun_rows) and not in_bad_run:
        rep.fail("sun_group",
                 f"LEVELSUN: {len(sun_rows) - index} trailing rows, want whole "
                 "cascade triples", None)


def _check_sun_rows(rep, sun_rows, pins, samples):
    sampled = {(s.play, s.view) for s in samples}
    _check_sun_structure(rep, sun_rows)
    expected_keys = [(p, v, c) for (p, v, c) in EXPECTED_SUN if (p, v) in sampled]
    selected = [r for r in sun_rows if (r["play"], r["view"]) in sampled]
    keys = [(r["play"], r["view"], r["casc"]) for r in selected]
    if keys != expected_keys:
        rep.fail("sun_sequence",
                 f"sun rows {keys} != selected {expected_keys}", None)
        return None
    by_key = {}
    for row in selected:
        key = (row["play"], row["view"], row["casc"])
        pinned = pins.get(key)
        if pinned is None:
            rep.fail("pins_missing", f"f{row['play']}/{row['view']}.sun{row['casc']}",
                     None)
            continue
        if row["dev"] != pinned["dev"]:
            rep.fail("sun_dev_mismatch",
                     f"f{row['play']}/{row['view']}.sun{row['casc']}: "
                     f"dev {row['dev']} != pins {pinned['dev']}", None)
            continue
        by_key[key] = row
    return by_key


def _check_wind_rows(rep, wind_rows, samples):
    expected = {(s.play, s.view): s for s in samples}
    by_key = {}
    for row in wind_rows:
        key = (row["play"], row["view"])
        sample = expected.get(key)
        if sample is None:
            rep.fail("wind_unexpected",
                     f"LEVELSUNWIND on unsampled {key}", None)
            continue
        if row["dev"] != sample.row["dev"]:
            rep.fail("wind_dev_mismatch",
                     f"f{key[0]}/{key[1]}: dev {row['dev']} != "
                     f"{sample.row['dev']}", None)
            continue
        by_key.setdefault(key, []).append(row)
    for key in expected:
        if len(by_key.get(key, [])) != 1:
            rep.fail("wind_count",
                     f"f{key[0]}/{key[1]}: {len(by_key.get(key, []))} "
                     "LEVELSUNWIND rows, want 1", None)


def _check_recv_rows(rep, recv_rows, samples, pins, sun_by_key):
    """Validate the six LEVELRECV rows per sampled view.

    Returns {(play, view): {"volume": [matrix], "shadow": [matrix]}}.
    """
    by_sample = {}
    for row in recv_rows:
        by_sample.setdefault((row["play"], row["view"]), []).append(row)
    expected_keys = {(s.play, s.view) for s in samples}
    for key in by_sample:
        if key not in expected_keys:
            rep.fail("recv_unexpected", f"LEVELRECV on unsampled {key}", None)
    result = {}
    for sample in samples:
        play, view = sample.play, sample.view
        target = f"f{play}/{view}"
        rows = by_sample.get((play, view), [])
        if len(rows) != 6:
            rep.fail("recv_count", f"{target}: {len(rows)} LEVELRECV rows, want 6",
                     target)
            continue
        expected_order = [(c, k) for c in (0, 1, 2) for k in ("volume", "shadow")]
        volume_mats = []
        shadow_mats = []
        ok = True
        try:
            stream = decode_stream(sample.words)
            view_mat = _matrix_from_floats(stream["view"])
            inv_view = np.linalg.inv(view_mat)
        except (IndexError, TypeError, ValueError,
                np.linalg.LinAlgError):
            rep.fail("volume_nonfinite",
                     f"{target}: camera view is singular", target)
            continue
        for index, (c, kind) in enumerate(expected_order):
            row = rows[index]
            if row["casc"] != c or row["kind"] != kind:
                rep.fail("recv_order",
                         f"{target}: LEVELRECV {index} is cascade {row['casc']} "
                         f"{row['kind']}, want cascade {c} {kind}", target)
                ok = False
                break
            if row["dev"] != sample.row["dev"]:
                rep.fail("recv_dev_mismatch",
                         f"{target}: dev {row['dev']} != {sample.row['dev']}",
                         target)
                ok = False
                break
            key = (play, view, c)
            pinned = pins.get(key)
            if pinned is None:
                rep.fail("pins_missing", f"{target}: no pin for cascade {c}", target)
                ok = False
                break
            if row["kind"] == "shadow":
                if row["words"] != pinned["shadow"]:
                    rep.fail("shadow_mismatch",
                             f"{target}: cascade {c} shadow words differ from pins",
                             target)
                    ok = False
                    break
                shadow_mats.append(_matrix_from_words(row["words"]))
            else:
                sun_row = sun_by_key.get(key) if sun_by_key is not None else None
                if sun_row is None:
                    rep.fail("sun_missing", f"{target}: no LEVELSUN for cascade {c}",
                             target)
                    ok = False
                    break
                transform = _matrix_from_words(sun_row["words"])
                expected = inv_view @ transform
                got = _matrix_from_words(row["words"])
                if not (bool(np.isfinite(got).all())
                        and bool(np.isfinite(expected).all())):
                    rep.fail("volume_nonfinite",
                             f"{target}: volume words are not finite", target)
                    ok = False
                    break
                error = float(np.abs(got - expected).max())
                if error > VOLUME_TOL:
                    rep.fail("volume_mismatch",
                             f"{target}: max |volume - inv(view)@transform| "
                             f"{error!r} > {VOLUME_TOL!r}", target)
                    ok = False
                    break
                volume_mats.append(got)
        if ok:
            result[(play, view)] = {"volume": volume_mats, "shadow": shadow_mats}
    return result


# --------------------------------------------------------------------------- view analysis
def _analyze_view(sample, planes, depth_raw, sun_maps, stream, volume, shadow,
                  width, height, rep, local_checked=None, local_dump=None):
    """Replay the receiver accumulation at the sampled pixel subset."""
    play, view = sample.play, sample.view
    target = f"f{play}/{view}"
    resp, sunu = split_brdf(sample.brdf["words"])
    ids = np.frombuffer(planes["id.raw"], dtype="<u4").reshape(-1)
    fg = np.flatnonzero(ids)
    idx = np.unique(np.concatenate([fg[::67],
                                     np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))
    pixels = ids.shape[0]
    pos_full = np.frombuffer(planes["position.raw"], dtype="<f2").reshape(pixels, 4)
    acc_full = np.frombuffer(planes["accum.raw"], dtype="<f2").reshape(pixels, 4)
    if not bool(np.isfinite(acc_full).all()):
        rep.fail("nonfinite_accum", "non-finite accum half values", target)
        return None
    if bool((acc_full[:, 3] != 0.0).any()):
        rep.fail("accum_alpha_nonzero",
                 f"{int((acc_full[:, 3] != 0.0).sum())} accum pixels with nonzero alpha",
                 target)
        return None
    if not bool(np.isfinite(pos_full).all()):
        rep.fail("nonfinite_position", "non-finite position half values", target)
        return None
    if len(idx) == 0:
        rep.fail("no_positions", f"{target}: no sampled positions", target)
        return None
    gb = pos_full[idx].astype(np.float64)
    alb = (np.frombuffer(planes["albedo.raw"], dtype=np.uint8)
           .reshape(pixels, 4)[idx].astype(np.float64) / 255.0)
    x = (idx % width).astype(np.float64)
    y = (idx // width).astype(np.float64)
    light_scale = None
    local_stats = None
    unfiltered_local = None
    if local_checked is not None:
        prepared = local_visibility.prepare_view(
            rep, local_dump, sample, stream, gb, x, y, width, height,
            local_checked)
        if prepared is None:
            return None
        scales, local_stats = prepared
        light_scale = local_visibility.callback_for(scales)
    with np.errstate(over="ignore", invalid="ignore", divide="ignore"):
        sun, local = _predict(x, y, gb, alb, sample.words, resp,
                               sunu[:3].copy(), width, height,
                               light_scale=light_scale)
        if local_stats is not None:
            # The unfiltered rerun (no callback) isolates the shadowed-prefix
            # effect: suppressing only local shadows zeroes the scaled prefix
            # lights, so the delta is against this rerun, not against no
            # lights at all.
            _, unfiltered_local = _predict(x, y, gb, alb, sample.words, resp,
                                           sunu[:3].copy(), width, height)
    if not (bool(np.isfinite(sun).all()) and bool(np.isfinite(local).all())):
        rep.fail("nonfinite_predicted",
                 f"{target}: replayed components are not finite", target)
        return None
    vis = _view_visibility(idx, gb, x, y, stream, volume, shadow, sun_maps,
                           depth_raw[idx], width, height)
    if not bool(np.isfinite(vis).all()):
        rep.fail("nonfinite_visibility", f"{target}: visibility is not finite",
                 target)
        return None
    scale = vis ** 2.2
    pred = local + sun * scale[:, None]
    if not bool(np.isfinite(pred).all()):
        rep.fail("nonfinite_predicted_receiver",
                 f"{target}: receiver prediction is not finite", target)
        return None
    actual = acc_full[idx].astype(np.float64)[:, :3]
    diff = np.abs(pred - actual).max(axis=1)
    if not bool(np.isfinite(diff).all()):
        rep.fail("nonfinite_diff", f"{target}: non-finite difference", target)
        return None
    over001 = diff > DIFF_TOL
    base_local = unfiltered_local if local_stats is not None else local
    unshadowed = sun + base_local
    unshadowed_diff = np.abs(unshadowed - actual).max(axis=1)
    unshadowed_over = unshadowed_diff > DIFF_TOL
    entry = {
        "play": play,
        "view": view,
        "dev": sample.row["dev"],
        "bytes": {name: len(planes[name]) for name in planes},
        "samples": int(len(idx)),
        "shadowed": int((vis == 0.0).sum()),
        "partial": int(((vis > 0.0) & (vis < 1.0)).sum()),
        "full": int((vis == 1.0).sum()),
        "over_001": int(over001.sum()),
        "max_abs": _num(float(diff.max())) if len(diff) else 0.0,
        "unshadowed_over_001": int(unshadowed_over.sum()),
        "first_failure": None,
        "complete": True,
    }
    if local_stats is not None:
        suppressed_over = int(
            (np.abs(local - unfiltered_local).max(axis=1) > DIFF_TOL).sum())
        entry["local"] = {
            "volumes": int(local_checked["nvol"]),
            "cookie": local_checked["cookie"] is not None,
            "pairs": int(local_stats["pairs"]),
            "occluded": int(local_stats["occluded"]),
            "partial": int(local_stats["partial"]),
            "lit": int(local_stats["lit"]),
            "suppressed_over_001": suppressed_over,
        }
    if bool(over001.any()):
        first = int(np.flatnonzero(over001)[0])
        entry["first_failure"] = {
            "flat": int(idx[first]),
            "x": int(idx[first] % width),
            "y": int(idx[first] // width),
            "diff": _num(float(diff[first])),
            "actual": [_num(v) for v in actual[first]],
            "predicted": [_num(v) for v in pred[first]],
        }
        rep.fail("receiver_mismatch",
                 f"{target}: {int(over001.sum())} of {entry['samples']} samples "
                 f"above {DIFF_TOL} (max {entry['max_abs']})", target)
    return entry


# --------------------------------------------------------------------------- analyze
def _read_log_text(path):
    with open(path, "r", encoding="utf-8-sig", errors="replace", newline="") as handle:
        return handle.read()


def analyze(log_path, dump_dir, pins_path, frames, pip_frames, size,
            local=False):
    """Validate one log plus one live root; return the strict JSON report.

    With local=True the opt-in local-light receiver profile runs: the
    sampled-only LEVELLOCAL/VOL/MAT rows are joined to the samples, the
    published depth tiles and cookie scale the per-light direct term, and
    per-view plus total local stats are reported. The default path is
    untouched.
    """
    width, height = size
    pixels = width * height
    rep = Report()
    pins = _load_pins(rep, Path(pins_path))
    if pins is None:
        return {"tool": TOOL, "status": "invalid", "failures": rep.failures,
                "views": [], "totals": {}}
    dump = Path(dump_dir)
    _check_dump_root(dump, rep, frames)
    samples = scan_log(str(log_path), frames, pip_frames, rep)
    log_ok = False
    if samples is not None:
        log_ok = check_samples(samples, frames, pip_frames, rep)
    try:
        text = _read_log_text(log_path)
    except (OSError, UnicodeError) as error:
        rep.fail("log_unreadable", f"{log_path}: {error}", None)
        return {"tool": TOOL, "status": "invalid",
                "failures": rep.failures, "views": [], "totals": {}}
    sun_rows, wind_rows, recv_rows = _collect_native_rows(ANSI_RE.sub("", text), rep)
    sun_by_key = _check_sun_rows(rep, sun_rows, pins, samples or [])
    _check_wind_rows(rep, wind_rows, samples or [])
    matrices_by_view = _check_recv_rows(rep, recv_rows, samples or [], pins,
                                        sun_by_key)
    local_rows, local_vols, local_mats = ([], [], [])
    local_by_view = {}
    if local:
        local_rows, local_vols, local_mats = \
            local_visibility.collect_local_rows(ANSI_RE.sub("", text), rep)
        checked = local_visibility.check_local_rows(
            rep, local_rows, local_vols, local_mats, samples or [])
        if checked is not None:
            local_by_view = checked
    process_views = bool(samples) and log_ok and not rep.failures
    sun_maps_by_view = {}
    if process_views:
        for sample in samples:
            play, view = sample.play, sample.view
            if (play, view) in sun_maps_by_view:
                continue
            maps = _load_sun_maps(rep, dump, play, view)
            if maps is None:
                continue
            sun_maps_by_view[(play, view)] = maps
    views_out = []
    totals = {"positions": 0, "shadowed": 0, "partial": 0, "full": 0,
              "over_001": 0, "max_abs": 0.0, "unshadowed_over_001": 0}
    local_totals = {"pairs": 0, "occluded": 0, "partial": 0, "lit": 0,
                    "suppressed_over_001": 0, "cookie_views": 0}
    complete_count = 0
    for sample in (samples or []):
        play, view = sample.play, sample.view
        if not process_views:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        target = f"f{play}/{view}"
        if sample.row["width"] != width or sample.row["height"] != height:
            rep.fail("view_size_mismatch",
                     f"{target}: LEVELIVE {sample.row['width']}x"
                     f"{sample.row['height']} != --size {width}x{height}", target)
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        planes = _load_view_planes(dump, play, view, pixels, rep)
        if planes is None:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        depth_raw = _load_tight_depth(rep, dump, play, view, pixels, target)
        if depth_raw is None:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        if (play, view) not in matrices_by_view \
                or (play, view) not in sun_maps_by_view:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        stream = decode_stream(sample.words)
        local_checked = local_by_view.get((play, view)) if local else None
        if local and local_checked is None:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        entry = _analyze_view(sample, planes, depth_raw,
                              sun_maps_by_view[(play, view)],
                              stream,
                              matrices_by_view[(play, view)]["volume"],
                              matrices_by_view[(play, view)]["shadow"],
                              width, height, rep,
                              local_checked=local_checked,
                              local_dump=dump)
        if entry is None:
            views_out.append({"play": play, "view": view, "complete": False})
            continue
        views_out.append(entry)
        complete_count += 1
        totals["positions"] += entry["samples"]
        totals["shadowed"] += entry["shadowed"]
        totals["partial"] += entry["partial"]
        totals["full"] += entry["full"]
        totals["over_001"] += entry["over_001"]
        totals["unshadowed_over_001"] += entry["unshadowed_over_001"]
        if entry["max_abs"] is not None:
            totals["max_abs"] = max(totals["max_abs"], entry["max_abs"])
        if "local" in entry:
            for key in ("pairs", "occluded", "partial", "lit",
                        "suppressed_over_001"):
                local_totals[key] += entry["local"][key]
            local_totals["cookie_views"] += int(entry["local"]["cookie"])
    if process_views and complete_count == len(samples or []) \
            and totals["positions"] > 0 \
            and totals["unshadowed_over_001"] == 0:
        rep.fail("unshadowed_would_pass",
                 "run evidence: the unshadowed comparison already passes, "
                 "so no receiver shadow is exercised", None)
    report = {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "model": MODEL_CREDIT,
        "limits": PARITY_NOTE,
        "size": {"width": width, "height": height, "pixels": pixels},
        "frames": list(frames),
        "pip": list(pip_frames),
        "log": str(log_path),
        "dump": str(dump_dir),
        "pins": str(pins_path),
        "status": "invalid" if rep.failures else "valid",
        "failures": rep.failures,
        "warnings": rep.warnings,
        "views": views_out,
        "totals": {
            "views": complete_count,
            "positions": totals["positions"],
            "shadowed": totals["shadowed"],
            "partial": totals["partial"],
            "full": totals["full"],
            "over_001": totals["over_001"],
            "max_abs": _num(totals["max_abs"]),
            "unshadowed_over_001": totals["unshadowed_over_001"],
        },
    }
    if local:
        report["local_totals"] = dict(local_totals)
    return report


# --------------------------------------------------------------------------- CLI
def _parse_args(argv):
    ap = argparse.ArgumentParser(
        description="Independent CPU replay of the N7 M4 level receiver: "
                    "one engine log plus one native receiver live root. "
                    "Default profile replays the sun receiver; --local adds "
                    "the opt-in local-light shadow plus projected-cookie "
                    "profile.")
    ap.add_argument("--log", required=True, help="engine log with the receiver rows")
    ap.add_argument("--dump", required=True,
                    help="native receiver live root (f<play> folders)")
    ap.add_argument("--pins", required=True,
                    help="pinned R4 receiver JSON (R4.maps)")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251")
    ap.add_argument("--pip", default="",
                    help="comma-separated subset of --frames with pip views (default: none)")
    ap.add_argument("--size", required=True, help="required plane size, e.g. 2560x1440")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    ap.add_argument("--local", action="store_true",
                    help="opt-in local-light receiver profile: join the "
                         "LEVELLOCAL/VOL/MAT rows, published depth tiles and "
                         "cookie, and scale the per-light direct term")
    return ap.parse_args(argv)


def _output_alias(args):
    """Refuse --output that aliases the log, pins or the dump root."""
    if not args.output:
        return None
    try:
        out = Path(args.output).resolve()
    except OSError:
        return None
    for name in (args.log, args.pins):
        try:
            if out == Path(name).resolve():
                return f"--output {args.output} aliases {name}"
        except OSError:
            pass
    try:
        dump = Path(args.dump).resolve()
    except OSError:
        return None
    if out == dump or dump in out.parents:
        return f"--output {args.output} is inside the dump root {args.dump}"
    return None


def main(argv=None):
    args = _parse_args(argv)
    alias = _output_alias(args)
    if alias is not None:
        print(f"error: {alias}", file=sys.stderr)
        return 2
    try:
        frames = _parse_frames(args.frames, "--frames")
        pip_frames = _parse_frames(args.pip, "--pip") if args.pip.strip() else []
        size = _parse_size(args.size)
        if any(play not in frames for play in pip_frames):
            raise InputError("--pip entries must be a subset of --frames")
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    try:
        report = analyze(args.log, args.dump, args.pins, frames, pip_frames, size,
                         local=args.local)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        try:
            Path(args.output).write_text(text, encoding="utf-8")
        except OSError as error:
            print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
            return 1
    else:
        sys.stdout.write(text)
    print(f"status: {report['status']} ({len(report['failures'])} failures, "
          f"{len(report['views'])} views)", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())

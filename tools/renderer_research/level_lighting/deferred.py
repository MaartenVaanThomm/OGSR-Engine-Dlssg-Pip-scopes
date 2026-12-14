#!/usr/bin/env python3
"""Independent CPU validator for the N7 M1 deferred-lighting live roots.

Author: Muse Code (Muse Spark, T3 Code)

Compares one native deferred live root (--dump) against one native input-only
live root (--control) of the same run and validates the four extra per-view
deferred planes of the frozen N7 M1 deferred-lighting first integration
contract v1.1 (branch dx12-native-level ancestor 669738fa1, see the private
``n7-geometry-v11.txt`` / ``n7-deferred-v11.txt`` held outside the repository):

  <view>.position.raw  RGBA16F, oct-encoded normal xy in [0,1], positive
                       view-space z, packed surface word per gbuffer.py
  <view>.albedo.raw    RGBA8 base colour / gloss
  <view>.accum.raw     RGBA16F lighting accumulation, finite nonnegative
  <view>.scene.raw     RGBA16F linear Rec.709 scene, finite nonnegative RGB,
                       alpha exactly 1 (sky prepopulated on background)
  <view>.color.raw     RGBA8 display = pow(saturate(scene), 1/2.2) to nearest
                       unorm, alpha 255, at most 1 code of error per channel

Common files (``.id.raw`` R32_UINT, ``.depth.raw`` D32_FLOAT, ``.color.raw``
RGBA8, ``.issued``, ``.trees``, ``.rigid``, ``.skin`` and ``main.hands`` only)
must be byte-identical to the control run except ``.color.raw``, which must
show some changed RGB across the run. Receipts (``.issued``/``.trees``/
``.rigid``/``.skin``/``.hands``) are opaque, possibly empty, size-capped and
stream-compared; they are never parsed here.

``id == 0`` background pixels must carry depth exactly 1 with zeroed
position/albedo/accum; foreground (``id != 0``) needs finite depth in
``[0, 1)``. Hand-flagged ids (``>= 0xE0000000``) are main-only with depth at
most 0.02. The report carries per-view foreground/background highlight stats;
the run needs at least one foreground pixel and nonzero accumulation, but no
per-light or R4 claims are made (``parity_claimed: false``).

With ``--weather`` (``weather=True``) each sampled dump view additionally
carries ``<view>.sky.raw`` (sky draw) and ``<view>.weather.raw`` (after the
clouds), both tight RGBA16F: finite everywhere, nonnegative RGB, sky alpha
exactly 0 and weather alpha finite only. Every ``id == 0`` pixel must satisfy
``scene.rgb == pow(weather.rgb, 2.2)`` within ``max(0.000002,
0.0011 * expected)`` per channel, with no saturation above 1. The run then
also needs at least one ``id == 0`` pixel, one cloud-changed RGB pixel and
nonzero sky RGB. The control side never carries the weather planes.

Python 3.11 standard library + NumPy. No D3D/DXGI/Vulkan or engine APIs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import stat
import sys
from pathlib import Path

import numpy as np

from gbuffer import (
    decode_position_plane,
    decode_oct_normal,
    packed_structure_counts,
)

TOOL = "level_lighting_deferred"
AUTHOR = "Muse Code (Muse Spark, T3 Code)"
CONTRACT = "N7 M1 deferred-lighting first integration contract v1.1"
ANCESTOR = "669738fa1"
PARITY_NOTE = ("Validates the deferred plane structure and the scene to display "
               "transfer against an input-only control run; it proves no per-light "
               "contributions, shadowing, submitted counts or R4 image parity.")

MAX_DIM = 16384
MAX_PIXELS = 33554432
MAX_FRAMES = 16
RECEIPT_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate receipt
STREAM_CHUNK = 1 << 20  # 1 MiB streaming compare window
ROW_CHUNK = 128  # row window bounding transient decode memory
U32_MAX = 0xFFFFFFFF
INV_GAMMA = 1.0 / 2.2
HANDS_ID_FLAG = 0xE0000000
HANDS_DEPTH_MAX = 0.02
NORMAL_UNIT_TOL = 1e-3  # same bound as gbuffer.py

VIEWS = ("main", "pip")
COMMON_SUFFIXES = ("id.raw", "depth.raw", "color.raw", "issued", "trees",
                   "rigid", "skin")
DEFERRED_SUFFIXES = ("position.raw", "albedo.raw", "accum.raw", "scene.raw")
WEATHER_SUFFIXES = ("sky.raw", "weather.raw")
# Raw bytes per pixel of the tightly packed little-endian planes.
PLANE_BPP = {
    "id.raw": 4,
    "depth.raw": 4,
    "color.raw": 4,
    "position.raw": 8,
    "albedo.raw": 4,
    "accum.raw": 8,
    "scene.raw": 8,
    "sky.raw": 8,
    "weather.raw": 8,
}
WEATHER_TOL_ABS = 0.000002
WEATHER_TOL_REL = 0.0011
WEATHER_GAMMA = 2.2


class InputError(Exception):
    """Bad caller input (CLI arguments). Exit code 2."""


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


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
    import re
    match = re.match(r"^(\d+)x(\d+)$", text.strip())
    if not match or int(match.group(1)) <= 0 or int(match.group(2)) <= 0:
        raise InputError(f"--size must look like WxH with positive integers, got {text!r}")
    width, height = int(match.group(1)), int(match.group(2))
    if width > MAX_DIM or height > MAX_DIM:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_DIM} native axis bound")
    if width * height > MAX_PIXELS:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_PIXELS} native pixel bound")
    return width, height


# --------------------------------------------------------------------------- safe file access
def _lstat_regular(path):
    """lstat without following links; reject symlinks and non-regular files."""
    try:
        entry = os.lstat(path)
    except OSError as error:
        return None, f"unreadable: {error}"
    if stat.S_ISLNK(entry.st_mode):
        return None, "symlink"
    if not stat.S_ISREG(entry.st_mode):
        return None, "not a regular file"
    return entry, None


def _safe_child(directory, name, rep, target):
    """Resolve one constructed child name; fail closed outside the directory."""
    path = directory / name
    try:
        resolved = path.resolve()
    except OSError as error:
        rep.fail("raw_stat_error", f"{name}: {error}", target)
        return None
    try:
        real_dir = directory.resolve()
    except OSError as error:
        rep.fail("raw_stat_error", f"{directory}: {error}", target)
        return None
    if resolved.parent != real_dir:
        rep.fail("path_outside_dir", f"{name} resolves outside the live root", target)
        return None
    return path


def _read_exact(path, name, want_bytes, rep, target, cap=None):
    """Stat-cap then read one file whose size is known (raw) or capped (receipt)."""
    entry, problem = _lstat_regular(path)
    if problem is not None:
        rep.fail("symlink_raw" if problem == "symlink" else "raw_stat_error",
                 f"{name}: {problem}", target)
        return None
    limit = want_bytes if cap is None else min(want_bytes, cap)
    if entry.st_size != want_bytes and cap is None:
        rep.fail("raw_size_mismatch",
                 f"{name}: {entry.st_size} bytes on disk, expected {want_bytes}", target)
        return None
    if entry.st_size > limit:
        rep.fail("raw_oversize",
                 f"{name}: {entry.st_size} bytes exceeds {limit}", target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("raw_read_error", f"{name}: {error}", target)
        return None
    if len(data) != entry.st_size:
        rep.fail("raw_read_error",
                 f"{name}: read {len(data)} bytes, stat said {entry.st_size}", target)
        return None
    return data


def _common_prefix(left, right):
    count = 0
    for a, b in zip(left, right):
        if a != b:
            break
        count += 1
    return count


# --------------------------------------------------------------------------- structure
def _expected_names(view, weather=False):
    names = [f"{view}.{suffix}" for suffix in COMMON_SUFFIXES + DEFERRED_SUFFIXES]
    if weather:
        names += [f"{view}.{suffix}" for suffix in WEATHER_SUFFIXES]
    if view == "main":
        names.append("main.hands")
    return names


def _expected_control_names(view):
    names = [f"{view}.{suffix}" for suffix in COMMON_SUFFIXES]
    if view == "main":
        names.append("main.hands")
    return names


def _list_live_dir(root, rep, target, what):
    """Map a live root to its f<play> directories, fail-closed on links."""
    try:
        entry = os.lstat(root)
    except OSError as error:
        rep.fail("dir_missing", f"{what} root {root}: {error}", target)
        return None
    if stat.S_ISLNK(entry.st_mode):
        rep.fail("dir_missing", f"{what} root {root} is a symlink", target)
        return None
    if not stat.S_ISDIR(entry.st_mode):
        rep.fail("dir_not_regular", f"{what} root {root} is not a directory", target)
        return None
    try:
        children = sorted(child.name for child in root.iterdir())
    except OSError as error:
        rep.fail("dir_missing", f"{what} root {root}: {error}", target)
        return None
    return children


def _check_folder_files(folder, names, rep, target):
    """Exact file-set check of one f<play> folder; returns usable paths or None."""
    try:
        on_disk = sorted(child.name for child in folder.iterdir())
    except OSError as error:
        rep.fail("dir_missing", f"{folder}: {error}", target)
        return None
    want = sorted(names)
    if on_disk != want:
        missing = [name for name in want if name not in on_disk]
        extra = [name for name in on_disk if name not in want]
        if missing:
            rep.fail("missing_file", f"{folder.name}: missing {missing}", target)
        if extra:
            rep.fail("extra_file", f"{folder.name}: unexpected {extra}", target)
        return None
    paths = {}
    for name in want:
        path = _safe_child(folder, name, rep, target)
        if path is None:
            return None
        entry, problem = _lstat_regular(path)
        if problem is not None:
            rep.fail("symlink_raw" if problem == "symlink" else "raw_stat_error",
                     f"{folder.name}/{name}: {problem}", target)
            return None
        paths[name] = path
    return paths


def _folder_views(root, play, views, deferred_expected, rep, weather=False):
    """Exact file-set check of one f<play> folder against the union of its
    views' files; returns {view: {name: path}} or None on failure."""
    target = f"f{play}"
    folder = root / f"f{play}"
    try:
        folder_entry = os.lstat(folder)
    except OSError as error:
        rep.fail("frame_dir_missing", f"{target}: {error}", target)
        return None
    if stat.S_ISLNK(folder_entry.st_mode):
        rep.fail("frame_dir_missing", f"{target}: symlinked frame directory", target)
        return None
    if not stat.S_ISDIR(folder_entry.st_mode):
        rep.fail("frame_dir_missing", f"{target}: not a directory", target)
        return None
    if deferred_expected:
        names = [name for view in views for name in _expected_names(view, weather)]
    else:
        names = [name for view in views for name in _expected_control_names(view)]
    paths = _check_folder_files(folder, names, rep, target)
    if paths is None:
        return None
    return {view: {name: paths[name] for name in
                   (_expected_names(view, weather) if deferred_expected
                    else _expected_control_names(view))}
            for view in views}


def _sha256_hex(data):
    return hashlib.sha256(data).hexdigest()


def _num(value, digits=6):
    if value is None:
        return None
    number = float(value)
    if not math.isfinite(number):
        return None
    return round(number, digits)


# --------------------------------------------------------------------------- per-view validation
def _validate_pixels(play, view, planes, control_color, width, height, pixels,
                     rep, stats, totals, weather=None):
    """Chunked pixel checks over one view; updates stats and run totals."""
    target = f"f{play}/{view}"
    rows_total = height
    id_u32 = np.frombuffer(planes["id.raw"], dtype="<u4").reshape(rows_total, width)
    depth_f32 = np.frombuffer(planes["depth.raw"], dtype="<f4").reshape(rows_total, width)
    color_u8 = np.frombuffer(planes["color.raw"], dtype=np.uint8).reshape(rows_total, width, 4)
    ctrl_u8 = np.frombuffer(control_color, dtype=np.uint8).reshape(rows_total, width, 4)
    pos_f16 = np.frombuffer(planes["position.raw"], dtype="<f2").reshape(rows_total, width, 4)
    alb_u8 = np.frombuffer(planes["albedo.raw"], dtype=np.uint8).reshape(rows_total, width, 4)
    acc_f16 = np.frombuffer(planes["accum.raw"], dtype="<f2").reshape(rows_total, width, 4)
    scn_f16 = np.frombuffer(planes["scene.raw"], dtype="<f2").reshape(rows_total, width, 4)
    if weather is not None:
        sky_f16 = np.frombuffer(weather[0], dtype="<f2").reshape(rows_total, width, 4)
        wth_f16 = np.frombuffer(weather[1], dtype="<f2").reshape(rows_total, width, 4)

    fg_total = 0
    changed_total = 0
    acc_nonzero_total = 0
    transfer_bad = 0
    transfer_max = 0
    wth_convert_bad = 0
    wth_convert_max = 0.0
    wth_convert_seen = False
    wth_changed_total = 0
    wth_sky_max = 0.0
    wth_rgb_max = 0.0
    wth_finite_seen = False
    oct_x_min, oct_x_max, oct_y_min, oct_y_max = 1.0, 0.0, 1.0, 0.0
    z_fg_min, z_fg_max = math.inf, -math.inf
    depth_min, depth_max = math.inf, -math.inf
    depth_fg_min, depth_fg_max = math.inf, -math.inf
    acc_min, acc_max = math.inf, -math.inf
    scn_rgb_max = 0.0
    scn_bg_max = 0.0
    scn_bg_seen = False
    struct_totals = {"low_bits_nonzero": 0, "must_be_set_clear": 0,
                     "exponent_guard_missing": 0, "exponent_all_ones": 0,
                     "sign_guard_mismatch": 0}
    normal_err_max = 0.0
    normal_err_seen = False

    for start in range(0, rows_total, ROW_CHUNK):
        stop = min(start + ROW_CHUNK, rows_total)
        ids = id_u32[start:stop].reshape(-1)
        fg = ids != np.uint32(0)
        fg_total += int(fg.sum())
        bg = ~fg

        depth = depth_f32[start:stop].reshape(-1).astype(np.float64)
        finite_depth = np.isfinite(depth)
        if not bool(finite_depth.all()):
            rep.fail("nonfinite_depth",
                     f"{int((~finite_depth).sum())} non-finite depth pixels rows "
                     f"{start}..{stop}", target)
        depth_min = min(depth_min, float(np.min(depth[finite_depth])) if finite_depth.any() else depth_min)
        depth_max = max(depth_max, float(np.max(depth[finite_depth])) if finite_depth.any() else depth_max)
        bg_depth = depth[bg]
        if bg.any() and not bool(((bg_depth == np.float64(np.float32(1.0))) &
                                  np.isfinite(bg_depth)).all()):
            rep.fail("bg_depth_not_one",
                     f"{int((bg_depth != np.float64(np.float32(1.0))).sum())} background "
                     f"pixels without depth 1 rows {start}..{stop}", target)
        fg_depth = depth[fg]
        if fg.any():
            ok_fg = np.isfinite(fg_depth) & (fg_depth >= 0.0) & (fg_depth < 1.0)
            if not bool(ok_fg.all()):
                rep.fail("fg_depth_out_of_range",
                         f"{int((~ok_fg).sum())} foreground pixels outside finite "
                         f"[0,1) rows {start}..{stop}", target)
            else:
                depth_fg_min = min(depth_fg_min, float(np.min(fg_depth)))
                depth_fg_max = max(depth_fg_max, float(np.max(fg_depth)))

        hands = fg & (ids >= np.uint32(HANDS_ID_FLAG))
        if hands.any():
            if view != "main":
                rep.fail("hands_in_pip",
                         f"{int(hands.sum())} hand-flagged ids on pip rows "
                         f"{start}..{stop}", target)
            else:
                hands_depth = depth[hands]
                bad_hands = (~np.isfinite(hands_depth) |
                             (hands_depth < 0.0) |
                             (hands_depth > np.float64(HANDS_DEPTH_MAX)))
                if bad_hands.any():
                    rep.fail("hands_depth_out_of_range",
                             f"{int(bad_hands.sum())} hands pixels outside [0, 0.02] "
                             f"rows {start}..{stop}", target)

        # Position: decode through the shared gbuffer packing helpers.
        pos_bytes = planes["position.raw"]
        base = start * width * 8
        chunk = pos_bytes[base:(stop - start) * width * 8 + base]
        xy, z, bits = decode_position_plane(chunk, (stop - start) * width)
        if not (bool(np.isfinite(xy).all()) and bool(np.isfinite(z).all())
                and bool(np.isfinite(bits.view(np.float32).astype(np.float64)).all())):
            rep.fail("nonfinite_position",
                     f"non-finite position half values rows {start}..{stop}", target)
        in_rng = (xy >= 0.0) & (xy <= 1.0)
        if not bool(in_rng.all()):
            rep.fail("oct_out_of_range",
                     f"{int((~in_rng).sum())} oct components outside [0,1] rows "
                     f"{start}..{stop}", target)
        oct_x_min = min(oct_x_min, float(np.min(xy[:, 0])))
        oct_x_max = max(oct_x_max, float(np.max(xy[:, 0])))
        oct_y_min = min(oct_y_min, float(np.min(xy[:, 1])))
        oct_y_max = max(oct_y_max, float(np.max(xy[:, 1])))
        if bg.any():
            bg_zero = ((xy[bg] == 0.0).all(axis=1) & (z[bg] == 0.0) & (bits[bg] == 0))
            if not bool(bg_zero.all()):
                rep.fail("bg_plane_not_zero",
                         f"{int((~bg_zero).sum())} background pixels with nonzero "
                         f"position rows {start}..{stop}", target)
        if fg.any():
            fg_z = z[fg]
            if not bool((fg_z > 0.0).all()):
                rep.fail("view_depth_nonpositive",
                         f"{int((fg_z <= 0.0).sum())} foreground pixels with view "
                         f"depth <= 0 rows {start}..{stop}", target)
            else:
                z_fg_min = min(z_fg_min, float(np.min(fg_z)))
                z_fg_max = max(z_fg_max, float(np.max(fg_z)))
            counts = packed_structure_counts(bits[fg])
            for key, value in counts.items():
                struct_totals[key] += int(value)
            if sum(counts.values()):
                rep.fail("packed_word_structure",
                         f"{sum(counts.values())} foreground packed words violate "
                         f"the gbuffer invariants {counts} rows {start}..{stop}", target)
            normals, raw_len = decode_oct_normal(xy[fg])
            unit = np.linalg.norm(normals, axis=1)
            err = float(np.max(np.abs(unit - 1.0)))
            normal_err_max = max(normal_err_max, err)
            normal_err_seen = True
            if not (bool(np.isfinite(raw_len).all()) and bool((raw_len > 0.0).all())
                    and math.isfinite(err) and err <= NORMAL_UNIT_TOL):
                rep.fail("normal_not_normalized",
                         f"decoded normals not finite unit vectors (max abs length "
                         f"error {err}) rows {start}..{stop}", target)

        # Albedo: background must be zeroed; foreground carries no extra rule.
        alb = alb_u8[start:stop].reshape(-1, 4)
        if bg.any() and int((alb[bg] != 0).sum()):
            rep.fail("bg_plane_not_zero",
                     f"background pixels with nonzero albedo rows {start}..{stop}", target)

        # Accumulation: finite and nonnegative everywhere; track nonzero.
        acc = acc_f16[start:stop].reshape(-1, 4).astype(np.float32).astype(np.float64)
        if not bool(np.isfinite(acc).all()):
            rep.fail("nonfinite_accum",
                     f"non-finite accum values rows {start}..{stop}", target)
        else:
            acc_min = min(acc_min, float(np.min(acc)))
            acc_max = max(acc_max, float(np.max(acc)))
            if bool((acc < 0.0).any()):
                rep.fail("negative_accum",
                         f"{int((acc < 0.0).sum())} negative accum components rows "
                         f"{start}..{stop}", target)
            acc_nonzero_total += int(((acc != 0.0)).any(axis=1).sum())
        if bg.any() and int((acc[bg] != 0.0).sum()):
            rep.fail("bg_plane_not_zero",
                     f"background pixels with nonzero accum rows {start}..{stop}", target)

        # Scene: finite, nonnegative RGB, alpha exactly 1 (sky lives here).
        scn = scn_f16[start:stop].reshape(-1, 4).astype(np.float32).astype(np.float64)
        if not bool(np.isfinite(scn).all()):
            rep.fail("nonfinite_scene",
                     f"non-finite scene values rows {start}..{stop}", target)
            scn_finite = np.isfinite(scn).all(axis=1)
        else:
            scn_finite = np.ones(scn.shape[0], dtype=bool)
            scn_rgb_max = max(scn_rgb_max, float(np.max(scn[:, :3])))
            if bg.any():
                scn_bg_max = max(scn_bg_max, float(np.max(scn[bg][:, :3])))
                scn_bg_seen = True
            if bool((scn[:, :3] < 0.0).any()):
                rep.fail("negative_scene",
                         f"{int((scn[:, :3] < 0.0).sum())} negative scene RGB "
                         f"components rows {start}..{stop}", target)
            if not bool((scn[:, 3] == 1.0).all()):
                rep.fail("scene_alpha_not_one",
                         f"{int((scn[:, 3] != 1.0).sum())} scene pixels with alpha "
                         f"!= 1 rows {start}..{stop}", target)

        # Weather gate (deferred side only): sky before clouds, weather after.
        if weather is not None:
            sky = sky_f16[start:stop].reshape(-1, 4).astype(np.float32).astype(np.float64)
            wth = wth_f16[start:stop].reshape(-1, 4).astype(np.float32).astype(np.float64)
            if not bool(np.isfinite(sky).all()):
                rep.fail("nonfinite_sky",
                         f"non-finite sky values rows {start}..{stop}", target)
            if bool((sky[:, :3] < 0.0).any()):
                rep.fail("negative_sky_rgb",
                         f"{int((sky[:, :3] < 0.0).sum())} negative sky RGB "
                         f"components rows {start}..{stop}", target)
            if not bool((sky[:, 3] == 0.0).all()):
                rep.fail("sky_alpha_not_zero",
                         f"{int((sky[:, 3] != 0.0).sum())} sky pixels with alpha "
                         f"!= 0 rows {start}..{stop}", target)
            if not bool(np.isfinite(wth).all()):
                rep.fail("nonfinite_weather",
                         f"non-finite weather values rows {start}..{stop}", target)
            if bool((wth[:, :3] < 0.0).any()):
                rep.fail("negative_weather_rgb",
                         f"{int((wth[:, :3] < 0.0).sum())} negative weather RGB "
                         f"components rows {start}..{stop}", target)
            sky_finite = np.isfinite(sky).all(axis=1)
            wth_finite = np.isfinite(wth).all(axis=1)
            both_finite = sky_finite & wth_finite
            if both_finite.any():
                wth_finite_seen = True
                wth_sky_max = max(wth_sky_max, float(np.max(sky[both_finite][:, :3])))
                wth_rgb_max = max(wth_rgb_max, float(np.max(wth[both_finite][:, :3])))
                wth_changed_total += int((wth[both_finite][:, :3] !=
                                          sky[both_finite][:, :3]).any(axis=1).sum())
            scn_finite_row = np.isfinite(scn).all(axis=1)
            check = bg & scn_finite_row & wth_finite & (wth[:, :3] >= 0.0).all(axis=1)
            if check.any():
                with np.errstate(invalid="ignore", over="ignore"):
                    want = np.where(wth[check][:, :3] >= 0.0,
                                    wth[check][:, :3], 0.0) ** WEATHER_GAMMA
                err = np.abs(scn[check][:, :3] - want)
                tol = np.maximum(WEATHER_TOL_ABS, WEATHER_TOL_REL * want)
                wth_convert_seen = True
                wth_convert_max = max(wth_convert_max, float(np.max(err)))
                bad = int((err > tol).any(axis=1).sum())
                wth_convert_bad += bad
                if bad:
                    rep.fail("weather_conversion_mismatch",
                             f"{bad} background pixels where scene differs from "
                             f"pow(weather,2.2) rows {start}..{stop}", target)

        # Display: alpha 255 everywhere; RGB matches the SDR transfer of scene.
        disp = color_u8[start:stop].reshape(-1, 4)
        if int((disp[:, 3] != 255).sum()):
            rep.fail("display_alpha_not_255",
                     f"{int((disp[:, 3] != 255).sum())} display pixels with alpha "
                     f"!= 255 rows {start}..{stop}", target)
        with np.errstate(invalid="ignore", over="ignore"):
            sat = np.clip(np.where(np.isfinite(scn[:, :3]), scn[:, :3], 0.0),
                          0.0, 1.0) ** INV_GAMMA * 255.0
        expected = np.floor(sat + 0.5).astype(np.int32)
        got = disp[:, :3].astype(np.int32)
        diff = np.abs(got - expected).max(axis=1)
        diff[~scn_finite] = 0
        chunk_max = int(diff.max()) if diff.size else 0
        transfer_max = max(transfer_max, chunk_max)
        bad = int((diff > 1).sum())
        transfer_bad += bad
        if bad:
            rep.fail("transfer_mismatch",
                     f"{bad} display pixels beyond 1 code from "
                     f"pow(saturate(scene),1/2.2) rows {start}..{stop}", target)

        # Changed RGB against the input-only control (alpha excluded).
        ctrl = ctrl_u8[start:stop].reshape(-1, 4)
        changed_total += int((((disp[:, :3] != ctrl[:, :3]).any(axis=1))).sum())

    bg_total = pixels - fg_total
    stats.update({
        "pixels": pixels,
        "foreground": fg_total,
        "background": bg_total,
        "depth": {
            "min": _num(depth_min) if depth_min != math.inf else None,
            "max": _num(depth_max) if depth_max != -math.inf else None,
            "foreground_min": _num(depth_fg_min) if depth_fg_min != math.inf else None,
            "foreground_max": _num(depth_fg_max) if depth_fg_max != -math.inf else None,
        },
        "color_changed_rgb_pixels": changed_total,
        "position": {
            "oct_x": {"min": _num(oct_x_min), "max": _num(oct_x_max)},
            "oct_y": {"min": _num(oct_y_min), "max": _num(oct_y_max)},
            "foreground_z": {
                "min": _num(z_fg_min) if z_fg_min != math.inf else None,
                "max": _num(z_fg_max) if z_fg_max != -math.inf else None,
            },
            "packed_structure": struct_totals,
            "normal_unit_max_abs_error": _num(normal_err_max, 9) if normal_err_seen else None,
        },
        "accum": {
            "min": _num(acc_min) if acc_min != math.inf else None,
            "max": _num(acc_max) if acc_max != -math.inf else None,
            "nonzero_pixels": acc_nonzero_total,
        },
        "scene": {"rgb_max": _num(scn_rgb_max)},
        "transfer": {"max_byte_diff": transfer_max, "bad_pixels": transfer_bad},
        "highlight": {
            "foreground": {
                "pixels": fg_total,
                "depth_min": _num(depth_fg_min) if depth_fg_min != math.inf else None,
                "depth_max": _num(depth_fg_max) if depth_fg_max != -math.inf else None,
                "position_z_min": _num(z_fg_min) if z_fg_min != math.inf else None,
                "position_z_max": _num(z_fg_max) if z_fg_max != -math.inf else None,
            },
            "background": {
                "pixels": bg_total,
                "scene_rgb_max": _num(scn_bg_max) if scn_bg_seen else None,
            },
        },
    })
    if weather is not None:
        stats["weather"] = {
            "sky_pixels": bg_total,
            "cloud_changed_rgb_pixels": wth_changed_total,
            "conversion_max_abs_error": _num(wth_convert_max) if wth_convert_seen else None,
            "conversion_bad_pixels": wth_convert_bad,
            "sky_rgb_max": _num(wth_sky_max) if wth_finite_seen else None,
            "weather_rgb_max": _num(wth_rgb_max) if wth_finite_seen else None,
        }
        totals["sky"] += bg_total
        totals["cloud_changed"] += wth_changed_total
        if wth_convert_seen:
            totals["conversion_max"] = max(totals["conversion_max"], wth_convert_max)
            totals["conversion_seen"] = True
        if wth_finite_seen:
            totals["sky_rgb_max"] = max(totals["sky_rgb_max"], wth_sky_max)
            totals["weather_rgb_max"] = max(totals["weather_rgb_max"], wth_rgb_max)
            totals["weather_finite_seen"] = True
    totals["foreground"] += fg_total
    totals["background"] += bg_total
    totals["changed_rgb"] += changed_total
    totals["accum_nonzero"] += acc_nonzero_total
    totals["transfer_max"] = max(totals["transfer_max"], transfer_max)
    stats["complete"] = True


# --------------------------------------------------------------------------- run analysis
def _analyze_view(dump_paths, control_paths, play, view, width, height, pixels,
                  rep, totals, weather=False):
    """Validate one sampled view; returns its stats dict (partial on failure)."""
    target = f"f{play}/{view}"
    stats = {"play": play, "view": view}
    files = {}

    # Receipts: opaque, possibly empty, size-capped, stream-compared.
    for suffix in ("issued", "trees", "rigid", "skin"):
        name = f"{view}.{suffix}"
        dump_entry, dump_problem = _lstat_regular(dump_paths[name])
        control_entry, control_problem = _lstat_regular(control_paths[name])
        if dump_problem is not None or control_problem is not None:
            rep.fail("raw_stat_error",
                     f"{name}: dump {dump_problem or 'ok'}, control "
                     f"{control_problem or 'ok'}", target)
            return stats
        if dump_entry.st_size > RECEIPT_MAX_BYTES:
            rep.fail("receipt_oversize",
                     f"{name}: {dump_entry.st_size} bytes exceeds "
                     f"{RECEIPT_MAX_BYTES}", target)
            return stats
        if control_entry.st_size != dump_entry.st_size:
            rep.fail("receipt_byte_mismatch",
                     f"{name}: control {control_entry.st_size} bytes, dump "
                     f"{dump_entry.st_size} bytes", target)
            return stats
        digest = hashlib.sha256()
        equal = _stream_equal_hash(dump_paths[name], control_paths[name],
                                   dump_entry.st_size, digest, rep, target, name)
        if not equal:
            return stats
        files[name] = {"bytes": dump_entry.st_size, "sha256": digest.hexdigest(),
                       "control_bytes": control_entry.st_size, "identical": True}
    hands_name = "main.hands"
    if view == "main":
        dump_entry, dump_problem = _lstat_regular(dump_paths[hands_name])
        control_entry, control_problem = _lstat_regular(control_paths[hands_name])
        if dump_problem is not None or control_problem is not None:
            rep.fail("raw_stat_error",
                     f"{hands_name}: dump {dump_problem or 'ok'}, control "
                     f"{control_problem or 'ok'}", target)
            return stats
        if dump_entry.st_size > RECEIPT_MAX_BYTES:
            rep.fail("receipt_oversize",
                     f"{hands_name}: {dump_entry.st_size} bytes exceeds "
                     f"{RECEIPT_MAX_BYTES}", target)
            return stats
        if control_entry.st_size != dump_entry.st_size:
            rep.fail("receipt_byte_mismatch",
                     f"{hands_name}: control {control_entry.st_size} bytes, dump "
                     f"{dump_entry.st_size} bytes", target)
            return stats
        digest = hashlib.sha256()
        equal = _stream_equal_hash(dump_paths[hands_name], control_paths[hands_name],
                                   dump_entry.st_size, digest, rep, target, hands_name)
        if not equal:
            return stats
        files[hands_name] = {"bytes": dump_entry.st_size, "sha256": digest.hexdigest(),
                             "control_bytes": control_entry.st_size, "identical": True}

    # Common raw planes: byte-identical except color; exact tight sizes.
    planes = {}
    control_color = None
    for suffix in ("id.raw", "depth.raw", "color.raw"):
        name = f"{view}.{suffix}"
        want = pixels * PLANE_BPP[suffix]
        dump_data = _read_exact(dump_paths[name], name, want, rep, target)
        if dump_data is None:
            return stats
        control_data = _read_exact(control_paths[name], f"control {name}", want,
                                   rep, target)
        if control_data is None:
            return stats
        planes[suffix] = dump_data
        if suffix == "color.raw":
            control_color = control_data
        files[name] = {"bytes": want, "sha256": _sha256_hex(dump_data),
                       "control_bytes": len(control_data),
                       "identical": dump_data == control_data}
        if suffix in ("id.raw", "depth.raw") and dump_data != control_data:
            offset = _common_prefix(dump_data, control_data)
            rep.fail("common_byte_mismatch",
                     f"{name}: first byte difference at offset {offset}", target)
            return stats

    # Deferred-only planes: tight sizes, dump side only.
    for suffix in DEFERRED_SUFFIXES:
        name = f"{view}.{suffix}"
        want = pixels * PLANE_BPP[suffix]
        dump_data = _read_exact(dump_paths[name], name, want, rep, target)
        if dump_data is None:
            return stats
        planes[suffix] = dump_data
        files[name] = {"bytes": want, "sha256": _sha256_hex(dump_data)}

    weather_planes = None
    if weather:
        extra = {}
        for suffix in WEATHER_SUFFIXES:
            name = f"{view}.{suffix}"
            want = pixels * PLANE_BPP[suffix]
            dump_data = _read_exact(dump_paths[name], name, want, rep, target)
            if dump_data is None:
                return stats
            extra[suffix] = dump_data
            files[name] = {"bytes": want, "sha256": _sha256_hex(dump_data)}
        weather_planes = (extra["sky.raw"], extra["weather.raw"])

    stats["files"] = files
    _validate_pixels(play, view, planes, control_color,
                     width, height, pixels, rep, stats, totals,
                     weather=weather_planes)
    return stats


def _stream_equal_hash(dump_path, control_path, size, digest, rep, target, name):
    """Chunked byte compare that also hashes the dump side; True when equal."""
    try:
        first = dump_path.open("rb")
    except OSError as error:
        rep.fail("raw_read_error", f"{name}: {error}", target)
        return False
    try:
        with first:
            try:
                second = control_path.open("rb")
            except OSError as error:
                rep.fail("raw_read_error", f"control {name}: {error}", target)
                return False
            with second:
                offset = 0
                while offset < size:
                    want = min(STREAM_CHUNK, size - offset)
                    left = first.read(want)
                    right = second.read(want)
                    if len(left) != want or len(right) != want:
                        rep.fail("raw_read_error",
                                 f"{name}: short read at offset {offset}", target)
                        return False
                    digest.update(left)
                    if left != right:
                        rep.fail("receipt_byte_mismatch" if name.endswith(
                            ("issued", "trees", "rigid", "skin", "hands"))
                            else "common_byte_mismatch",
                            f"{name}: first byte difference at offset "
                            f"{offset + _common_prefix(left, right)}", target)
                        return False
                    offset += want
    except OSError as error:
        rep.fail("raw_read_error", f"{name}: {error}", target)
        return False
    return True


def analyze(dump_dir, control_dir, frames, pip_frames, size, weather=False):
    """Validate the deferred live root against the input-only control root."""
    width, height = size
    pixels = width * height
    rep = Report()
    dump_root = Path(dump_dir)
    control_root = Path(control_dir)
    dump_children = _list_live_dir(dump_root, rep, None, "dump")
    control_children = _list_live_dir(control_root, rep, None, "control")
    views = []
    totals = {"foreground": 0, "background": 0, "changed_rgb": 0,
              "accum_nonzero": 0, "transfer_max": 0, "sky": 0,
              "cloud_changed": 0, "conversion_max": 0.0,
              "conversion_seen": False, "sky_rgb_max": 0.0,
              "weather_rgb_max": 0.0, "weather_finite_seen": False}
    if dump_children is not None and control_children is not None:
        want_folders = sorted(f"f{play}" for play in frames)
        for what, children in (("dump", dump_children), ("control", control_children)):
            got = sorted(name for name in children
                         if name.startswith("f") and name[1:].isdigit())
            other = sorted(name for name in children
                           if not (name.startswith("f") and name[1:].isdigit()))
            if got != want_folders or other:
                missing = [name for name in want_folders if name not in got]
                extra = [name for name in got if name not in want_folders] + other
                if missing:
                    rep.fail("frame_dir_missing" if what == "dump" else "control_frame_missing",
                             f"{what} root: missing folders {missing}", None)
                if extra:
                    rep.fail("extra_frame" if what == "dump" else "control_extra_frame",
                             f"{what} root: unexpected entries {extra}", None)
        for play in frames:
            views_in_play = ["pip", "main"] if play in pip_frames else ["main"]
            dump_by_view = _folder_views(dump_root, play, views_in_play, True, rep,
                                         weather)
            control_by_view = _folder_views(control_root, play, views_in_play,
                                            False, rep)
            if dump_by_view is None or control_by_view is None:
                for view in views_in_play:
                    views.append({"play": play, "view": view})
                continue
            for view in views_in_play:
                stats = _analyze_view(dump_by_view[view], control_by_view[view],
                                      play, view, width, height, pixels, rep, totals,
                                      weather)
                views.append(stats)
    # Coverage gates run only when every expected view reached pixel
    # validation, so partial totals from a structurally broken run stay quiet.
    expected = sum(2 if play in pip_frames else 1 for play in frames)
    if len(views) == expected and all(view.get("complete") for view in views):
        if totals["changed_rgb"] == 0:
            rep.fail("no_changed_rgb",
                     "no display pixel changed RGB against the input-only control",
                     None)
        if totals["foreground"] == 0:
            rep.fail("no_foreground", "no foreground pixel across the run", None)
        if totals["accum_nonzero"] == 0:
            rep.fail("no_accumulation",
                     "no nonzero accumulation value across the run", None)
        if weather:
            if totals["sky"] == 0:
                rep.fail("no_sky_pixels",
                         "no id==0 sky pixel across the run", None)
            if totals["cloud_changed"] == 0:
                rep.fail("no_cloud_change",
                         "no RGB pixel changed by clouds across the run", None)
            if not totals["weather_finite_seen"] or totals["sky_rgb_max"] <= 0.0:
                rep.fail("no_sky_light",
                         "no nonzero sky RGB across the run", None)
    totals_out = {
        "views": len(views),
        "foreground_pixels": totals["foreground"],
        "background_pixels": totals["background"],
        "changed_rgb_pixels": totals["changed_rgb"],
        "accum_nonzero_pixels": totals["accum_nonzero"],
        "transfer_max_byte_diff": totals["transfer_max"],
    }
    if weather:
        totals_out.update({
            "sky_pixels": totals["sky"],
            "cloud_changed_rgb_pixels": totals["cloud_changed"],
            "conversion_max_abs_error": round(totals["conversion_max"], 9)
            if totals["conversion_seen"] else None,
            "sky_rgb_max": round(totals["sky_rgb_max"], 6)
            if totals["weather_finite_seen"] else None,
            "weather_rgb_max": round(totals["weather_rgb_max"], 6)
            if totals["weather_finite_seen"] else None,
        })
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "limits": ("Shares the id/depth/hands and packed surface-word semantics with "
                   "level_live.py --hands and gbuffer.py; receipts are compared opaquely "
                   "and never parsed, so no draw counts, ordinals or digests are checked; "
                   "lighting rows are not read here, see inputs.py; no per-light or R4 "
                   "parity claims. " + PARITY_NOTE),
        "size": {"width": width, "height": height, "pixels": pixels},
        "frames": list(frames),
        "pip": list(pip_frames),
        "weather": weather,
        "status": "invalid" if rep.failures else "valid",
        "failures": rep.failures,
        "warnings": rep.warnings,
        "views": views,
        "totals": totals_out,
    }


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 deferred-lighting planes: "
                    "one native deferred live root against its input-only control.")
    ap.add_argument("--dump", required=True, help="native deferred live root (f<play> folders)")
    ap.add_argument("--control", required=True, help="native input-only live root of the same run")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251")
    ap.add_argument("--pip", default="",
                    help="comma-separated subset of --frames with pip views (default: none)")
    ap.add_argument("--size", required=True, help="required plane size, e.g. 2560x1440")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    ap.add_argument("--weather", action="store_true", default=False,
                    help="require the two extra deferred-side weather planes per view "
                         "(<view>.sky.raw after the sky draw, <view>.weather.raw "
                         "after the clouds)")
    args = ap.parse_args(argv)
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
        report = analyze(args.dump, args.control, frames, pip_frames, size,
                         args.weather)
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
          f"{len(report['warnings'])} warnings, {len(report['views'])} views)",
          file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())

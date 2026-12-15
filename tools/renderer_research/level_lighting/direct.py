#!/usr/bin/env python3
"""Independent offline CPU regression gate for the N7 M1 direct lighting.

Author: Muse Code (Muse Spark, T3 Code)

Direct-light model after GPT-6.3 Astra (Codex) ``n7_direct71.py``
(``light``/``model``, including the GGX PI cancellation), generalized to the
logged per-view response and sun: the prediction uses the ACTUAL
``LEVELBRDF`` response.xyzw and sun RGB words, never hardcoded constants.

Reads one real engine log plus one native deferred live root (``f<play>``
folders) and replays, per sampled view, the frozen deferred ``PSAccum``
direct term in float64 from the ``LEVELLIGHTDATA`` receipt words: sun plus
local lights through the GGX/Burley BRDF, the flora SSS path and the
point/spot/OmniFace gates. The predicted RGB is compared, unrounded and
without any tolerance tuning, against the ``accum.raw`` plane at the sampled
foreground pixels; the maximum absolute per-channel difference must stay at
or below 0.001.

Sampled views come from ``--frames``/``--pip`` in order (main, then pip for
every pip play). The log must carry their ``LEVELIVE`` rows in exactly that
order, one contiguous ``LEVELLIGHT`` + ``LEVELLIGHTDATA`` receipt per view
(reusing the ``inputs.py`` decoder, validator and FNV-1a64 digest) and
exactly one ``LEVELBRDF`` row per sampled view whose eight words obey
``validateDirect``. The dump must carry the four tight planes per sampled
view at the exact byte sizes. No D3D/DXGI/Vulkan or engine APIs; Python
3.11 standard library + NumPy.

Companion to the ``inputs.py`` (lighting log rows) and ``deferred.py``
(deferred planes) gates: lighting receipts are decoded here but owned by
``inputs.py``, and no per-light R4 or image parity is claimed
(``parity_claimed: false``).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import stat
import sys
from pathlib import Path

import numpy as np

import inputs
from inputs import (
    HEX8_RE,
    MAX_FRAMES,
    MAX_LIGHTS,
    MAX_LINE,
    MAX_WORDS,
    PREFIX_RE,
    U32_MAX,
    InputError,
    Report,
    decode_stream,
    fnv1a64_words,
    parse_data_row,
    parse_light_row,
    parse_view_row,
    validate_stream,
)

TOOL = "level_lighting_direct"
AUTHOR = "Muse Code (Muse Spark, T3 Code)"
CONTRACT = "N7 M1 direct-lighting offline regression contract v1"
ANCESTOR = "214816fd4"
PARITY_NOTE = ("Validates the deferred direct-lighting accumulation against an "
               "independent CPU replay of the logged receipt; it proves no "
               "per-light shadowing, submitted counts or R4 image parity.")
MODEL_CREDIT = ("Direct-light model after GPT-6.3 Astra (Codex) n7_direct71.py, "
                "generalized to the logged LEVELBRDF response/sun.")

MAX_DIM = 16384
MAX_PIXELS = 33554432
DIFF_TOL = 0.001
OVER_TOL = 0.01

VIEWS = ("main", "pip")
PLANE_BPP = {
    "id.raw": 4,
    "position.raw": 8,
    "albedo.raw": 4,
    "accum.raw": 8,
}
BRDF_WORDS = 8
# validateDirect bounds for the active direct record (level_lighting.h).
RESP_X_MAX = 1.0
RESP_Y_MAX = 1.0
RESP_Z_MAX = 10.0
RESP_W_MAX = 1.0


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


def _expected_views(frames, pip_frames):
    # Pip precedes main within a play: the engine commits the scope view
    # first, mirroring deferred.py and the inputs.py pip-pending rule.
    return [(play, view) for play in frames
            for view in (("pip", "main") if play in pip_frames else ("main",))]


def _num(value, digits=6):
    if value is None:
        return None
    number = float(value)
    if not math.isfinite(number):
        return None
    return round(number, digits)


# --------------------------------------------------------------------------- LEVELBRDF rows
def parse_brdf_row(tokens):
    """LEVELBRDF <dev> <main|pip> <8 lowercase hex8 words>."""
    if len(tokens) != 3 + BRDF_WORDS:
        raise inputs.ParseError(
            f"brdf row has {len(tokens)} tokens, expected {3 + BRDF_WORDS}")
    dev = int(tokens[1]) if tokens[1].isdigit() else -1
    if tokens[1] != str(dev) or not 0 <= dev <= U32_MAX:
        raise inputs.ParseError(f"brdf dev {tokens[1]!r} is not a canonical uint32")
    if tokens[2] not in VIEWS:
        raise inputs.ParseError(f"brdf view {tokens[2]!r} is not main|pip")
    words = []
    for i, token in enumerate(tokens[3:]):
        if not HEX8_RE.fullmatch(token):
            raise inputs.ParseError(f"brdf word {i} {token!r} is not lowercase 8-hex")
        words.append(int(token, 16))
    return {"dev": dev, "view": tokens[2], "words": words}


def split_brdf(words):
    """Eight receipt words -> (response[4], sun[4]) float32 values."""
    floats = np.array(words, dtype="<u4").view("<f4").astype(np.float64)
    return floats[:4].copy(), floats[4:8].copy()


def check_direct_words(words):
    """Independent port of the frozen active validateDirect() rules.

    Returns (ok, inactive): sampled views must carry an active record, so
    an all-zero record reports inactive and anything else must satisfy the
    active bounds. Every word must be finite first.
    """
    floats = np.array(words, dtype="<u4").view("<f4").astype(np.float64)
    if not bool(np.isfinite(floats).all()):
        return False, False
    if bool((floats == 0.0).all()):
        return False, True
    resp, sun = floats[:4], floats[4:8]
    if not (0.0 <= resp[0] <= RESP_X_MAX and 0.0 <= resp[1] <= RESP_Y_MAX):
        return False, False
    if not (0.0 <= resp[2] <= RESP_Z_MAX and 0.0 <= resp[3] <= RESP_W_MAX):
        return False, False
    if not (sun[0] >= 0.0 and sun[1] >= 0.0 and sun[2] >= 0.0):
        return False, False
    if not sun[3] == 0.0:
        return False, False
    return True, False


# --------------------------------------------------------------------------- log scan
class Sample:
    """One sampled LEVELIVE view and the direct rows that follow it."""

    def __init__(self, row, lineno):
        self.row = row
        self.lineno = lineno
        self.key = (row["dev"], row["view"])
        self.play = row["play"]
        self.view = row["view"]
        self.light_seen = False
        self.light_ok = False
        self.summary = None
        self.words = []
        self.data_closed = False
        self.overflow = False
        self.count_flagged = False
        self.brdf = None
        self.brdf_lineno = None

    def target(self):
        return f"dev {self.row['dev']} {self.view} (play {self.play})"


def scan_log(path, frames, pip_frames, rep):
    """Parse the log; return the sampled views in log order.

    Every problem goes to `rep`. Grammar of the tracked rows is enforced
    across the whole log; placement, digest, count and BRDF rules apply to
    the sampled views only.
    """
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", None)
        return None
    samples = []
    current = None
    with handle:
        for lineno, raw in enumerate(handle, 1):
            line = raw.rstrip("\r\n")
            match = PREFIX_RE.match(line)
            body = line[match.end():] if match else line
            if not body.startswith(("LEVELIVE", "LEVELLIGHT", "LEVELBRDF")):
                continue
            if len(body) > MAX_LINE:
                rep.fail("line_oversize", f"line {lineno}: {len(body)} characters",
                         f"line {lineno}")
                continue
            tokens = body.split()
            marker = tokens[0]
            where = f"line {lineno}"

            if marker == "LEVELIVE":
                if len(tokens) < 2:
                    rep.fail("line_malformed", f"{where}: bare LEVELIVE", where)
                    continue
                if tokens[1] != "view":
                    continue
                try:
                    row = parse_view_row(tokens)
                except inputs.ParseError as error:
                    rep.fail("line_malformed", f"{where}: {error}", where)
                    continue
                current = Sample(row, lineno)
                if row["play"] in frames:
                    samples.append(current)
                continue

            if marker == "LEVELLIGHT":
                if len(tokens) >= 2 and tokens[1] == "error":
                    rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                    continue
                if current is None:
                    rep.fail("summary_key_mismatch",
                             f"{where}: LEVELLIGHT without a current view", where)
                    continue
                try:
                    row = parse_light_row(tokens)
                except inputs.ParseError as error:
                    rep.fail("line_malformed", f"{where}: {error}", where)
                    current.light_seen = True
                    continue
                if (row["dev"], row["view"]) != current.key:
                    continue
                if current.play not in frames:
                    current.light_seen = True
                    current.light_ok = True
                    current.summary = row
                    continue
                if current.light_seen:
                    rep.fail("light_duplicate",
                             f"{where}: second LEVELLIGHT for {current.target()}",
                             current.target())
                    continue
                current.light_seen = True
                current.light_ok = True
                current.summary = row
                continue

            if marker == "LEVELLIGHTDATA":
                if len(tokens) >= 2 and tokens[1] == "error":
                    rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                    continue
                try:
                    row = parse_data_row(tokens)
                except inputs.ParseError as error:
                    rep.fail("line_malformed", f"{where}: {error}", where)
                    continue
                if current is None:
                    rep.fail("data_key_mismatch",
                             f"{where}: LEVELLIGHTDATA without a current view", where)
                    continue
                if (row["dev"], row["view"]) != current.key:
                    continue
                if current.play not in frames:
                    rep.fail("unexpected_data",
                             f"{where}: LEVELLIGHTDATA on unsampled {current.target()}",
                             current.target())
                    continue
                if not current.light_seen or not current.light_ok:
                    rep.fail("data_before_summary",
                             f"{where}: LEVELLIGHTDATA before a valid LEVELLIGHT for "
                             f"{current.target()}", current.target())
                    current.data_closed = True
                    continue
                if current.data_closed:
                    rep.fail("data_out_of_order",
                             f"{where}: LEVELLIGHTDATA after the chunks were closed for "
                             f"{current.target()}", current.target())
                    continue
                if current.brdf is not None:
                    rep.fail("data_out_of_order",
                             f"{where}: LEVELLIGHTDATA after LEVELBRDF for "
                             f"{current.target()}", current.target())
                    current.data_closed = True
                    continue
                if row["offset"] != len(current.words):
                    rep.fail("data_offset",
                             f"{where}: offset {row['offset']} != expected "
                             f"{len(current.words)} for {current.target()}",
                             current.target())
                    current.data_closed = True
                    continue
                if len(current.words) + len(row["words"]) > MAX_WORDS:
                    rep.fail("data_oversize",
                             f"{where}: more than {MAX_WORDS} receipt words "
                             f"(count limit {MAX_LIGHTS}) for {current.target()}",
                             current.target())
                    current.overflow = True
                    current.data_closed = True
                    continue
                current.words.extend(row["words"])
                if len(current.words) >= 2 and current.words[1] > MAX_LIGHTS \
                        and not current.count_flagged:
                    rep.fail("light_count_exceeds_limit",
                             f"{where}: receipt count {current.words[1]} > {MAX_LIGHTS} "
                             f"for {current.target()}", current.target())
                    current.count_flagged = True
                    current.overflow = True
                    current.data_closed = True
                continue

            if marker == "LEVELBRDF":
                if len(tokens) >= 2 and tokens[1] == "error":
                    rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                    continue
                try:
                    row = parse_brdf_row(tokens)
                except inputs.ParseError as error:
                    rep.fail("line_malformed", f"{where}: {error}", where)
                    continue
                if current is None:
                    rep.fail("brdf_key_mismatch",
                             f"{where}: LEVELBRDF without a current view", where)
                    continue
                if (row["dev"], row["view"]) != current.key:
                    continue
                if current.play not in frames:
                    rep.fail("unexpected_brdf",
                             f"{where}: LEVELBRDF on unsampled {current.target()}",
                             current.target())
                    continue
                if current.brdf is not None:
                    rep.fail("brdf_duplicate",
                             f"{where}: second LEVELBRDF for {current.target()}",
                             current.target())
                    continue
                if not current.light_seen or not current.light_ok or current.data_closed:
                    rep.fail("brdf_out_of_order",
                             f"{where}: LEVELBRDF before a complete receipt for "
                             f"{current.target()}", current.target())
                    continue
                current.brdf = row
                current.brdf_lineno = lineno
                continue
    return samples


def check_samples(samples, frames, pip_frames, rep):
    """Enforce the exact ordered sampled sequence plus receipt/BRDF rules."""
    expected = _expected_views(frames, pip_frames)
    actual = [(sample.play, sample.view) for sample in samples]
    if actual != expected:
        rep.fail("sampled_order",
                 f"sampled views {[f'f{p}/{v}' for p, v in actual]} != expected "
                 f"{[f'f{p}/{v}' for p, v in expected]}", None)
        return False
    ok = True
    for sample in samples:
        target = sample.target()
        if not sample.light_seen or not sample.light_ok:
            rep.fail("missing_light", f"no LEVELLIGHT for {target}", target)
            ok = False
            continue
        if len(sample.words) < 2:
            rep.fail("missing_data", f"no LEVELLIGHTDATA words for {target}", target)
            ok = False
            continue
        count = sample.words[1]
        want = 58 + 16 * count
        if len(sample.words) != want:
            rep.fail("missing_data",
                     f"{len(sample.words)} receipt words != 58 + 16 * {count} "
                     f"for {target}", target)
            ok = False
            continue
        digest = f"{fnv1a64_words(sample.words):016x}"
        if digest != sample.summary["digest"]:
            rep.fail("digest_mismatch",
                     f"FNV-1a64 {digest} != summary {sample.summary['digest']} "
                     f"for {target}", target)
            ok = False
        stream = decode_stream(sample.words)
        groups = {"point": 0, "spot": 0, "shadowed": 0}
        for light in stream["lights"]:
            group = 0 if light["shadow"] == 1 else (1 if light["kind"] == 1 else 2)
            groups[("shadowed", "point", "spot")[group]] += 1
        if (sample.summary["point"], sample.summary["spot"],
                sample.summary["shadowed"]) != (groups["point"], groups["spot"],
                                               groups["shadowed"]):
            rep.fail("light_count_mismatch",
                     f"summary point/spot/shadowed {(sample.summary['point'], sample.summary['spot'], sample.summary['shadowed'])} "
                     f"!= decoded {(groups['point'], groups['spot'], groups['shadowed'])} "
                     f"for {target}", target)
            ok = False
        for code, detail in validate_stream(stream):
            rep.fail("receipt_invalid", f"{code}: {detail} for {target}", target)
            ok = False
        if sample.brdf is None:
            rep.fail("brdf_missing", f"no LEVELBRDF for {target}", target)
            ok = False
            continue
        valid, inactive = check_direct_words(sample.brdf["words"])
        if inactive:
            rep.fail("direct_inactive",
                     f"LEVELBRDF carries an inactive all-zero record for {target}, "
                     f"sampled views must be active", target)
            ok = False
        elif not valid:
            rep.fail("direct_invalid",
                     f"LEVELBRDF words fail validateDirect for {target}", target)
            ok = False
    return ok


# --------------------------------------------------------------------------- direct-light model
# Float64 port of the deferred PSAccum direct term after GPT-6.3 Astra
# (Codex) n7_direct71.py (light/model, GGX PI cancellation intact), with the
# logged response/sub-surface scales and sun wired in: response[0] replaces
# the hardcoded specular grey factor, response[1] the raw-RGB tint lerp,
# response[2] the flora SSS scale and response[3] its unscaled-sun lerp, and
# the LEVELBRDF sun RGB feeds the flora weather term.
def _vlength(x):
    return np.sqrt((x * x).sum(-1))


def _vunit(x):
    return x / np.maximum(_vlength(x)[..., None], 1e-6)


def _vdot(a, b):
    return (a * b).sum(-1)


def _vsat(x):
    return np.clip(x, 0.0, 1.0)


def _vface(d):
    axis = np.abs(d).argmax(-1)
    sign = np.take_along_axis(d, np.asarray(axis)[..., None], -1)[..., 0] < 0
    return axis * 2 + sign


def _shade(N, V, L, rgba, mat, color, sunu, resp, local):
    """One-light direct BRDF, float64. Shapes mirror the reference port."""
    align = (np.abs(mat - 0.15) <= 0.05) & local
    flora = np.abs(mat - 0.15) <= 0.04
    nrm = np.where(align, L, N)
    mat = np.where(np.abs(mat - 0.95) <= 0.04, 0.0, mat)
    g = rgba[:, 3:4] * np.where(align, 0.30, 1.0)
    threshold = 0.125 ** np.exp2(np.maximum(0.0, mat - 0.125))
    metal = (mat > 0.751) * _vsat((g / threshold - 0.1) / 1.8)
    lum = rgba[:, :3] @ np.array([[0.2125], [0.7154], [0.0721]])
    a = rgba[:, :3]
    gain = (0.5 - lum) * 0.2
    a = a + gain * np.where(gain > 0, np.sqrt(a) - a, a * (1 - a))
    linear = lambda c: np.maximum(c, 0.0) ** 2.2
    # Metal tint luminance is recomputed AFTER the albedo boost, matching
    # n7_direct71 lum(a) on the boosted albedo and N7PbrAlbedo.
    boosted_lum = a @ np.array([[0.2125], [0.7154], [0.0721]])
    diffuse = linear(a) * (1 - metal) + linear(2 * a - a * a - (boosted_lum + a) * 0.5) * metal
    f0 = ((1 - metal) * 0.01 * np.exp2(2 * (_vsat(mat * 1.425) + np.sqrt(g) - 1))
          + metal * linear(a))
    f0 = np.where(flora, rgba[:, 1:2] * 0.05, f0)
    rough = (1 - 0.5 * g ** (1 - metal * 0.25)) ** (1 / max(0.001, 1 - color[3]))
    H = _vunit(V + L)
    nl = _vsat(_vdot(nrm, L))[:, None]
    nh = _vsat(_vdot(nrm, H))[:, None]
    vh = _vsat(_vdot(V, H))[:, None]
    ndv_raw = _vdot(nrm, V)[:, None]
    nv = np.maximum(1e-5, ndv_raw)
    rim = 2 * vh * vh * rough - 0.5
    burley = (1 + rim * (1 - nl) ** 5) * (1 + rim * (1 - nv) ** 5)
    a2 = rough ** 2
    a4 = a2 ** 2
    # Shader GGX guard with the PI factor cancelled: the HLSL divides by
    # max(PI * denom^2, PI * 1e-12) and the Lit_BRDF finish multiplies PI
    # back, leaving max(denom^2, 1e-12) here.
    dist = a4 / np.maximum((1 - nh ** 2 + nh ** 2 * a4) ** 2, 1e-12)
    vis = 0.5 / np.maximum(2 * nl * nv * (1 - a2) + (nl + nv) * a2, 1e-20)
    # Horizon uses the raw dot(N, V) like the shader, not the floored nv.
    spec = dist * vis * (f0 + (_vsat(50 * f0) - f0) * (1 - vh) ** 5) * _vsat(2 * ndv_raw) ** 2
    grey = float(_vsat(color[:3]).mean())
    spec = spec * (1 - grey * (1 - resp[0]))
    spec = spec * (1 - resp[1] + resp[1] * color[:3])
    sss = resp[2] * (1 + (sunu - 1) * resp[3])
    foliage = flora * sss * _vsat(_vdot(V, -(L + nrm)))[:, None] * diffuse
    return ((diffuse * burley + spec) * nl ** 2 + foliage) * linear(color[:3])


def _predict(x, y, gb, alb, words, resp, sunu, width, height,
             light_scale=None):
    """Replay the sun plus local direct terms at sampled pixels (float64).

    light_scale is None or a callable (light_index, pixel_inds) -> scale.
    It runs inside the existing active-light loop and multiplies the actual
    per-light contribution (BRDF term times the distance attenuation); with
    None the unshadowed math below is untouched bit for bit.
    """
    words = np.asarray(words, dtype="<u4")
    floats = words.view("<f4").astype(np.float64)
    view = floats[2:18].reshape(4, 4)[:3, :3]
    proj = floats[18:34].reshape(4, 4)
    code = gb[:, 3:4].astype("<f4").view("<u4")
    mat = (((code >> 21) & 15) + ((code >> 31) << 4)) * 4 / 93
    xy = gb[:, :2] * 2 - 1
    nz = 1 - np.abs(xy).sum(1)
    N = _vunit(np.column_stack((xy + np.minimum(nz, 0)[:, None]
                                * np.where(xy < 0, -1.0, 1.0), nz)))
    z = gb[:, 2]
    ndc = np.stack(((x + 0.5) / (width / 2) - 1, 1 - (y + 0.5) / (height / 2)), 1)
    P = np.column_stack(((ndc * z[:, None] - z[:, None] * proj[2, :2] - proj[3, :2])
                         / proj.diagonal()[:2], z))
    offset = P + 0.015 * N
    sun = _shade(N, _vunit(-offset), _vunit(-floats[46:49]), alb, mat,
                 floats[42:46], sunu, resp, False) * float(words[57])
    local = np.zeros_like(sun)
    lights = floats[58:].reshape(-1, 16)
    kinds = words[58:].reshape(-1, 16)[:, 12]
    for i, light in enumerate(lights):
        kind = int(kinds[i])
        a = P if kind == 1 else offset
        near = np.flatnonzero(np.abs(a[:, 2] - light[2]) < light[14])
        if not len(near):
            continue
        d = a[near] - light[:3]
        r2 = np.maximum(_vdot(d, d), 0.1)
        active = (r2 * light[3] < 1) & (_vdot(d, d) >= 1e-12)
        L = -_vunit(d)
        if kind == 2:
            active &= _vdot(-L, light[4:7]) >= light[7]
        if kind == 3:
            active &= _vface(d @ view.T) == _vface(light[4:7] @ view.T)
        inds = near[active]
        if len(inds):
            contrib = _shade(N[inds], _vunit(-a[inds]), L[active], alb[inds],
                             mat[inds], light[8:12], sunu, resp, True) \
                * (1 - r2[active] * light[3])[:, None] ** 2.2
            if light_scale is not None:
                scale = np.asarray(light_scale(i, inds), dtype=np.float64)
                contrib = contrib * scale
            local[inds] += contrib
    return sun, local


# --------------------------------------------------------------------------- dump access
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


def _read_exact(path, name, want_bytes, rep, target):
    """Stat-cap then read one tight plane file of known size."""
    entry, problem = _lstat_regular(path)
    if problem is not None:
        rep.fail("symlink_raw" if problem == "symlink" else "raw_stat_error",
                 f"{name}: {problem}", target)
        return None
    if entry.st_size != want_bytes:
        rep.fail("raw_size_mismatch",
                 f"{name}: {entry.st_size} bytes on disk, expected {want_bytes}",
                 target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("raw_read_error", f"{name}: {error}", target)
        return None
    if len(data) != entry.st_size:
        rep.fail("raw_read_error",
                 f"{name}: read {len(data)} bytes, stat said {entry.st_size}",
                 target)
        return None
    return data


def _load_view_planes(root, play, view, pixels, rep):
    """Read the four tight planes of one sampled view; None on failure."""
    target = f"f{play}/{view}"
    folder = root / f"f{play}"
    try:
        entry = os.lstat(folder)
    except OSError as error:
        rep.fail("frame_dir_missing", f"{target}: {error}", target)
        return None
    if stat.S_ISLNK(entry.st_mode):
        rep.fail("frame_dir_missing", f"{target}: symlinked frame directory", target)
        return None
    if not stat.S_ISDIR(entry.st_mode):
        rep.fail("frame_dir_missing", f"{target}: not a directory", target)
        return None
    planes = {}
    for suffix, bpp in PLANE_BPP.items():
        name = f"{view}.{suffix}"
        path = _safe_child(folder, name, rep, target)
        if path is None:
            return None
        data = _read_exact(path, f"f{play}/{name}", pixels * bpp, rep, target)
        if data is None:
            return None
        planes[suffix] = data
    return planes


def _analyze_view(sample, planes, width, height, pixels, rep):
    """Compare the replayed direct term against accum at sampled pixels."""
    play, view = sample.play, sample.view
    target = f"f{play}/{view}"
    resp, sunu = split_brdf(sample.brdf["words"])
    ids = np.frombuffer(planes["id.raw"], dtype="<u4").reshape(pixels)
    fg = np.flatnonzero(ids)
    idx = np.unique(np.concatenate([fg[::67],
                                    np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))
    y, x = np.divmod(idx, width)
    pos_full = np.frombuffer(planes["position.raw"], dtype="<f2").reshape(pixels, 4)
    acc_full = np.frombuffer(planes["accum.raw"], dtype="<f2").reshape(pixels, 4)
    if not bool(np.isfinite(acc_full).all()):
        rep.fail("nonfinite_accum", "non-finite accum half values", target)
        return {"play": play, "view": view, "complete": False}
    if bool((acc_full[:, 3] != 0.0).any()):
        rep.fail("accum_alpha_nonzero",
                 f"{int((acc_full[:, 3] != 0.0).sum())} accum pixels with nonzero alpha",
                 target)
        return {"play": play, "view": view, "complete": False}
    if not bool(np.isfinite(pos_full).all()):
        rep.fail("nonfinite_position", "non-finite position half values", target)
        return {"play": play, "view": view, "complete": False}
    gb = pos_full[idx].astype(np.float64)
    alb = (np.frombuffer(planes["albedo.raw"], dtype=np.uint8)
           .reshape(pixels, 4)[idx].astype(np.float64) / 255.0)
    acc = acc_full[idx].astype(np.float64)
    with np.errstate(over="ignore", invalid="ignore", divide="ignore"):
        sun, local = _predict(x.astype(np.float64), y.astype(np.float64), gb, alb,
                              sample.words, resp, sunu[:3].copy(), width, height)
    pred = sun + local
    if not bool(np.isfinite(pred).all()):
        rep.fail("nonfinite_predicted",
                 f"{int((~np.isfinite(pred)).sum())} non-finite replayed components; "
                 "the receipt overflows the float64 reference", target)
        return {"play": play, "view": view, "complete": False}
    actual = acc[:, :3]
    diff = np.abs(pred - actual).max(1)
    over001 = diff > DIFF_TOL
    over01 = diff > OVER_TOL
    entry = {
        "play": play,
        "view": view,
        "dev": sample.row["dev"],
        "bytes": {name: len(planes[name]) for name in PLANE_BPP},
        "samples": int(len(idx)),
        "foreground": int((ids[idx] != 0).sum()),
        "over_001": int(over001.sum()),
        "over_01": int(over01.sum()),
        "max_abs": _num(float(diff.max())) if len(diff) else 0.0,
        "first_failure": None,
        "complete": True,
    }
    if bool(over001.any()):
        first = int(np.flatnonzero(over001)[0])
        entry["first_failure"] = {
            "flat": int(idx[first]),
            "x": int(x[first]),
            "y": int(y[first]),
            "diff": _num(float(diff[first])),
            "actual": [_num(v) for v in actual[first]],
            "predicted": [_num(v) for v in pred[first]],
        }
        rep.fail("direct_mismatch",
                 f"{entry['over_001']} of {entry['samples']} samples above {DIFF_TOL} "
                 f"(max {entry['max_abs']}), first at "
                 f"({entry['first_failure']['x']}, {entry['first_failure']['y']})",
                 target)
    return entry


# --------------------------------------------------------------------------- report
def analyze(log_path, dump_dir, frames, pip_frames, size):
    """Validate one log plus one live root; return the strict JSON report."""
    width, height = size
    pixels = width * height
    rep = Report()
    views = []
    totals = {"positions": 0, "foreground": 0, "over_001": 0, "over_01": 0,
              "max_abs": 0.0}
    dump_root = Path(dump_dir)
    try:
        entry = os.lstat(dump_root)
    except OSError as error:
        rep.fail("dir_missing", f"dump root {dump_root}: {error}", None)
        entry = None
    if entry is not None:
        if stat.S_ISLNK(entry.st_mode):
            rep.fail("dir_missing", f"dump root {dump_root} is a symlink", None)
        elif not stat.S_ISDIR(entry.st_mode):
            rep.fail("dir_not_regular", f"dump root {dump_root} is not a directory", None)
        else:
            try:
                children = sorted(child.name for child in dump_root.iterdir())
            except OSError as error:
                rep.fail("dir_missing", f"dump root {dump_root}: {error}", None)
                children = None
            if children is not None:
                want = sorted(f"f{play}" for play in frames)
                got = sorted(name for name in children
                             if name.startswith("f") and name[1:].isdigit())
                other = sorted(name for name in children
                               if not (name.startswith("f") and name[1:].isdigit()))
                missing = [name for name in want if name not in got]
                extra = [name for name in got if name not in want] + other
                if missing:
                    rep.fail("frame_dir_missing",
                             f"dump root: missing folders {missing}", None)
                if extra:
                    rep.fail("extra_frame",
                             f"dump root: unexpected entries {extra}", None)
    samples = scan_log(log_path, frames, pip_frames, rep)
    log_ok = False
    if samples is not None:
        log_ok = check_samples(samples, frames, pip_frames, rep)
    if samples is not None and log_ok and not rep.failures:
        for sample in samples:
            if sample.row["width"] != width or sample.row["height"] != height:
                rep.fail("view_size_mismatch",
                         f"{sample.target()}: LEVELIVE {sample.row['width']}x"
                         f"{sample.row['height']} != --size {width}x{height}",
                         sample.target())
                views.append({"play": sample.play, "view": sample.view,
                              "complete": False})
                continue
            planes = _load_view_planes(dump_root, sample.play, sample.view,
                                       pixels, rep)
            if planes is None:
                views.append({"play": sample.play, "view": sample.view,
                              "complete": False})
                continue
            entry_out = _analyze_view(sample, planes, width, height, pixels, rep)
            views.append(entry_out)
            if entry_out.get("complete"):
                totals["positions"] += entry_out["samples"]
                totals["foreground"] += entry_out["foreground"]
                totals["over_001"] += entry_out["over_001"]
                totals["over_01"] += entry_out["over_01"]
                if entry_out["max_abs"] is not None:
                    totals["max_abs"] = max(totals["max_abs"], entry_out["max_abs"])
    complete_views = [view for view in views if view.get("complete")]
    if samples is not None and log_ok and len(complete_views) == len(samples) and samples:
        if totals["foreground"] == 0:
            rep.fail("no_foreground", "no foreground pixel across the run", None)
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "model": MODEL_CREDIT,
        "limits": ("Replays only the direct-lighting accumulation from the logged "
                   "receipt and LEVELBRDF response/sun; ambient, fog resolve, "
                   "display transfer and receipts of other gates are out of scope. "
                   "Matching accumulation proves no per-light shadowing, "
                   "submitted counts or R4 image parity. " + PARITY_NOTE),
        "size": {"width": width, "height": height, "pixels": pixels},
        "frames": list(frames),
        "pip": list(pip_frames),
        "log": str(log_path),
        "dump": str(dump_dir),
        "status": "invalid" if rep.failures else "valid",
        "failures": rep.failures,
        "warnings": rep.warnings,
        "views": views,
        "totals": {
            "views": len(complete_views),
            "positions": totals["positions"],
            "foreground_pixels": totals["foreground"],
            "over_001": totals["over_001"],
            "over_01": totals["over_01"],
            "max_abs_diff": _num(totals["max_abs"]),
        },
    }


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU replay of the N7 M1 deferred direct lighting: "
                    "one engine log plus one native deferred live root.")
    ap.add_argument("--log", required=True, help="engine log with the direct rows")
    ap.add_argument("--dump", required=True, help="native deferred live root (f<play> folders)")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251")
    ap.add_argument("--pip", default="",
                    help="comma-separated subset of --frames with pip views (default: none)")
    ap.add_argument("--size", required=True, help="required plane size, e.g. 2560x1440")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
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
        report = analyze(args.log, args.dump, frames, pip_frames, size)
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


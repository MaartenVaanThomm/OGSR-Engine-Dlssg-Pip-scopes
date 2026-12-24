#!/usr/bin/env python3
"""CPU replay of the N7 M4 local-light receiver profile (opt-in).

Author: Muse Code (Muse Spark, T3 Code)

Parses the sampled-only ``LEVELLOCAL`` / ``LEVELLOCALVOL`` / ``LEVELLOCALMAT``
rows (see the ``N7 M4 local lights (D)`` block in
``ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h``), joins them to the
lighting receipts in sample order, loads the published per-volume depth tiles
(``<view>.local<ordinal>.raw``) and the shared projected-cookie file
(``<view>.cookie``, plus the optional second image ``<view>.cookie2`` whose
volumes the LEVELLOCAL cookie2 mask selects), requires the ``<view>.local``
companion draw receipt
(presence only; the coordinator checks the binary separately), and replays
the deferred ``PSAccum`` local shadow +
projected cookie block from ``ogsr_engine/Include/level_deferred_shader.h``
(``localDepth`` ``SampleCmpLevelZero`` through the tile remap and the
spot-only mip-0 cookie fetch, both linearized with ``pow(max(c, 0), 2.2)``).

The per-light scale (``vis**2.2 * cookie.rgb**2.2``, white for OmniFace, zero
for an empty graph or a bad projection) is applied through the optional
``light_scale`` callback of ``direct._predict`` inside its existing
active-light loop, so the unshadowed math is preserved exactly. No D3D/DXGI/
Vulkan or engine APIs; Python 3.11 standard library + NumPy.
"""
from __future__ import annotations

import math
import struct

import numpy as np

import direct
from inputs import (
    HEX8_RE,
    PREFIX_RE,
    U32_MAX,
    Report,
    decode_stream,
    u32_to_f32,
)

TOOL = "level_lighting_local_visibility"
AUTHOR = "Muse Code (Muse Spark, T3 Code)"

# Geometry bounds from ogsr_engine/Include/level_local.h.
MIN_EDGE = 1024
MAX_EDGE = 1536
ARRAY_EDGE = 1536
MAX_VOLUMES = 80
MAX_LEVELS = 15
MAX_DIM = 16384
MAX_IMAGE_BYTES = 128 << 20
D24_MAX = 16777215
CLEAR_WORD = 0x00FFFFFF
JITTER = (0.1235962, 0.14588318)
NORMAL_OFFSET = 0.015
COOKIE_STRUCT = struct.Struct("<4IQ")
COOKIE_HEADER_BYTES = COOKIE_STRUCT.size
# Own Format numbering of ogsr_engine/Include/level_texture.h, restricted to
# the six UNORM contract formats of the model image cache.
COOKIE_FORMATS = {0: "BC1", 2: "BC2", 4: "BC3", 14: "RGBA8", 16: "BGRA8",
                  18: "BGRX8"}
FNV_BASIS = 14695981039346656037
FNV_PRIME = 1099511628211
VIEWS = ("main", "pip")


# --------------------------------------------------------------------------- row parsing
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


def _hex16_token(token):
    if len(token) != 16 or any(c not in "0123456789abcdef" for c in token):
        raise ValueError(f"{token!r} is not lowercase 16-hex")
    return token


def _float_words(tokens, what):
    words = []
    for token in tokens:
        value = u32_to_f32(int(token, 16))
        if not math.isfinite(value):
            raise ValueError(f"non-finite matrix word {token}")
        words.append(token)
    return words


def parse_local_row(tokens):
    """LEVELLOCAL dev play view nvol cookie16 [cookie2_16 mask16] (6 or 8
    fields). The 8-token form is the two-cookie view only: the second
    projected-cookie hash then the cookie2 mask as lowercase hex16."""
    if len(tokens) not in (6, 8, 9):
        raise ValueError(f"LEVELLOCAL needs 6, 8 or 9 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    nvol = _u32_token(tokens[4], "volume count")
    cookie = _hex16_token(tokens[5])
    if len(tokens) == 6:
        return {"dev": dev, "play": play, "view": view, "nvol": nvol,
                "cookie": cookie, "cookie2": None, "cookie2Mask": 0}
    cookie2 = _hex16_token(tokens[6])
    mask = _hex16_token(tokens[7])
    high = 0
    if len(tokens) == 9:  # bits 64 and up, written only when set
        high = int(_hex16_token(tokens[8]), 16)
        if high == 0:
            raise ValueError("LEVELLOCAL high mask word must be nonzero")
    return {"dev": dev, "play": play, "view": view, "nvol": nvol,
            "cookie": cookie, "cookie2": cookie2,
            "cookie2Mask": int(mask, 16) | (high << 64)}


def parse_vol_row(tokens):
    """LEVELLOCALVOL dev play view ordinal edge statics treeBatches
    treeInstances models + 16 hex words (26 fields)."""
    if len(tokens) != 26:
        raise ValueError(f"LEVELLOCALVOL needs 26 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    ordinal = _u32_token(tokens[4], "ordinal")
    edge = _u32_token(tokens[5], "edge")
    counts = [_u32_token(token, "count") for token in tokens[6:10]]
    words = _float_words(tokens[10:26], "transform")
    return {"dev": dev, "play": play, "view": view, "ordinal": ordinal,
            "edge": edge, "counts": counts, "words": words}


def parse_mat_row(tokens):
    """LEVELLOCALMAT dev play view ordinal shadow|lmap + 16 hex words
    (22 fields)."""
    if len(tokens) != 22:
        raise ValueError(f"LEVELLOCALMAT needs 22 fields, got {len(tokens)}")
    dev = _u32_token(tokens[1], "dev")
    play = _u32_token(tokens[2], "play")
    view = tokens[3]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    ordinal = _u32_token(tokens[4], "ordinal")
    which = tokens[5]
    if which not in ("shadow", "lmap"):
        raise ValueError(f"bad matrix kind {which!r}")
    words = _float_words(tokens[6:22], "matrix")
    return {"dev": dev, "play": play, "view": view, "ordinal": ordinal,
            "which": which, "words": words}


def _log_body(line):
    match = PREFIX_RE.match(line)
    return line[match.end():] if match else line


def collect_local_rows(text, rep):
    """Split the log text into LEVELLOCAL / VOL / MAT rows; malformed rows
    fail closed and are skipped."""
    local_rows, vol_rows, mat_rows = [], [], []
    for line in text.splitlines():
        body = _log_body(line)
        tokens = body.split()
        if not tokens:
            continue
        marker = tokens[0]
        if marker not in ("LEVELLOCAL", "LEVELLOCALVOL", "LEVELLOCALMAT"):
            continue
        try:
            if marker == "LEVELLOCAL":
                row = parse_local_row(tokens)
            elif marker == "LEVELLOCALVOL":
                row = parse_vol_row(tokens)
            else:
                row = parse_mat_row(tokens)
        except ValueError as error:
            rep.fail("local_malformed", f"{body[:80]}: {error}")
            continue
        if marker == "LEVELLOCAL":
            local_rows.append(row)
        elif marker == "LEVELLOCALVOL":
            vol_rows.append(row)
        else:
            mat_rows.append(row)
    return local_rows, vol_rows, mat_rows


# --------------------------------------------------------------------------- row join
def _matrix_from_words(words):
    return np.array([u32_to_f32(int(t, 16)) for t in words],
                    dtype=np.float64).reshape(4, 4)


def _light_prefix(words):
    """Leading shadow==1 run of the receipt; every shadow flag must be 0/1
    and no shadowed light may hide past an unshadowed one."""
    lights = decode_stream(words)["lights"]
    for light in lights:
        if light["shadow"] not in (0, 1):
            return None, "shadow flag not 0/1"
    prefix = 0
    while prefix < len(lights) and lights[prefix]["shadow"] == 1:
        prefix += 1
    for light in lights[prefix:]:
        if light["shadow"] == 1:
            return None, "shadow flag past the leading prefix"
    return lights[:prefix], None


def check_local_rows(rep, local_rows, vol_rows, mat_rows, samples):
    """Join the local rows to the samples in order.

    Returns {(play, view): {"nvol", "cookie", "volumes": [...]}} with one
    entry per sampled view, or None when a failure was reported. Every
    sampled view (including 0-volume views) needs its rows; rows on
    unsampled views fail.
    """
    by_sample = {}
    for row in local_rows:
        by_sample.setdefault((row["play"], row["view"]), []).append(("local", row))
    for row in vol_rows:
        by_sample.setdefault((row["play"], row["view"]), []).append(("vol", row))
    for row in mat_rows:
        by_sample.setdefault((row["play"], row["view"]), []).append(("mat", row))
    expected = {(s.play, s.view) for s in samples}
    for key in by_sample:
        if key not in expected:
            rep.fail("local_unexpected",
                     f"local rows on unsampled f{key[0]}/{key[1]}", None)
    result = {}
    ok = True
    for sample in samples:
        key = (sample.play, sample.view)
        target = f"f{sample.play}/{sample.view}"
        rows = [kind for kind, _ in by_sample.get(key, [])]
        want_local = [r for k, r in by_sample.get(key, []) if k == "local"]
        if len(want_local) != 1:
            rep.fail("local_missing" if not want_local else "local_count",
                     f"{target}: {len(want_local)} LEVELLOCAL rows, want 1",
                     target)
            ok = False
            continue
        head = want_local[0]
        if head["dev"] != sample.row["dev"]:
            rep.fail("local_dev_mismatch",
                     f"{target}: dev {head['dev']} != {sample.row['dev']}",
                     target)
            ok = False
            continue
        nvol = head["nvol"]
        if nvol > MAX_VOLUMES:
            rep.fail("local_edge",
                     f"{target}: {nvol} volumes exceed {MAX_VOLUMES}", target)
            ok = False
            continue
        prefix, problem = _light_prefix(sample.words)
        if problem is not None:
            rep.fail("local_prefix", f"{target}: {problem}", target)
            ok = False
            continue
        if nvol != len(prefix):
            rep.fail("local_prefix",
                     f"{target}: {nvol} local rows != {len(prefix)} shadowed "
                     "prefix lights", target)
            ok = False
            continue
        bad_kind = [l["kind"] for l in prefix if l["kind"] not in (2, 3)]
        if bad_kind:
            rep.fail("local_prefix",
                     f"{target}: shadowed prefix holds kinds {bad_kind}, "
                     "want Spot(2)/OmniFace(3) only", target)
            ok = False
            continue
        vols = [r for k, r in by_sample.get(key, []) if k == "vol"]
        mats = [r for k, r in by_sample.get(key, []) if k == "mat"]
        if len(vols) != nvol or len(mats) != 2 * nvol:
            rep.fail("local_count",
                     f"{target}: {len(vols)} VOL and {len(mats)} MAT rows, "
                     f"want {nvol} and {2 * nvol}", target)
            ok = False
            continue
        volumes = []
        good = True
        for i in range(nvol):
            vol = vols[i]
            first, second = mats[2 * i], mats[2 * i + 1]
            if vol["ordinal"] != i or vol["dev"] != sample.row["dev"]:
                rep.fail("local_order",
                         f"{target}: VOL {i} has ordinal {vol['ordinal']} "
                         f"dev {vol['dev']}", target)
                good = False
                break
            if not (MIN_EDGE <= vol["edge"] <= MAX_EDGE):
                rep.fail("local_edge",
                         f"{target}: volume {i} edge {vol['edge']} outside "
                         f"{MIN_EDGE}..{MAX_EDGE}", target)
                good = False
                break
            if (first["ordinal"], first["which"]) != (i, "shadow") or \
                    (second["ordinal"], second["which"]) != (i, "lmap") or \
                    first["dev"] != sample.row["dev"] or \
                    second["dev"] != sample.row["dev"]:
                rep.fail("local_order",
                         f"{target}: volume {i} MAT rows are not "
                         "shadow-then-lmap of the same dev", target)
                good = False
                break
            volumes.append({
                "ordinal": i,
                "edge": vol["edge"],
                "counts": vol["counts"],
                "transform": _matrix_from_words(vol["words"]),
                "shadow": _matrix_from_words(first["words"]),
                "lmap": _matrix_from_words(second["words"]),
            })
        if not good:
            ok = False
            continue
        cookie = None if head["cookie"] == "0" * 16 else head["cookie"]
        cookie2 = head.get("cookie2")
        mask = head.get("cookie2Mask", 0) or 0
        any_spot = any(l["kind"] == 2 for l in prefix)
        if any_spot and cookie is None:
            rep.fail("local_cookie_missing",
                     f"{target}: shadowed Spot needs a cookie hash", target)
            ok = False
            continue
        if not any_spot and (cookie is not None or cookie2 is not None):
            rep.fail("local_cookie_unexpected",
                     f"{target}: OmniFace-only prefix must carry zero "
                     "cookie hashes", target)
            ok = False
            continue
        if cookie2 is not None:
            if cookie2 == "0" * 16:
                rep.fail("local_cookie2_missing",
                         f"{target}: two-cookie view needs a nonzero "
                         "cookie2 hash", target)
                ok = False
                continue
            if cookie2 == cookie:
                rep.fail("local_cookie_duplicate",
                         f"{target}: cookie2 hash duplicates the cookie "
                         "hash", target)
                ok = False
                continue
            if mask == 0:
                rep.fail("local_mask",
                         f"{target}: two-cookie view needs a nonzero "
                         "cookie2 mask", target)
                ok = False
                continue
            first_spot = next(i for i, light in enumerate(prefix)
                              if light["kind"] == 2)
            bad = None
            for i in range(mask.bit_length()):
                if (mask >> i) & 1:
                    if i >= nvol:
                        bad = (f"mask bit {i} is out of range "
                               f"({nvol} volumes)")
                        break
                    if prefix[i]["kind"] != 2:
                        bad = f"mask bit {i} is on an OmniFace volume"
                        break
                    if i == first_spot:
                        bad = f"mask bit {i} is on the first Spot"
                        break
            if bad is not None:
                rep.fail("local_mask", f"{target}: {bad}", target)
                ok = False
                continue
        result[key] = {"nvol": nvol, "cookie": cookie, "cookie2": cookie2,
                       "cookie2Mask": mask, "volumes": volumes}
    return result if ok else None


# --------------------------------------------------------------------------- dump loading
def load_local_depth(rep, dump, play, view, ordinal, edge):
    """Read one tight <view>.local<ordinal>.raw tile (edge^2 uint32 LE).

    The upper byte of every word must be zero (stencil); the tile is held
    only while its visibility column is computed.
    """
    from pathlib import Path
    target = f"f{play}/{view}"
    dump = Path(dump)
    folder = dump / f"f{play}"
    name = f"{view}.local{ordinal}.raw"
    path = direct._safe_child(folder, name, rep, target)
    if path is None:
        return None
    data = direct._read_exact(path, f"{target}/{name}", edge * edge * 4,
                              rep, target)
    if data is None:
        return None
    tile = np.frombuffer(data, dtype="<u4").reshape(edge, edge)
    if tile.shape != (edge, edge):
        rep.fail("local_map_size",
                 f"{target}/{name}: decoded {tile.shape}, want "
                 f"({edge}, {edge})", target)
        return None
    if bool(((tile >> 24) != 0).any()):
        rep.fail("local_stencil",
                 f"{target}/{name}: upper byte is not all zero", target)
        return None
    return tile.astype(np.int64)


def fnv1a64(data):
    """FNV-1a 64 over raw bytes (offset basis 0xcbf29ce484222325)."""
    state = FNV_BASIS
    for byte in bytes(data):
        state ^= byte
        state = (state * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return state


def _layout_size(format_name, width, height, levels):
    """Tight byte total of the first `levels` mips by the level_texture.h
    layout rules (a prefix of the full chain down to 1x1)."""
    block = {"BC1": 8, "BC2": 16, "BC3": 16, "RGBA8": 4, "BGRA8": 4,
             "BGRX8": 4}[format_name]
    compressed = format_name.startswith("BC")
    total = 0
    w, h = width, height
    for _ in range(levels):
        if compressed:
            row_bytes = ((w + 3) // 4) * block
            rows = (h + 3) // 4
        else:
            row_bytes = w * block
            rows = h
        total += row_bytes * rows
        if w == 1 and h == 1:
            break
        w = max(1, w >> 1)
        h = max(1, h >> 1)
    return total


def _chain_valid(format_name, width, height, levels):
    if width < 1 or width > MAX_DIM or height < 1 or height > MAX_DIM:
        return False
    if levels < 1 or levels > MAX_LEVELS:
        return False
    w, h = width, height
    for i in range(levels):
        if w == 1 and h == 1:
            return i == levels - 1
        w = max(1, w >> 1)
        h = max(1, h >> 1)
    return True


def load_cookie(rep, dump, play, view, expect_hash, name=None):
    """Read and validate <view>.cookie (or the file named by the optional
    trailing `name`, e.g. `<view>.cookie2`): a 24-byte <4IQ header (width,
    height, levels, formatEnum, image.hash) then the tight level bytes.

    Requires a valid layout, an exact length and an FNV-1a64 of the payload
    equal to both the header hash and the LEVELLOCAL log hash.
    """
    from pathlib import Path
    target = f"f{play}/{view}"
    dump = Path(dump)
    folder = dump / f"f{play}"
    if name is None:
        name = f"{view}.cookie"
    path = direct._safe_child(folder, name, rep, target)
    if path is None:
        return None
    entry, problem = direct._lstat_regular(path)
    if problem is not None:
        rep.fail("local_cookie_read", f"{target}/{name}: {problem}", target)
        return None
    if entry.st_size < COOKIE_HEADER_BYTES or \
            entry.st_size > COOKIE_HEADER_BYTES + MAX_IMAGE_BYTES:
        rep.fail("local_cookie_layout",
                 f"{target}/{name}: {entry.st_size} bytes outside the "
                 "header-plus-payload bound", target)
        return None
    data = direct._read_exact(path, f"{target}/{name}", entry.st_size, rep,
                              target)
    if data is None:
        return None
    width, height, levels, format_enum, image_hash = \
        COOKIE_STRUCT.unpack_from(data, 0)
    format_name = COOKIE_FORMATS.get(format_enum)
    if format_name is None:
        rep.fail("local_cookie_format",
                 f"{target}/{name}: formatEnum {format_enum} is not a "
                 "contract UNORM format", target)
        return None
    if not _chain_valid(format_name, width, height, levels):
        rep.fail("local_cookie_layout",
                 f"{target}/{name}: bad chain {width}x{height}x{levels}",
                 target)
        return None
    want = _layout_size(format_name, width, height, levels)
    if len(data) - COOKIE_HEADER_BYTES != want:
        rep.fail("local_cookie_layout",
                 f"{target}/{name}: {len(data) - COOKIE_HEADER_BYTES} "
                 f"payload bytes, want {want}", target)
        return None
    payload = bytes(data[COOKIE_HEADER_BYTES:])
    if image_hash == 0 or fnv1a64(payload) != image_hash:
        rep.fail("local_cookie_mismatch",
                 f"{target}/{name}: payload FNV-1a64 != header hash", target)
        return None
    if f"{image_hash:016x}" != expect_hash:
        rep.fail("local_cookie_mismatch",
                 f"{target}/{name}: header hash != LEVELLOCAL log hash",
                 target)
        return None
    return {"width": width, "height": height, "levels": levels,
            "format": format_name, "hash": image_hash, "payload": payload}


def check_local_files(rep, dump, play, view, nvol, cookie, cookie2=None):
    """The strict exact local file set: the <view>.local companion draw
    receipt (presence only: one regular file per sampled view, empty legal
    for 0 volumes; the coordinator checks the binary separately), one tile
    per ordinal, plus the cookie exactly when a Spot needs one and the
    cookie2 exactly when the view carries one; nothing else under the local
    names, so extra .local variants (and a stray cookie2 on a single-cookie
    view) fail."""
    from pathlib import Path
    target = f"f{play}/{view}"
    folder = Path(dump) / f"f{play}"
    receipt = f"{view}.local"
    try:
        names = sorted(child.name for child in folder.iterdir())
    except OSError as error:
        rep.fail("local_map_read", f"{target}: {error}", target)
        return False
    want = {receipt} | {f"{view}.local{i}.raw" for i in range(nvol)}
    if cookie is not None:
        want.add(f"{view}.cookie")
    if cookie2 is not None:
        want.add(f"{view}.cookie2")
    seen = {n for n in names
            if n.startswith(f"{view}.local") or n == f"{view}.cookie"
            or n == f"{view}.cookie2"}
    if seen != want:
        rep.fail("local_extra_file" if seen > want else "local_map_read",
                 f"{target}: local files {sorted(seen)} != {sorted(want)}",
                 target)
        return False
    entry, problem = direct._lstat_regular(folder / receipt)
    if problem is not None:
        rep.fail("local_map_read", f"{target}/{receipt}: {problem}", target)
        return False
    return True


# --------------------------------------------------------------------------- cookie decoders
def rgb565_to_rgb888(value):
    """One RGB565 little-endian word -> (r, g, b) bytes, rounded to nearest."""
    value = int(value) & 0xFFFF
    r = (value >> 11) & 0x1F
    g = (value >> 5) & 0x3F
    b = value & 0x1F
    return ((r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31)


def _bc1_palette(c0, c1):
    """Four RGB888 palette entries of one BC1 block (transparent last entry
    when c0 <= c1)."""
    p0 = rgb565_to_rgb888(c0)
    p1 = rgb565_to_rgb888(c1)
    if c0 > c1:
        p2 = tuple((2 * a + b) // 3 for a, b in zip(p0, p1))
        p3 = tuple((a + 2 * b) // 3 for a, b in zip(p0, p1))
    else:
        p2 = tuple((a + b) // 2 for a, b in zip(p0, p1))
        p3 = (0, 0, 0)
    return (p0, p1, p2, p3)


def _decode_bc1_block(data, offset):
    """8-byte BC1 block -> 4x4x3 uint8 array (alpha ignored)."""
    c0, c1, bits = struct.unpack_from("<HHI", data, offset)
    palette = _bc1_palette(c0, c1)
    out = np.empty((4, 4, 3), dtype=np.uint8)
    for row in range(4):
        for col in range(4):
            out[row, col] = palette[(bits >> (2 * (4 * row + col))) & 3]
    return out


def decode_mip0(info):
    """Mip0 of a validated cookie -> HxWx3 float64 RGB in [0, 1].

    Block tails past odd dimensions are decoded whole and cropped, so edge
    sampling clamps like the hardware. Alpha is ignored (the shader
    linearizes cookie.rgb only).
    """
    width, height = info["width"], info["height"]
    payload = info["payload"]
    fmt = info["format"]
    if fmt in ("RGBA8", "BGRA8", "BGRX8"):
        if len(payload) < width * height * 4:
            raise ValueError("short RGBA payload")
        raw = np.frombuffer(payload, dtype=np.uint8, count=width * height * 4)
        raw = raw.reshape(height, width, 4)
        if fmt == "RGBA8":
            rgb = raw[:, :, :3]
        else:
            rgb = raw[:, :, [2, 1, 0]]
        return rgb.astype(np.float64) / 255.0
    # Block formats: 16 bytes (BC1) or 8 alpha + 8 BC1 color bytes per block.
    stride = 8 if fmt == "BC1" else 16
    blocks_x = (width + 3) // 4
    blocks_y = (height + 3) // 4
    canvas = np.zeros((blocks_y * 4, blocks_x * 4, 3), dtype=np.uint8)
    for by in range(blocks_y):
        for bx in range(blocks_x):
            off = (by * blocks_x + bx) * stride
            block = payload[off:off + stride]
            if len(block) < stride:
                raise ValueError("short BC payload")
            color = _decode_bc1_block(block, 0 if fmt == "BC1" else 8)
            canvas[by * 4:by * 4 + 4, bx * 4:bx * 4 + 4] = color
    return canvas[:height, :width].astype(np.float64) / 255.0


# --------------------------------------------------------------------------- replay
def _decode_normals(gb):
    """Packed position normals, mirroring direct._predict (float64)."""
    xy = gb[:, :2] * 2 - 1
    nz = 1 - np.abs(xy).sum(1)
    vec = np.column_stack((xy + np.minimum(nz, 0)[:, None]
                           * np.where(xy < 0, -1.0, 1.0), nz))
    return vec / np.maximum(np.sqrt((vec * vec).sum(1))[:, None], 1e-6)


def _surface_points(gb, x, y, proj, width, height):
    """View-space packed positions, mirroring direct._predict (float64)."""
    z = gb[:, 2]
    ndc = np.stack(((x + 0.5) / (width / 2) - 1,
                    1 - (y + 0.5) / (height / 2)), 1)
    return np.column_stack(((ndc * z[:, None] - z[:, None] * proj[2, :2]
                             - proj[3, :2]) / np.asarray(proj).diagonal()[:2],
                            z))


def bilinear_clamp(img, u, v):
    """Bilinear sample of an HxWxC float image at normalized uv, clamped."""
    img = np.asarray(img, dtype=np.float64)
    height, width = img.shape[:2]
    u = np.asarray(u, dtype=np.float64)
    v = np.asarray(v, dtype=np.float64)
    fx = u * width - 0.5
    fy = v * height - 0.5
    bad = ~(np.isfinite(fx) & np.isfinite(fy))
    fx = np.where(bad, 0.0, fx)
    fy = np.where(bad, 0.0, fy)
    x0 = np.floor(fx).astype(np.int64)
    y0 = np.floor(fy).astype(np.int64)
    tx = (fx - x0)[..., None]
    ty = (fy - y0)[..., None]
    x1 = np.clip(x0 + 1, 0, width - 1)
    y1 = np.clip(y0 + 1, 0, height - 1)
    x0 = np.clip(x0, 0, width - 1)
    y0 = np.clip(y0, 0, height - 1)
    out = ((img[y0, x0] * (1 - tx) + img[y0, x1] * tx) * (1 - ty)
           + (img[y1, x0] * (1 - tx) + img[y1, x1] * tx) * ty)
    return np.where(bad[..., None], 0.0, out)


def pcf_tile(tile, u, v, zref, edge):
    """Bilinear 2x2 D24 comparison on a tile: texel coord = uv*edge + jitter
    - 0.5, taps outside the tile read clear (D24_MAX), hit when
    zref <= code/D24_MAX. Non-finite coords fail closed to 0.
    """
    tile = np.asarray(tile)
    u = np.asarray(u, dtype=np.float64)
    v = np.asarray(v, dtype=np.float64)
    zref = np.asarray(zref, dtype=np.float64)
    fx = u * edge + JITTER[0] - 0.5
    fy = v * edge + JITTER[1] - 0.5
    bad = (~(np.isfinite(fx) & np.isfinite(fy) & np.isfinite(zref)))
    fx = np.where(bad, 0.0, fx)
    fy = np.where(bad, 0.0, fy)
    x0 = np.floor(fx).astype(np.int64)
    y0 = np.floor(fy).astype(np.int64)
    tx = fx - x0
    ty = fy - y0
    out = np.zeros_like(tx)
    for dx, dy in ((0, 0), (1, 0), (0, 1), (1, 1)):
        xi = x0 + dx
        yi = y0 + dy
        inside = (xi >= 0) & (xi < edge) & (yi >= 0) & (yi < edge)
        code = np.where(inside,
                        tile[np.clip(yi, 0, edge - 1),
                             np.clip(xi, 0, edge - 1)], D24_MAX)
        hit = (zref <= code / D24_MAX).astype(np.float64)
        wx = (tx if dx else 1 - tx)
        wy = (ty if dy else 1 - ty)
        out = out + wx * wy * hit
    return np.where(bad, 0.0, out)


def volume_scales(shadow, lmap, tile, edge, empty, cookie_rgb, p4):
    """Per-pixel scale of one volume: vis**2.2 * cookie.rgb**2.2.

    sh = P4 @ shadow (row-vector); invalid or w <= 0 gives 0. The Spot
    cookie projection is (P4 @ lmap).xy / shadow.w with bilinear clamp of
    mip0; a non-finite cookie uv gives 0. OmniFace (cookie_rgb None) stays
    white. An empty graph rejects the whole light contribution (zeros).
    """
    n = p4.shape[0]
    if empty:
        return np.zeros((n, 3), dtype=np.float64), np.zeros(n, dtype=np.float64)
    sh = p4 @ shadow
    w = sh[:, 3]
    ok = np.isfinite(sh).all(axis=1) & (w > 0.0) & np.isfinite(w)
    safe_w = np.where(ok, w, 1.0)
    uv = sh[:, :2] / safe_w[:, None]
    zref = sh[:, 2] / safe_w
    vis = np.where(ok, pcf_tile(tile, uv[:, 0], uv[:, 1], zref, edge), 0.0)
    if cookie_rgb is None:
        cookie = np.ones((n, 3), dtype=np.float64)
    else:
        cuv = (p4 @ lmap)[:, :2] / safe_w[:, None]
        cuv_ok = ok & np.isfinite(cuv).all(axis=1)
        cookie = np.where(cuv_ok[:, None],
                          bilinear_clamp(cookie_rgb,
                                         np.where(cuv_ok, cuv[:, 0], 0.0),
                                         np.where(cuv_ok, cuv[:, 1], 0.0)),
                          0.0)
    scale = (np.clip(vis, 0.0, 1.0) ** 2.2)[:, None] \
        * np.power(np.clip(cookie, 0.0, None), 2.2)
    if not bool(np.isfinite(scale).all()):
        return None, None
    return scale, vis


def callback_for(scales):
    """direct._predict light_scale over the shadowed prefix; lights past the
    prefix (unshadowed) keep the exact factor 1."""
    def scale(light_index, pixel_inds):
        if 0 <= light_index < len(scales):
            return scales[light_index][pixel_inds]
        return 1.0
    return scale


def prepare_view(rep, dump, sample, stream, gb, x, y, width, height, checked):
    """Load one sampled view's tiles (one map at a time) plus the cookie and
    compute the per-light scale arrays.

    Returns (scales, stats) or None on failure. stats carries the sampled
    pair count and the occluded/partial/lit visibility split.
    """
    from pathlib import Path
    play, view = sample.play, sample.view
    target = f"f{play}/{view}"
    proj = np.array(stream["projection"], dtype=np.float64).reshape(4, 4)
    normals = _decode_normals(gb)
    points = _surface_points(gb, x, y, proj, width, height)
    p4 = np.column_stack((points + NORMAL_OFFSET * normals,
                          np.ones(len(gb))))
    cookie_rgb = None
    if checked["cookie"] is not None:
        info = load_cookie(rep, dump, play, view, checked["cookie"])
        if info is None:
            return None
        try:
            cookie_rgb = decode_mip0(info)
        except (ValueError, struct.error) as error:
            rep.fail("local_cookie_layout",
                     f"{target}: cookie decode: {error}", target)
            return None
    cookie2_rgb = None
    cookie2_hash = checked.get("cookie2")
    mask = checked.get("cookie2Mask", 0) or 0
    if cookie2_hash is not None:
        info2 = load_cookie(rep, dump, play, view, cookie2_hash,
                            f"{view}.cookie2")
        if info2 is None:
            return None
        try:
            cookie2_rgb = decode_mip0(info2)
        except (ValueError, struct.error) as error:
            rep.fail("local_cookie_layout",
                     f"{target}: cookie2 decode: {error}", target)
            return None
    if not check_local_files(rep, dump, play, view, checked["nvol"],
                             checked["cookie"], cookie2_hash):
        return None
    prefix = decode_stream(sample.words)["lights"][:checked["nvol"]]
    scales = []
    occluded = partial = lit = 0
    for vol, light in zip(checked["volumes"], prefix):
        edge = vol["edge"]
        tile = load_local_depth(rep, dump, play, view, vol["ordinal"], edge)
        if tile is None:
            return None
        counts = vol["counts"]
        empty = counts[0] + counts[1] + counts[3] == 0
        if empty and bool((tile != CLEAR_WORD).any()):
            rep.fail("local_not_clear",
                     f"{target}: empty graph tile {vol['ordinal']} "
                     "is not all clear", target)
            return None
        is_spot = light["kind"] == 2
        if is_spot and cookie2_rgb is not None \
                and ((mask >> vol["ordinal"]) & 1):
            rgb = cookie2_rgb
        else:
            rgb = cookie_rgb if is_spot else None
        scale, vis = volume_scales(vol["shadow"], vol["lmap"], tile, edge,
                                   empty, rgb, p4)
        del tile
        if scale is None:
            rep.fail("local_nonfinite",
                     f"{target}: volume {vol['ordinal']} scales are not "
                     "finite", target)
            return None
        scales.append(scale)
        occluded += int((vis == 0.0).sum())
        partial += int(((vis > 0.0) & (vis < 1.0)).sum())
        lit += int((vis == 1.0).sum())
    stats = {"pairs": len(gb) * checked["nvol"], "occluded": occluded,
             "partial": partial, "lit": lit}
    return scales, stats

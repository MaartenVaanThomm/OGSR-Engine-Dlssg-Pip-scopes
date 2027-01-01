#!/usr/bin/env python3
"""Portable offline validator for the LEVELTEX marker stream against the raw level file.

Python 3.11 stdlib only. CPU only. No D3D/DXGI dependencies. Offline.

Reads (read-only) the private level source <level-dir>/level, recomputes the expected
shader count and the unique texture name list from raw chunk 2 (shader table, empty
shader 0 skipped, split once at the first slash, comma-separated textures in order,
ASCII-lowercased with backslashes kept and any .dds suffix stripped, dense zero-based
ids by first appearance), and validates the marker sequence found in --log:

    LEVELTEX begin native=<0|1> shaders=<N> textures=<M> aniso=<1..16> bias=<float>
    LEVELTEX image <id> <name> <formatName> <width> <height> <mipCount> <activeBytes> <sourceHash> <verifiedHash|'-'>
    ... ids 0..M-1 in first-appearance order
    LEVELTEX ready <uniqueTextureCount> <sumMipCount> <sumActiveBytes>
    LEVELTEX unload <uniqueTextureCount>

The sampler is pinned to aniso=16 bias=-0.5. In native mode verifiedHash must be a
16-hex digest equal to sourceHash (readback verified every byte); in r4 mode it is '-'.
activeBytes must equal the exact tightly packed sum of all listed mip rows for the
declared format and shape. With --other-log the pair must be native then r4 and match
except verifiedHash and mode.

Opt-in surface mode (--surface --shaders-ltx FILE) additionally validates the
LEVELMAT bind stream emitted between LEVELTEX ready and LEVELTEX unload. The validator
independently resolves the original chunk-2 shader entries (family + comma-separated
texture slot map) and the pinned cp1251 shaders.ltx, appends the terrain extras
(<base>_mask plus the config r2_r/g/b/a detail channels) after the original unique
names in shader-id order (deduped by first use, shader id then slot), and expects
LEVELTEX to cover the extended name list. Every bind row

    LEVELMAT bind <shader> <kindUInt> <base> <mask> <r> <g> <b> <a> <scale> <alphaRef>

must appear once per shader id 1..n-1 in id order. The six slots are canonical
decimal image ids — indices into the dense texture name list derived from chunk 2
(plus the terrain extras); names, noncanonical numbers and out-of-range ids fail.
Kinds/slots come from the original names and config r2_r/g/b/a; alphaRef is the config
alpha_ref first number divided by
255 as float32 (missing defaults to 0.5 for Cutout, 0 otherwise); nonterrain scale is
exactly 1; terrain scale must be positive finite and agree across all binds sharing
the same base. In pair mode the LEVELMAT rows must be identical. Without --surface
the M1 behavior is unchanged and LEVELMAT markers are ignored.

Opt-in foliage mode (--foliage) implies --surface (and therefore still requires
--shaders-ltx) and additionally maps the families flora\\trunk_wave and
def_shaders\\def_objects_lod as Base (kind 1, alpha_blend=false, alphaRef 0) exactly per
the frozen N4 M3 contract B; flora\\leaf_wave stays Cutout with the 0.5 default alphaRef.
No other gate changes: without --foliage those two families remain Diagnostic.

Engine log timestamp/thread prefixes are tolerated. Any duplicate, truncation, reorder,
error marker, unknown format, malformed chunk, overflow, impossible shape, missing
field or mismatch fails closed with a nonzero exit.
"""

import argparse
import json
import math
import re
import struct
import sys
from decimal import Decimal, InvalidOperation
from pathlib import Path

FS_L_SHADERS = 2
COMPRESS_MARK = 0x80000000

MAX_DIM = 16384          # bounded dims per the frozen contract
UINT32_MAX = 0xFFFFFFFF
MAX_BYTES = 1 << 63     # overflow guard: byte totals stay 64-bit but below 2^63
PINNED_ANISO = 16
PINNED_BIAS = Decimal("-0.5")

HEX16 = re.compile(r"^[0-9a-f]{16}$")
ASCII_UINT_RE = re.compile(r"^[0-9]+$")          # ASCII digits only, no Unicode digits
FLOAT_RE = re.compile(r"^-?[0-9]+(\.[0-9]+)?([eE][-+]?[0-9]+)?$")
LOG_PREFIX = r"(?:\[\d{2}\.\d{2}\.\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?"
MARKER_LINE_RE = re.compile(r"^" + LOG_PREFIX + r"LEVELTEX(?:\s+(.*))?$")
MAT_LINE_RE = re.compile(r"^" + LOG_PREFIX + r"LEVELMAT(?:\s+(.*))?$")

# level_surface::Kind spellings (uint32 in the LEVELMAT bind row).
KIND_DIAGNOSTIC = 0
KIND_BASE = 1
KIND_TERRAIN = 2
KIND_CUTOUT = 3

BASE_FAMILIES = ("default", "def_shaders\\def_vertex")
TERRAIN_CLASS = "BmmDold"  # TEXT2CLSID pads the eighth character with a space.
CUTOUT_FAMILIES = ("def_shaders\\def_aref_noblend", "flora\\leaf_wave")
CUTOUT_DEFAULT_ALPHA_REF = 0.5
# N4 M3 foliage-only Base mappings (contract B); Diagnostic without --foliage.
FOLIAGE_BASE_FAMILIES = ("flora\\trunk_wave", "def_shaders\\def_objects_lod")

# Exact formatName spellings from the frozen level_texture::Format enum.
# block formats carry bytes per 4x4 block, pixel formats bytes per pixel.
FORMATS = {
    "BC1": ("block", 8), "BC1_SRGB": ("block", 8),
    "BC2": ("block", 16), "BC2_SRGB": ("block", 16),
    "BC3": ("block", 16), "BC3_SRGB": ("block", 16),
    "BC4": ("block", 8), "BC4_SNORM": ("block", 8),
    "BC5": ("block", 16), "BC5_SNORM": ("block", 16),
    "BC6H_UF16": ("block", 16), "BC6H_SF16": ("block", 16),
    "BC7": ("block", 16), "BC7_SRGB": ("block", 16),
    "RGBA8": ("pixel", 4), "RGBA8_SRGB": ("pixel", 4),
    "BGRA8": ("pixel", 4), "BGRA8_SRGB": ("pixel", 4),
    "BGRX8": ("pixel", 4), "BGRX8_SRGB": ("pixel", 4),
    "R8": ("pixel", 1), "RG8": ("pixel", 2), "A8": ("pixel", 1),
    "RGBA16F": ("pixel", 8),
}


class TextureError(Exception):
    pass


def chunk_map(buf: bytes, what: str):
    """Parse a strict chunk stream; fail closed on truncation, compression marks, duplicates."""
    chunks = {}
    i = 0
    while i < len(buf):
        if i + 8 > len(buf):
            raise TextureError(f"{what}: truncated chunk header at {i}")
        ty, size = struct.unpack_from("<II", buf, i)
        if ty & COMPRESS_MARK:
            raise TextureError(f"{what}: compressed chunk {ty:#x} at {i} is unsupported")
        end = i + 8 + size
        if end > len(buf):
            raise TextureError(f"{what}: truncated chunk {ty} at {i} (size {size})")
        if ty in chunks:
            raise TextureError(f"{what}: duplicate chunk {ty}")
        chunks[ty] = buf[i + 8:end]
        i = end
    return chunks


def normalize_name(raw: bytes, where: str) -> str:
    try:
        name = raw.decode("ascii")
    except UnicodeDecodeError:
        raise TextureError(f"{where}: non-ASCII texture name {raw!r}")
    if not name:
        raise TextureError(f"{where}: empty texture name")
    if any(c.isspace() for c in name):
        raise TextureError(f"{where}: texture name with whitespace {name!r}")
    name = name.lower()
    if name.endswith(".dds"):
        name = name[:-4]
    if not name:
        raise TextureError(f"{where}: texture name empties after .dds strip")
    return name


def parse_shader_entries(level_dir: Path):
    """Parse <level-dir>/level chunk 2.

    Returns (shader_count, entries) where entries is indexed by shader id and each
    entry is (family, [normalized texture names in comma order]); entry 0 is
    ("", []) and is enforced empty.
    """
    level_path = level_dir / "level"
    if not level_path.is_file():
        raise TextureError(f"missing source file {level_path}")
    top = chunk_map(level_path.read_bytes(), "level")
    if FS_L_SHADERS not in top:
        raise TextureError("level: missing shaders chunk 2")
    sh = top[FS_L_SHADERS]
    if len(sh) < 4:
        raise TextureError("level: truncated shaders count")
    shader_count = struct.unpack_from("<I", sh, 0)[0]
    raw = sh[4:]
    if shader_count == 0:
        raise TextureError("level: zero shaders in shader table")
    if not raw.endswith(b"\x00") or raw.count(0) != shader_count:
        raise TextureError("level: shader count does not match NUL-terminated strings")
    entries_raw = raw.split(b"\x00")[:-1]
    if entries_raw[0]:
        raise TextureError(f"level: shader 0 must be empty, got {entries_raw[0]!r}")
    entries = [("", [])]
    for idx in range(1, shader_count):  # shader 0 skipped (enforced empty above)
        entry = entries_raw[idx]
        if b"/" not in entry:
            raise TextureError(f"level: shader {idx} has no slash separator: {entry!r}")
        family_raw, tex_part = entry.split(b"/", 1)
        if not family_raw:
            raise TextureError(f"level: shader {idx} has an empty family: {entry!r}")
        try:
            family = family_raw.decode("ascii")
        except UnicodeDecodeError:
            raise TextureError(f"level: non-ASCII shader family {family_raw!r}")
        if any(c.isspace() for c in family):
            raise TextureError(f"level: shader {idx} family with whitespace {family!r}")
        textures = [normalize_name(tok, f"level shader {idx}") for tok in tex_part.split(b",")]
        entries.append((family, textures))
    return shader_count, entries


def unique_names_from_entries(shader_count, entries):
    """Dense first-appearance unique texture name list over shader ids 1..n-1."""
    names = []
    seen = set()
    for idx in range(1, shader_count):
        for name in entries[idx][1]:
            if name not in seen:
                seen.add(name)
                names.append(name)
    if not names:
        raise TextureError("level: shader table lists no textures")
    return names


def parse_shader_table(level_dir: Path):
    """Parse <level-dir>/level chunk 2. Returns (shader_count, [unique texture names])."""
    shader_count, entries = parse_shader_entries(level_dir)
    return shader_count, unique_names_from_entries(shader_count, entries)


def normalize_cfg_name(value: str, where: str) -> str:
    """Normalize a shaders.ltx texture path like a chunk-2 texture token."""
    if not value:
        raise TextureError(f"{where}: empty texture name")
    if not value.isascii():
        raise TextureError(f"{where}: non-ASCII texture name {value!r}")
    if any(c.isspace() for c in value):
        raise TextureError(f"{where}: texture name with whitespace {value!r}")
    name = value.lower()
    if name.endswith(".dds"):
        name = name[:-4]
    if not name:
        raise TextureError(f"{where}: texture name empties after .dds strip")
    return name


def parse_shaders_ltx(path: Path):
    """Parse the pinned cp1251 shaders.ltx into {lowercase section: {key: value}}.

    Strict: fail closed on content before the first section, malformed lines,
    duplicate sections (case-insensitively) or duplicate keys.
    """
    if not path.is_file():
        raise TextureError(f"missing shaders config {path}")
    text = path.read_bytes().decode("cp1251")
    sections = {}
    current = None
    for lineno, raw_line in enumerate(text.splitlines(), 1):
        line = raw_line.strip()
        if not line:
            continue
        m = re.match(r"^\[(.+)\]$", line)
        if m:
            name = m.group(1)
            key = name.lower()
            if key in sections:
                raise TextureError(f"{path}:{lineno}: duplicate section [{name}]")
            sections[key] = {}
            current = sections[key]
            continue
        if current is None:
            raise TextureError(f"{path}:{lineno}: content before first section: {line!r}")
        if "=" not in line:
            raise TextureError(f"{path}:{lineno}: malformed line: {line!r}")
        k, v = line.split("=", 1)
        k = k.strip().lower()
        v = v.strip()
        if len(v) >= 2 and v[0] == '"' and v[-1] == '"':
            v = v[1:-1]
        if not k:
            raise TextureError(f"{path}:{lineno}: empty key: {line!r}")
        if k in current:
            raise TextureError(f"{path}:{lineno}: duplicate key {k!r} in section")
        current[k] = v
    if not sections:
        raise TextureError(f"{path}: no shader sections")
    return sections


def classify_family(family: str, foliage: bool = False, blender: str = "") -> int:
    fam = family.lower()
    if fam in BASE_FAMILIES:
        return KIND_BASE
    if foliage and fam in FOLIAGE_BASE_FAMILIES:
        return KIND_BASE
    if blender.rstrip(" ") == TERRAIN_CLASS:
        return KIND_TERRAIN
    if fam in CUTOUT_FAMILIES:
        return KIND_CUTOUT
    return KIND_DIAGNOSTIC


def float32(value: float) -> float:
    """Round a Python float to IEEE float32 and back (alpha_ref is float32)."""
    return struct.unpack("<f", struct.pack("<f", value))[0]


def format_g9(value: float) -> str:
    """The engine prints floats with %.9g."""
    return "%.9g" % value


def parse_alpha_ref(sections, family: str, where: str) -> float:
    """alpha_ref first number / 255 as float32; missing defaults per contract."""
    section = sections.get(family.lower())
    if section is None or "alpha_ref" not in section:
        return float32(CUTOUT_DEFAULT_ALPHA_REF)
    parts = [p.strip() for p in section["alpha_ref"].split(",")]
    if not parts or not ASCII_UINT_RE.match(parts[0]):
        raise TextureError(f"{where}: malformed alpha_ref: {section['alpha_ref']!r}")
    return float32(int(parts[0]) / 255.0)


def build_surface_model(shader_count, entries, sections, foliage: bool = False):
    """Independently resolve kinds, slots and extras for every shader id 1..n-1.

    Returns {"names": [...], "binds": [...]} where names is the original unique
    list plus terrain extras appended in shader-id order (dedup first use, shader id
    then slot), and binds holds one expected row per shader id in id order.
    With foliage=True the flora\\trunk_wave and def_shaders\\def_objects_lod
    families resolve as Base (contract B foliage mappings).
    """
    names = unique_names_from_entries(shader_count, entries)
    index_of = {name: i for i, name in enumerate(names)}
    binds = []
    for idx in range(1, shader_count):
        family, textures = entries[idx]
        section = sections.get(family.lower(), {})
        kind = classify_family(family, foliage=foliage, blender=section.get("class", ""))
        base_name = textures[0]
        # Never accept a missing class as a legitimate diagnostic for a terrain base.
        if base_name.startswith("terrain\\") and not section.get("class"):
            raise TextureError(f"shader {idx}: missing class for terrain base {base_name!r}")
        if kind == KIND_TERRAIN:
            slot_names = [base_name, base_name + "_mask"]
            for key in ("r2_r", "r2_g", "r2_b", "r2_a"):
                if key not in section:
                    raise TextureError(f"shader {idx}: terrain family {family!r} missing {key}")
                slot_names.append(normalize_cfg_name(section[key], f"shader {idx} {key}"))
            for extra in slot_names[1:]:
                if extra not in index_of:
                    index_of[extra] = len(names)
                    names.append(extra)
            slots = [index_of[s] for s in slot_names]
            alpha_ref = 0.0
            scale = None  # resolved from the log; validated positive/finite/consistent
        else:
            slots = [index_of[base_name]] * 6
            alpha_ref = parse_alpha_ref(sections, family, f"shader {idx}") if kind == KIND_CUTOUT else 0.0
            scale = 1.0
        binds.append({"shader": idx, "kind": kind, "base": slots[0], "mask": slots[1],
                      "r": slots[2], "g": slots[3], "b": slots[4], "a": slots[5],
                      "scale": scale, "alphaRef": alpha_ref})
    return {"names": names, "binds": binds}


def full_mip_count(width: int, height: int) -> int:
    return max(width, height).bit_length()  # floor(log2(max)) + 1


def mip_bytes(fmt: str, width: int, height: int) -> int:
    kind, size = FORMATS[fmt]
    if kind == "block":
        n = ((width + 3) // 4) * ((height + 3) // 4) * size
    else:
        n = width * height * size
    if n >= MAX_BYTES:
        raise TextureError(f"overflow: mip {width}x{height} {fmt} needs {n} bytes")
    return n


def active_bytes(fmt: str, width: int, height: int, mip_count: int) -> int:
    total = 0
    for i in range(mip_count):
        total += mip_bytes(fmt, max(1, width >> i), max(1, height >> i))
        if total >= MAX_BYTES:
            raise TextureError(f"overflow: active bytes for {fmt} {width}x{height} x{mip_count}")
    return total


def extract_markers(log_text: str):
    """Return LEVELTEX marker payloads in order from raw or [timestamp] [thread] lines."""
    return [payload for tag, payload in extract_all_markers(log_text) if tag == "LEVELTEX"]


def extract_all_markers(log_text: str):
    """Return (tag, payload) for LEVELTEX/LEVELMAT markers in order of appearance."""
    markers = []
    for line in log_text.splitlines():
        m = MARKER_LINE_RE.match(line)
        if m:
            markers.append(("LEVELTEX", (m.group(1) or "").strip()))
            continue
        m = MAT_LINE_RE.match(line)
        if m:
            markers.append(("LEVELMAT", (m.group(1) or "").strip()))
    return markers


def parse_uint(token: str, what: str) -> int:
    """Strict ASCII unsigned int, no leading zeros, bounded to uint32."""
    if not ASCII_UINT_RE.match(token):
        raise TextureError(f"malformed integer for {what}: {token!r}")
    if len(token) > 1 and token[0] == "0":
        raise TextureError(f"leading zero not allowed for {what}: {token!r}")
    if len(token) > 10:  # uint32 max has 10 digits; fail cleanly on excessive digits
        raise TextureError(f"excessive digits for {what}: {token!r}")
    val = int(token)
    if val > UINT32_MAX:
        raise TextureError(f"integer out of uint32 range for {what}: {token!r}")
    return val


def parse_byte_count(token: str, what: str) -> int:
    """Strict ASCII unsigned byte total: no leading zeros, kept 64-bit, must stay < 2^63."""
    if not ASCII_UINT_RE.match(token):
        raise TextureError(f"malformed byte count for {what}: {token!r}")
    if len(token) > 1 and token[0] == "0":
        raise TextureError(f"leading zero not allowed for {what}: {token!r}")
    if len(token) > 19:  # 2^63-1 has 19 digits; fail cleanly on excessive digits
        raise TextureError(f"excessive digits for {what}: {token!r}")
    val = int(token)
    if val >= MAX_BYTES:
        raise TextureError(f"byte count reaches 2^63 for {what}: {token!r}")
    return val


def parse_bias(token: str) -> float:
    """Bias must equal -0.5 exactly by decimal value (no float rounding of near text)."""
    if not FLOAT_RE.match(token):
        raise TextureError(f"malformed float for bias: {token!r}")
    try:
        val = Decimal(token)
    except InvalidOperation:
        raise TextureError(f"malformed float for bias: {token!r}")
    if val != PINNED_BIAS:
        raise TextureError(f"begin bias not pinned {PINNED_BIAS}: {token!r}")
    return float(val)


def validate_bind_row(tok, m, expected, terrain_scale_by_base, total):
    """Validate one LEVELMAT bind row against the independently resolved model.
    The six slots are canonical decimal image ids (indices into the dense texture
    list); names, noncanonical numbers and out-of-range ids all fail closed."""
    if len(tok) != 11:
        raise TextureError(f"LEVELMAT bind field count: {m}")
    _, shader_s, kind_s, base, mask, r, g, b, a, scale_s, alpha_s = tok
    shader = parse_uint(shader_s, "bind shader")
    if shader != expected["shader"]:
        raise TextureError(f"bind shader out of order, expected {expected['shader']}: {m}")
    if parse_uint(kind_s, "bind kind") != expected["kind"]:
        raise TextureError(f"bind {shader} kind mismatch: {m}")
    for token, slot, key in ((base, "base", "base"), (mask, "mask", "mask"), (r, "r", "r"),
                             (g, "g", "g"), (b, "b", "b"), (a, "a", "a")):
        img = parse_uint(token, f"bind {shader} {slot} image id")
        if img >= total:
            raise TextureError(f"bind {shader} {slot} image id out of range: {img} >= {total}: {m}")
        if img != expected[key]:
            raise TextureError(f"bind {shader} {slot} mismatch: log {img} != expected {expected[key]}: {m}")
    if not FLOAT_RE.match(scale_s):
        raise TextureError(f"bind {shader} malformed scale: {scale_s!r}")
    scale = float(scale_s)
    if expected["scale"] is not None:
        if scale_s != format_g9(expected["scale"]):
            raise TextureError(f"bind {shader} nonterrain scale must be exactly 1: {m}")
    else:
        if not math.isfinite(scale) or scale <= 0.0:
            raise TextureError(f"bind {shader} terrain scale must be positive finite: {scale_s!r}")
        prev = terrain_scale_by_base.get(base)
        if prev is not None and prev != scale:
            raise TextureError(f"bind {shader} terrain scale {scale_s} disagrees with {prev!r} for base {base!r}")
        terrain_scale_by_base[base] = scale
    if alpha_s != format_g9(expected["alphaRef"]):
        raise TextureError(f"bind {shader} alphaRef mismatch: log {alpha_s!r} != expected "
                           f"{format_g9(expected['alphaRef'])!r}: {m}")
    return {"shader": shader, "kind": expected["kind"], "base": base, "mask": mask,
            "r": r, "g": g, "b": b, "a": a, "scale": scale_s, "alphaRef": alpha_s}


def validate_log(log_path: Path, shader_count: int, names: list, mode=None, surface_model=None):
    """Validate one log. mode None infers from begin; else 'native' or 'r4'.

    With surface_model (from build_surface_model) the LEVELMAT bind stream between
    LEVELTEX ready and unload is validated too; without it LEVELMAT markers are
    ignored (M1 behavior preserved).
    """
    markers = extract_all_markers(log_path.read_text(encoding="utf-8", errors="replace"))
    if not any(tag == "LEVELTEX" for tag, _ in markers):
        raise TextureError(f"no LEVELTEX markers in {log_path}")

    total = len(names)
    state = "begin"
    begin_seen = ready_seen = unload_seen = False
    images = []
    binds = []
    terrain_scale_by_base = {}
    sum_mips = 0
    sum_bytes = 0
    for tag, m in markers:
        if tag == "LEVELMAT" and surface_model is None:
            continue  # M1 mode: LEVELMAT markers are ignored
        tok = m.split()
        if not tok:
            raise TextureError(f"empty {tag} marker")
        if tok[0] == "error" or "error" in tok:
            raise TextureError(f"{tag} error marker: {m}")
        if tag == "LEVELMAT":
            if tok[0] != "bind":
                raise TextureError(f"unknown LEVELMAT marker: {m}")
            if state != "binds":
                raise TextureError(f"misplaced LEVELMAT bind (must follow LEVELTEX ready): {m}")
            expected = surface_model["binds"][len(binds)]
            binds.append(validate_bind_row(tok, m, expected, terrain_scale_by_base, total))
            continue
        if tok[0] == "begin":
            if begin_seen or state != "begin":
                raise TextureError(f"duplicate or misplaced LEVELTEX begin: {m}")
            if len(tok) != 6:
                raise TextureError(f"begin field count: {m}")
            fields = {}
            order = ("native", "shaders", "textures", "aniso", "bias")
            for item, key in zip(tok[1:], order):
                if "=" not in item:
                    raise TextureError(f"malformed begin field: {m}")
                k, v = item.split("=", 1)
                if k != key:
                    raise TextureError(f"begin field set/order mismatch: {m}")
                fields[k] = v
            if fields["native"] not in ("0", "1"):
                raise TextureError(f"bad native flag: {m}")
            log_mode = "native" if fields["native"] == "1" else "r4"
            if mode is not None and log_mode != mode:
                raise TextureError(f"expected {mode} log but begin says native={fields['native']}: {m}")
            mode = log_mode
            if parse_uint(fields["shaders"], "begin shaders") != shader_count:
                raise TextureError(f"begin shaders mismatch: {m}")
            if parse_uint(fields["textures"], "begin textures") != total:
                raise TextureError(f"begin textures mismatch: log {fields['textures']} != file {total}: {m}")
            aniso = parse_uint(fields["aniso"], "begin aniso")
            if not 1 <= aniso <= 16 or aniso != PINNED_ANISO:
                raise TextureError(f"begin aniso not pinned {PINNED_ANISO}: {m}")
            parse_bias(fields["bias"])  # enforces exact decimal -0.5
            begin_seen = True
            state = "images"
        elif tok[0] == "image":
            if state != "images":
                raise TextureError(f"misplaced image marker: {m}")
            if len(tok) != 10:
                raise TextureError(f"image field count: {m}")
            _, id_s, name, fmt, w_s, h_s, mip_s, bytes_s, src, verified = tok
            idx = parse_uint(id_s, "image id")
            if idx != len(images):
                raise TextureError(f"image id out of order, expected {len(images)}: {m}")
            if idx >= total:
                raise TextureError(f"image id {idx} beyond unique textures {total}: {m}")
            if name != names[idx]:
                raise TextureError(f"image {idx} name mismatch: log {name!r} != file {names[idx]!r}")
            if fmt not in FORMATS:
                raise TextureError(f"unknown formatName: {fmt}")
            width = parse_uint(w_s, "image width")
            height = parse_uint(h_s, "image height")
            if not 1 <= width <= MAX_DIM or not 1 <= height <= MAX_DIM:
                raise TextureError(f"impossible shape {width}x{height}: {m}")
            mip_count = parse_uint(mip_s, "image mipCount")
            if not 1 <= mip_count <= full_mip_count(width, height):
                raise TextureError(f"bad mip chain {mip_count} for {width}x{height}: {m}")
            nbytes = active_bytes(fmt, width, height, mip_count)
            if parse_byte_count(bytes_s, "image activeBytes") != nbytes:
                raise TextureError(f"image {idx} activeBytes mismatch: log {bytes_s} != computed {nbytes}: {m}")
            if not HEX16.match(src):
                raise TextureError(f"image {idx} sourceHash not 16 lowercase hex: {m}")
            if mode == "native":
                if not HEX16.match(verified) or verified != src:
                    raise TextureError(f"image {idx} verifiedHash must equal sourceHash in native: {m}")
            elif verified != "-":
                raise TextureError(f"image {idx} verifiedHash must be '-' in r4: {m}")
            images.append({"id": idx, "name": name, "format": fmt, "width": width,
                           "height": height, "mipCount": mip_count, "activeBytes": nbytes,
                           "sourceHash": src, "verifiedHash": verified})
            sum_mips += mip_count
            sum_bytes += nbytes
        elif tok[0] == "ready":
            if state != "images" or len(images) != total:
                raise TextureError(f"ready before all {total} images: {m}")
            if ready_seen:
                raise TextureError(f"duplicate LEVELTEX ready: {m}")
            if len(tok) != 4:
                raise TextureError(f"ready field count: {m}")
            if (parse_uint(tok[1], "ready textures"), parse_uint(tok[2], "ready mips"),
                    parse_byte_count(tok[3], "ready bytes")) != (total, sum_mips, sum_bytes):
                raise TextureError(f"ready sums mismatch: {m}")
            ready_seen = True
            state = "binds" if surface_model is not None else "unload"
        elif tok[0] == "unload":
            if state == "binds" and len(binds) != len(surface_model["binds"]):
                raise TextureError(f"unload before all {len(surface_model['binds'])} LEVELMAT binds: {m}")
            if state not in ("unload", "binds") or not ready_seen:
                raise TextureError(f"misplaced unload: {m}")
            if unload_seen:
                raise TextureError(f"duplicate LEVELTEX unload: {m}")
            if len(tok) != 2 or parse_uint(tok[1], "unload textures") != total:
                raise TextureError(f"unload mismatch: {m}")
            unload_seen = True
            state = "done"
        else:
            raise TextureError(f"unknown LEVELTEX marker: {m}")
    if not (begin_seen and len(images) == total and ready_seen and unload_seen):
        raise TextureError("truncated marker sequence (missing begin/images/ready/unload)")
    if surface_model is not None and len(binds) != len(surface_model["binds"]):
        raise TextureError(f"missing LEVELMAT binds: got {len(binds)}, expected {len(surface_model['binds'])}")
    result = {"mode": mode, "shaders": shader_count, "textures": total,
              "aniso": PINNED_ANISO, "bias": float(PINNED_BIAS),
              "sumMipCount": sum_mips, "sumActiveBytes": sum_bytes,
              "images": images}
    if surface_model is not None:
        result["binds"] = binds
    return result


def compare_pair(native: dict, r4: dict):
    """Pair must match except verifiedHash and mode."""
    for key in ("shaders", "textures", "aniso", "bias", "sumMipCount", "sumActiveBytes"):
        if native[key] != r4[key]:
            raise TextureError(f"pair mismatch on {key}: native {native[key]} vs r4 {r4[key]}")
    if len(native["images"]) != len(r4["images"]):
        raise TextureError("pair image count mismatch")
    for a, b in zip(native["images"], r4["images"]):
        for key in ("id", "name", "format", "width", "height", "mipCount", "activeBytes", "sourceHash"):
            if a[key] != b[key]:
                raise TextureError(f"pair image {a['id']} mismatch on {key}: {a[key]} vs {b[key]}")
    if "binds" in native or "binds" in r4:
        if native.get("binds") != r4.get("binds"):
            raise TextureError("pair LEVELMAT bind rows mismatch")


def main(argv=None):
    ap = argparse.ArgumentParser(description="Offline LEVELTEX validator (CPU, stdlib only).")
    ap.add_argument("--level-dir", required=True, type=Path, help="dir with the level source file")
    ap.add_argument("--log", required=True, type=Path, help="engine log with LEVELTEX markers (native log when paired)")
    ap.add_argument("--other-log", type=Path, default=None, help="second log (r4) for pair validation; pair is native then r4")
    ap.add_argument("--output", type=Path, default=None, help="optional JSON report path")
    ap.add_argument("--surface", action="store_true",
                    help="opt-in M2 surface validation: LEVELTEX covers terrain extras and "
                         "LEVELMAT bind rows are verified between ready and unload")
    ap.add_argument("--shaders-ltx", type=Path, default=None,
                    help="pinned cp1251 shaders.ltx for --surface (r2_r/g/b/a, alpha_ref)")
    ap.add_argument("--foliage", action="store_true",
                    help="N4 M3 foliage mode: implies --surface (still requires "
                         "--shaders-ltx) and maps flora\\trunk_wave and "
                         "def_shaders\\def_objects_lod as Base per contract B")
    args = ap.parse_args(argv)
    surface = bool(args.surface) or bool(args.foliage)
    if surface and args.shaders_ltx is None:
        ap.error("--shaders-ltx FILE is required with --surface/--foliage")
    if args.shaders_ltx is not None and not surface:
        ap.error("--shaders-ltx requires --surface")
    try:
        shader_count, entries = parse_shader_entries(args.level_dir)
        surface_model = None
        if surface:
            surface_model = build_surface_model(shader_count, entries,
                                                parse_shaders_ltx(args.shaders_ltx),
                                                foliage=bool(args.foliage))
            names = surface_model["names"]
        else:
            names = unique_names_from_entries(shader_count, entries)
        if args.other_log is not None:
            native = validate_log(args.log, shader_count, names, "native", surface_model)
            r4 = validate_log(args.other_log, shader_count, names, "r4", surface_model)
            compare_pair(native, r4)
            report = {"level": {"shaders": shader_count, "uniqueTextures": len(names)},
                      "pair": {"order": "native,r4", "match": True},
                      "logs": [native, r4]}
            print(f"pair native,r4 shaders={shader_count} textures={len(names)} "
                  f"sumMips={native['sumMipCount']} sumBytes={native['sumActiveBytes']}")
        else:
            single = validate_log(args.log, shader_count, names, None, surface_model)
            report = {"level": {"shaders": shader_count, "uniqueTextures": len(names)},
                      "pair": None, "logs": [single]}
            print(f"mode={single['mode']} shaders={shader_count} textures={len(names)} "
                  f"sumMips={single['sumMipCount']} sumBytes={single['sumActiveBytes']}")
        if surface_model is not None:
            report["surface"] = {"binds": len(surface_model["binds"]),
                                 "extras": surface_model["names"][len(unique_names_from_entries(shader_count, entries)):]}
            report["foliage"] = bool(args.foliage)
            print(f"surface binds={len(surface_model['binds'])} extras={len(report['surface']['extras'])}"
                  + (" foliage" if args.foliage else ""))
        hashes = [img["sourceHash"] for img in report["logs"][0]["images"]]
        print("firstHashes=" + ",".join(hashes[:4]))
    except (TextureError, OSError, ValueError, struct.error) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1
    print("OK")
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())

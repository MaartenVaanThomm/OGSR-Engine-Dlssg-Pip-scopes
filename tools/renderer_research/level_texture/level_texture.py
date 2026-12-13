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

Engine log timestamp/thread prefixes are tolerated. Any duplicate, truncation, reorder,
error marker, unknown format, malformed chunk, overflow, impossible shape, missing
field or mismatch fails closed with a nonzero exit.
"""

import argparse
import json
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
MARKER_LINE_RE = re.compile(
    r"^(?:\[\d{2}\.\d{2}\.\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?LEVELTEX(?:\s+(.*))?$"
)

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


def parse_shader_table(level_dir: Path):
    """Parse <level-dir>/level chunk 2. Returns (shader_count, [unique texture names])."""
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
    entries = raw.split(b"\x00")[:-1]
    if entries[0]:
        raise TextureError(f"level: shader 0 must be empty, got {entries[0]!r}")
    names = []
    seen = set()
    for idx in range(1, shader_count):  # shader 0 skipped (enforced empty above)
        entry = entries[idx]
        if b"/" not in entry:
            raise TextureError(f"level: shader {idx} has no slash separator: {entry!r}")
        family, tex_part = entry.split(b"/", 1)
        if not family:
            raise TextureError(f"level: shader {idx} has an empty family: {entry!r}")
        for tok in tex_part.split(b","):
            name = normalize_name(tok, f"level shader {idx}")
            if name not in seen:
                seen.add(name)
                names.append(name)
    if not names:
        raise TextureError("level: shader table lists no textures")
    return shader_count, names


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
    markers = []
    for line in log_text.splitlines():
        m = MARKER_LINE_RE.match(line)
        if m:
            markers.append((m.group(1) or "").strip())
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


def validate_log(log_path: Path, shader_count: int, names: list, mode=None):
    """Validate one log. mode None infers from begin; else 'native' or 'r4'."""
    markers = extract_markers(log_path.read_text(encoding="utf-8", errors="replace"))
    if not markers:
        raise TextureError(f"no LEVELTEX markers in {log_path}")

    total = len(names)
    state = "begin"
    begin_seen = ready_seen = unload_seen = False
    images = []
    sum_mips = 0
    sum_bytes = 0
    for m in markers:
        tok = m.split()
        if not tok:
            raise TextureError("empty LEVELTEX marker")
        if tok[0] == "error" or "error" in tok:
            raise TextureError(f"LEVELTEX error marker: {m}")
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
            state = "unload"
        elif tok[0] == "unload":
            if state != "unload" or not ready_seen:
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
    return {"mode": mode, "shaders": shader_count, "textures": total,
            "aniso": PINNED_ANISO, "bias": float(PINNED_BIAS),
            "sumMipCount": sum_mips, "sumActiveBytes": sum_bytes,
            "images": images}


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


def main(argv=None):
    ap = argparse.ArgumentParser(description="Offline LEVELTEX validator (CPU, stdlib only).")
    ap.add_argument("--level-dir", required=True, type=Path, help="dir with the level source file")
    ap.add_argument("--log", required=True, type=Path, help="engine log with LEVELTEX markers (native log when paired)")
    ap.add_argument("--other-log", type=Path, default=None, help="second log (r4) for pair validation; pair is native then r4")
    ap.add_argument("--output", type=Path, default=None, help="optional JSON report path")
    args = ap.parse_args(argv)
    try:
        shader_count, names = parse_shader_table(args.level_dir)
        if args.other_log is not None:
            native = validate_log(args.log, shader_count, names, "native")
            r4 = validate_log(args.other_log, shader_count, names, "r4")
            compare_pair(native, r4)
            report = {"level": {"shaders": shader_count, "uniqueTextures": len(names)},
                      "pair": {"order": "native,r4", "match": True},
                      "logs": [native, r4]}
            print(f"pair native,r4 shaders={shader_count} textures={len(names)} "
                  f"sumMips={native['sumMipCount']} sumBytes={native['sumActiveBytes']}")
        else:
            single = validate_log(args.log, shader_count, names)
            report = {"level": {"shaders": shader_count, "uniqueTextures": len(names)},
                      "pair": None, "logs": [single]}
            print(f"mode={single['mode']} shaders={shader_count} textures={len(names)} "
                  f"sumMips={single['sumMipCount']} sumBytes={single['sumActiveBytes']}")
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

#!/usr/bin/env python3
"""Offline N6.4 save-slot, BC3 thumbnail, and reload verifier (Vulkan live).

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only.
N64Check2 correction: Gemini 4 Hydrogen (Medium), December 2026.
N64Check3 update: Gemini 4 Hydrogen (Medium), December 2026.
Pinned vulkan-native baseline: d42c2df5f.

Reused/ported credits:
- Portable FNV-1a64 helpers, bounded read caps, and pathless JSON sanitization
  modeled on tools/vulkan_research/check_flat_cordon.py and
  tools/vulkan_research/check_inventory.py (Author: Gemini 4 Hydrogen (Medium)),
  with stock FNV-1a64 ported from tools/renderer_research/level_ui/level_ui.py
  (Author: Mistral Vibe).
- Multi-generation R5VK startup/reload/unload/serial balance and route CSV
  verification modeled on tools/vulkan_research/check_reload_cycles.py
  (Author: Gemini 4 Hydrogen (Medium)) and
  tools/vulkan_research/check_world_window.py (Author: Gemini 4 Hydrogen (Medium)).
- LEVELTORCH verification modeled on tools/renderer_research/level_action/level_action.py
  (Author: MiMo-V2.6-Pro) and tools/vulkan_research/check_hands_cordon.py
  (Author: MiMo-V2.6-Pro, completed by Gemini 4 Hydrogen (Medium)).

Usage:
    py -3.11 -B check_save_slot.py RUN_DIR [--repeat RUN_DIR]
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

# ---------------------------------------------------------------- constants & caps

PINNED_VULKAN_NATIVE_SHA = "d42c2df5f"

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1
EMPTY_FNV1A64_HEX = "cbf29ce484222325"

EXPECTED_LEVEL = "l01_escape"
INITIAL_SAVE_STEM = "test"
INITIAL_SAVE_FILE_NAME = "test.sav"
SAVE_SLOT_STEM = "vkn64slot"
SAVE_FILE_NAME = "vkn64slot.sav"
DDS_FILE_NAME = "vkn64slot.dds"
REPLAY_NAME = "n64-save.imr"
REPLAY_NEXT_FLAG = "-vk_replay_next"
REPLAY_NEXT_VALUE = r"immersion_replay\n64-reloaded.imr"

ALIFE_SAVE_TAG = 0
ALIFE_VERSION = 10
ZSTD_MAGIC = b"\x28\xb5\x2f\xfd"
FIXED_DT_MS = 10

# SHA-256 of LF-normalized committed fixtures under tools/vulkan_research/save/.
EXPECTED_SAVE_INPUT_HASHES = {
    "n64-save.imr": "4e4a15757602392563bf4cacce696c7b3ec1b252042cff132c5980f3e9d4ed8d",
    "n64-reloaded.imr": "7e3094a0080f7b302e7293713e990047787fe9da020d4f4c1517122c8d70283c",
    "n64-load.ltx": "a9bc2cd7c5c35a332e344d6f409b9ca427a91c7c4b94c6b3fc2ea4c7cca9ebdd",
}

SRC_WIDTH = 2560
SRC_HEIGHT = 1440
SRC_RGBA_BYTES = SRC_WIDTH * SRC_HEIGHT * 4
THUMB_SIZE = 768
BC3_BLOCK_DIM = 4
BC3_BLOCK_BYTES = 16
THUMB_BLOCKS_PER_SIDE = THUMB_SIZE // BC3_BLOCK_DIM  # 192
THUMB_PAYLOAD_BYTES = THUMB_BLOCKS_PER_SIDE * THUMB_BLOCKS_PER_SIDE * BC3_BLOCK_BYTES  # 589824

# Conservative BC3 thumbnail quality thresholds against resized 2560x1440 RGBA8 source.
MAX_THUMB_MAE = 15.0
MIN_THUMB_PSNR_DB = 24.0
MIN_IMAGE_STD = 2.0
MIN_IMAGE_RANGE = 16

MAX_LOG_BYTES = 256 * 1024 * 1024
MAX_RUN_JSON_BYTES = 1024 * 1024
MAX_ROUTE_BYTES = 64 * 1024 * 1024
MAX_SAV_BYTES = 64 * 1024 * 1024
MAX_DDS_BYTES = 4 * 1024 * 1024
MAX_VKUIDIAG_ROWS = 128
MAX_GALAXY_NOTICES = 3
MAX_SAVE_MARKER_DEV_DELTA = 16

REQUIRED_RUN_FLAGS = frozenset({
    "-renderer_r5_vk",
    "-vk_validation",
    "-vk_world",
    "-vk_textures",
    "-vk_surface",
    "-vk_live",
    "-level_ui",
    "-level_hands",
    "-immersion_reference",
    "-immersion_sim",
    "-immersion_replay",
})

REQUIRED_ROUTE_COLUMNS = (
    "route_idx",
    "replay_frame",
    "play_frame",
    "flash",
    "marker",
    "script_t_ms",
    "dev_frame",
    "dev_time_ms",
    "level",
    "actor_x",
    "actor_y",
    "actor_z",
)

UINT = r"(?:0|[1-9][0-9]*)"
INT = r"-?(?:0|[1-9][0-9]*)"
FLOAT = r"-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?"
HEX16 = r"[0-9a-f]{16}"
SHA256_RE = re.compile(r"^[0-9a-fA-F]{64}$")

LOG_PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] (?:\[\d+\] )?")

FORBIDDEN_LOG_RE = re.compile(
    r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|"
    r"R5VK game validation error|R5VK game failed:|R5VK game device teardown reported failure|"
    r"LEVELUI error|LEVELIVE error|LEVELTORCH error|VKUI error|VKSAVE error|"
    r"VKUIDIAG error|VKUIDRAW error|immersion_replay: error|Cannot find saved game"
)
ALLOWED_LOADER_WARNING = re.compile(
    r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? "
    r"does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*"
)

RE_LOADED_SAVE = re.compile(r"\* Game (\S+) is successfully loaded from file '([^']*)'")
RE_SAVED_SAVE = re.compile(r"\* Game (\S+) is successfully saved to file '([^']*)'")
RE_VKSAVE_REQ = re.compile(rf"VKSAVE request dev=({UINT})$")
RE_VKSAVE_THUMB = re.compile(
    rf"VKSAVE thumbnail dev=({UINT}) width=({UINT}) height=({UINT}) size=({UINT}) "
    rf"source=({HEX16}) dds=({HEX16}) bytes=({UINT})$"
)
RE_VKREPLAY_CONT = re.compile(rf"VKREPLAY continuation dev=({UINT})$")
RE_VKUIDIAG = re.compile(
    rf"VKUIDIAG dev=({UINT}) registered=([01]) draws=({UINT}) logged=({UINT})$"
)
RE_VKUIDRAW = re.compile(
    rf"VKUIDRAW dev=({UINT}) ord=({UINT}) digest=({HEX16}) name=({HEX16}) image=({HEX16})$"
)
RE_LEVELUI = re.compile(
    rf"LEVELUI ({UINT}) (game|menu) ({UINT}) ({UINT}) ({UINT}) ({HEX16}) ({UINT}) ({HEX16}) ([01])$"
)
RE_LEVELTORCH = re.compile(
    rf"LEVELTORCH ({UINT}) ({UINT}) ({UINT}) ({UINT}) ([01])$"
)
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


# ---------------------------------------------------------------- helpers

def require(condition: bool, reason: str) -> None:
    if not condition:
        raise ValueError(reason)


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


def _valid_sha256(value: object, label: str) -> str:
    require(isinstance(value, str) and SHA256_RE.fullmatch(value) is not None, f"{label}: invalid SHA256")
    return value.lower()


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


def _parse_counters(text: str, prefix: str) -> dict[str, int]:
    matches = re.findall(re.escape(prefix) + r"([^\r\n]+)", text)
    require(len(matches) == 1, f"expected single {prefix.strip()} line, found {len(matches)}")
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", matches[0])}


def _dist3(a: tuple[float, float, float], b: tuple[float, float, float]) -> float:
    return math.sqrt((b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2 + (b[2] - a[2]) ** 2)


# ---------------------------------------------------------------- DDS / BC3 & SAV validation

def parse_bc3_dds(dds_bytes: bytes) -> tuple[bytes, dict]:
    """Validate 768x768 single-mip DXT5/BC3 DDS header and return (payload, info)."""
    require(len(dds_bytes) >= 128, "DDS smaller than 128-byte header")
    require(dds_bytes[:4] == b"DDS ", "DDS magic mismatch")

    (
        dw_size,
        dw_flags,
        dw_height,
        dw_width,
        _dw_pitch,
        _dw_depth,
        dw_mipmap_count,
    ) = struct.unpack_from("<7I", dds_bytes, 4)

    require(dw_size == 124, f"DDS dwSize {dw_size} != 124")
    required_flags = 0x1 | 0x2 | 0x4 | 0x1000  # CAPS | HEIGHT | WIDTH | PIXELFORMAT
    require((dw_flags & required_flags) == required_flags, "DDS missing required header flags")
    require(dw_width == THUMB_SIZE and dw_height == THUMB_SIZE, f"DDS dimensions {dw_width}x{dw_height} != {THUMB_SIZE}x{THUMB_SIZE}")
    if dw_flags & 0x20000:  # DDSD_MIPMAPCOUNT
        require(dw_mipmap_count == 1, f"DDS mipmap count {dw_mipmap_count} != 1")
    else:
        require(dw_mipmap_count in (0, 1), f"DDS mipmap count {dw_mipmap_count} not 0 or 1")

    pf_size, pf_flags, pf_fourcc = struct.unpack_from("<2I4s", dds_bytes, 76)
    require(pf_size == 32, f"DDS pfSize {pf_size} != 32")
    require((pf_flags & 0x4) != 0, "DDS pixel format missing DDPF_FOURCC")

    dw_caps = struct.unpack_from("<I", dds_bytes, 108)[0]
    require((dw_caps & 0x1000) != 0, "DDS missing DDSCAPS_TEXTURE")

    if pf_fourcc == b"DXT5":
        header_len = 128
        fmt_label = "DXT5"
    elif pf_fourcc == b"DX10":
        require(len(dds_bytes) >= 148, "DDS DX10 header truncated")
        dxgi_format, res_dim, _misc_flag, array_size, _misc_flags2 = struct.unpack_from("<5I", dds_bytes, 128)
        require(dxgi_format in (77, 78), f"DDS DX10 format {dxgi_format} is not BC3_UNORM(_SRGB)")
        require(res_dim == 3, f"DDS DX10 resourceDimension {res_dim} != Texture2D(3)")
        require(array_size == 1, f"DDS DX10 arraySize {array_size} != 1")
        header_len = 148
        fmt_label = f"DX10(dxgi={dxgi_format})"
    else:
        raise ValueError(f"DDS FourCC {pf_fourcc!r} is not DXT5 or DX10")

    payload = dds_bytes[header_len:]
    require(
        len(payload) == THUMB_PAYLOAD_BYTES,
        f"DDS payload bytes {len(payload)} != expected {THUMB_PAYLOAD_BYTES}",
    )
    return payload, {"format": fmt_label, "header_bytes": header_len, "payload_bytes": len(payload)}


def parse_alife_save(sav_bytes: bytes) -> dict:
    """Validate OGSR ALife save header (LE u32 0, 10, uncompressed_size > 0) + ZSTD magic/payload."""
    require(len(sav_bytes) > 16, f"{SAVE_FILE_NAME}: truncated save ({len(sav_bytes)} bytes)")
    tag, version, uncompressed_size = struct.unpack_from("<3I", sav_bytes, 0)
    require(tag == ALIFE_SAVE_TAG, f"{SAVE_FILE_NAME}: header tag {tag} != {ALIFE_SAVE_TAG}")
    require(version == ALIFE_VERSION, f"{SAVE_FILE_NAME}: ALIFE_VERSION {version} != {ALIFE_VERSION}")
    require(uncompressed_size > 0, f"{SAVE_FILE_NAME}: uncompressed size must be positive")
    require(sav_bytes[12:16] == ZSTD_MAGIC, f"{SAVE_FILE_NAME}: missing ZSTD magic")
    compressed_payload_bytes = len(sav_bytes) - 12
    require(compressed_payload_bytes > 4, f"{SAVE_FILE_NAME}: empty ZSTD payload")
    return {
        "alife_version": version,
        "uncompressed_bytes": uncompressed_size,
        "compressed_bytes": compressed_payload_bytes,
    }


def decode_bc3_blocks(payload: bytes, width: int = THUMB_SIZE, height: int = THUMB_SIZE) -> np.ndarray:
    """Decode BC3/DXT5 blocks into an (H, W, 4) uint8 RGBA array using numpy."""
    bx = width // BC3_BLOCK_DIM
    by = height // BC3_BLOCK_DIM
    expected = bx * by * BC3_BLOCK_BYTES
    require(len(payload) == expected, f"BC3 payload {len(payload)} != {expected}")

    raw = np.frombuffer(payload, dtype=np.uint8).reshape(by, bx, 16)

    # --- Alpha block (bytes 0..7) ---
    a0 = raw[:, :, 0].astype(np.int32)
    a1 = raw[:, :, 1].astype(np.int32)
    a_lut = np.zeros((by, bx, 8), dtype=np.int32)
    a_lut[:, :, 0] = a0
    a_lut[:, :, 1] = a1

    gt = a0 > a1
    for k in range(2, 8):
        val_gt = ((8 - k) * a0 + (k - 1) * a1) // 7
        if k <= 5:
            val_le = ((6 - k) * a0 + (k - 1) * a1) // 5
        elif k == 6:
            val_le = 0
        else:
            val_le = 255
        a_lut[:, :, k] = np.where(gt, val_gt, val_le)

    abits = np.zeros((by, bx), dtype=np.uint64)
    for byte_i in range(6):
        abits |= raw[:, :, 2 + byte_i].astype(np.uint64) << (8 * byte_i)

    a_idx = np.empty((by, bx, 16), dtype=np.int32)
    for p in range(16):
        a_idx[:, :, p] = ((abits >> (3 * p)) & 0x7).astype(np.int32)

    alpha = np.take_along_axis(a_lut, a_idx, axis=2).astype(np.uint8)

    # --- Color block (bytes 8..15) ---
    c0 = raw[:, :, 8].astype(np.uint16) | (raw[:, :, 9].astype(np.uint16) << 8)
    c1 = raw[:, :, 10].astype(np.uint16) | (raw[:, :, 11].astype(np.uint16) << 8)

    def _rgb565(c: np.ndarray) -> np.ndarray:
        r = ((c >> 11) & 0x1F).astype(np.int32)
        g = ((c >> 5) & 0x3F).astype(np.int32)
        b = (c & 0x1F).astype(np.int32)
        r = (r << 3) | (r >> 2)
        g = (g << 2) | (g >> 4)
        b = (b << 3) | (b >> 2)
        return np.stack((r, g, b), axis=-1)

    rgb0 = _rgb565(c0)
    rgb1 = _rgb565(c1)
    c_lut = np.empty((by, bx, 4, 3), dtype=np.int32)
    c_lut[:, :, 0, :] = rgb0
    c_lut[:, :, 1, :] = rgb1
    c_lut[:, :, 2, :] = (2 * rgb0 + rgb1) // 3
    c_lut[:, :, 3, :] = (rgb0 + 2 * rgb1) // 3

    cbits = (
        raw[:, :, 12].astype(np.uint32)
        | (raw[:, :, 13].astype(np.uint32) << 8)
        | (raw[:, :, 14].astype(np.uint32) << 16)
        | (raw[:, :, 15].astype(np.uint32) << 24)
    )
    c_idx = np.empty((by, bx, 16), dtype=np.int32)
    for p in range(16):
        c_idx[:, :, p] = ((cbits >> (2 * p)) & 0x3).astype(np.int32)

    rgb = np.take_along_axis(c_lut, c_idx[:, :, :, None], axis=2).astype(np.uint8)

    rgba_tiles = np.concatenate((rgb, alpha[:, :, :, None]), axis=-1)  # (by, bx, 16, 4)
    rgba_tiles = rgba_tiles.reshape(by, bx, 4, 4, 4).transpose(0, 2, 1, 3, 4)
    return rgba_tiles.reshape(height, width, 4)


def _check_nonempty_nonflat(arr: np.ndarray, label: str) -> dict:
    rgb = arr[:, :, :3]
    std = float(np.std(rgb))
    vmin = int(np.min(rgb))
    vmax = int(np.max(rgb))
    vrange = vmax - vmin
    require(vmax > 0, f"{label}: all-zero RGB image")
    require(std >= MIN_IMAGE_STD and vrange >= MIN_IMAGE_RANGE, f"{label}: flat image (std={std:.3f}, range={vrange})")
    return {"std": round(std, 4), "min": vmin, "max": vmax, "range": vrange}


def _compare_thumbnail(src_rgba: bytes, dds_rgba: np.ndarray) -> dict:
    require(len(src_rgba) == SRC_RGBA_BYTES, f"source rgba size {len(src_rgba)} != {SRC_RGBA_BYTES}")
    src_arr = np.frombuffer(src_rgba, dtype=np.uint8).reshape(SRC_HEIGHT, SRC_WIDTH, 4)
    src_alpha = src_arr[:, :, 3]
    dds_alpha = dds_rgba[:, :, 3]
    require(bool(np.all(src_alpha == 255)), f"source_rgba: non-opaque alpha (min={int(np.min(src_alpha))})")
    require(bool(np.all(dds_alpha == 255)), f"dds_decoded: non-opaque alpha (min={int(np.min(dds_alpha))})")
    src_stats = _check_nonempty_nonflat(src_arr, "source_rgba")
    dds_stats = _check_nonempty_nonflat(dds_rgba, "dds_decoded")

    resized = np.asarray(
        Image.fromarray(src_arr, mode="RGBA").resize((THUMB_SIZE, THUMB_SIZE), Image.Resampling.BILINEAR),
        dtype=np.uint8,
    )
    diff = resized[:, :, :3].astype(np.float64) - dds_rgba[:, :, :3].astype(np.float64)
    mae = float(np.mean(np.abs(diff)))
    mse = float(np.mean(diff * diff))
    psnr = float("inf") if mse == 0.0 else 20.0 * math.log10(255.0 / math.sqrt(mse))
    require(mae <= MAX_THUMB_MAE, f"thumbnail MAE {mae:.3f} > {MAX_THUMB_MAE}")
    require(psnr >= MIN_THUMB_PSNR_DB, f"thumbnail PSNR {psnr:.3f}dB < {MIN_THUMB_PSNR_DB}dB")

    return {
        "mae": round(mae, 4),
        "psnr_db": round(psnr, 4) if math.isfinite(psnr) else 999.0,
        "source_stats": src_stats,
        "dds_stats": dds_stats,
    }


# ---------------------------------------------------------------- run.json & routes

def _check_run_json(run_dir: Path) -> tuple[dict, str]:
    raw = _read_bounded(run_dir / "run.json", MAX_RUN_JSON_BYTES, "run.json")
    data = json.loads(raw.decode("utf-8"))
    require(isinstance(data, dict), "run.json is not a JSON object")
    require(data.get("exit") == 0, "run.json exit != 0")
    require(data.get("expected", 0) == 0, "run.json expected != 0")
    require(data.get("restored") is True, "run.json restored is not true")
    require(not data.get("windowError"), "run.json windowError present")

    args_str = data.get("args")
    require(isinstance(args_str, str) and bool(args_str.strip()), "run.json missing args")
    tokens = args_str.split()
    missing = sorted(REQUIRED_RUN_FLAGS - set(tokens))
    require(not missing, f"run.json missing flags: {' '.join(missing)}")

    replay_idx = tokens.index("-immersion_replay")
    require(replay_idx + 1 < len(tokens), "run.json -immersion_replay missing value")
    replay_name = Path(tokens[replay_idx + 1].replace("\\", "/")).name
    require(replay_name == REPLAY_NAME, f"run.json replay {replay_name!r} != {REPLAY_NAME!r}")

    next_flag_count = tokens.count(REPLAY_NEXT_FLAG)
    require(next_flag_count == 1, f"run.json expected 1 {REPLAY_NEXT_FLAG}, found {next_flag_count}")
    next_idx = tokens.index(REPLAY_NEXT_FLAG)
    require(next_idx + 1 < len(tokens), f"run.json {REPLAY_NEXT_FLAG} missing value")
    replay_next = tokens[next_idx + 1]
    require(
        replay_next == REPLAY_NEXT_VALUE,
        f"run.json {REPLAY_NEXT_FLAG} {replay_next!r} != {REPLAY_NEXT_VALUE!r}",
    )

    test_sav_sha = _valid_sha256(data.get("testSavSha256"), "run.json testSavSha256")

    slot_hashes_raw = data.get("slotHashes")
    require(isinstance(slot_hashes_raw, dict), "run.json slotHashes missing or not an object")
    require(
        set(slot_hashes_raw.keys()) == {SAVE_FILE_NAME, DDS_FILE_NAME},
        f"run.json slotHashes must bind exactly {SAVE_FILE_NAME} and {DDS_FILE_NAME}",
    )
    slot_hashes = {
        SAVE_FILE_NAME: _valid_sha256(slot_hashes_raw[SAVE_FILE_NAME], f"slotHashes[{SAVE_FILE_NAME}]"),
        DDS_FILE_NAME: _valid_sha256(slot_hashes_raw[DDS_FILE_NAME], f"slotHashes[{DDS_FILE_NAME}]"),
    }

    save_inputs_raw = data.get("saveInputs")
    require(isinstance(save_inputs_raw, list), "run.json saveInputs missing or not a list")
    require(
        len(save_inputs_raw) == len(EXPECTED_SAVE_INPUT_HASHES),
        f"run.json saveInputs count {len(save_inputs_raw)} != {len(EXPECTED_SAVE_INPUT_HASHES)}",
    )
    seen_inputs: dict[str, str] = {}
    for idx, entry in enumerate(save_inputs_raw):
        require(isinstance(entry, dict), f"run.json saveInputs[{idx}] not an object")
        fname = entry.get("file")
        require(isinstance(fname, str) and fname in EXPECTED_SAVE_INPUT_HASHES, f"unexpected saveInput {fname!r}")
        require(fname not in seen_inputs, f"duplicate saveInput {fname!r}")
        fsha = _valid_sha256(entry.get("sha256"), f"saveInputs[{fname}].sha256")
        expected_sha = EXPECTED_SAVE_INPUT_HASHES[fname]
        require(fsha == expected_sha, f"saveInput {fname} sha256 mismatch")
        seen_inputs[fname] = fsha

    return {
        "replay": replay_name,
        "replay_next": replay_next,
        "flag_count": len(tokens),
        "test_sav_sha256": test_sav_sha,
        "slot_hashes": slot_hashes,
        "save_inputs": seen_inputs,
    }, sha256_hex(raw)


def _load_route(run_dir: Path, pattern: str, label: str) -> dict:
    matches = sorted(run_dir.glob(pattern))
    require(len(matches) == 1, f"{label}: expected 1 {pattern} file, found {len(matches)}")
    raw = _read_bounded(matches[0], MAX_ROUTE_BYTES, label)
    text = raw.decode("utf-8", errors="strict")
    reader = csv.DictReader(text.splitlines())
    fields = reader.fieldnames or []
    for col in REQUIRED_ROUTE_COLUMNS:
        require(col in fields, f"{label}: missing column {col}")
    rows = list(reader)
    require(len(rows) > 0, f"{label}: empty route csv")

    parsed_rows = []
    seen_play = False
    for idx, r in enumerate(rows):
        require(None not in r and all(r.get(c) is not None for c in REQUIRED_ROUTE_COLUMNS), f"{label}: row {idx} column mismatch")
        require(r["level"] == EXPECTED_LEVEL, f"{label}: row {idx} level != {EXPECTED_LEVEL}")
        require(re.fullmatch(UINT, r["route_idx"]) is not None, f"{label}: row {idx} invalid route_idx")
        require(re.fullmatch(UINT, r["replay_frame"]) is not None, f"{label}: row {idx} invalid replay_frame")
        require(re.fullmatch(INT, r["play_frame"]) is not None, f"{label}: row {idx} invalid play_frame")
        require(r["flash"] in ("0", "1"), f"{label}: row {idx} invalid flash")
        require(re.fullmatch(FLOAT, r["script_t_ms"]) is not None, f"{label}: row {idx} invalid script_t_ms")
        require(re.fullmatch(UINT, r["dev_frame"]) is not None, f"{label}: row {idx} invalid dev_frame")
        require(re.fullmatch(UINT, r["dev_time_ms"]) is not None, f"{label}: row {idx} invalid dev_time_ms")

        route_idx = int(r["route_idx"])
        replay_frame = int(r["replay_frame"])
        play_frame = int(r["play_frame"])
        is_flash = r["flash"] == "1"
        script_t_ms = float(r["script_t_ms"])
        dev_frame = int(r["dev_frame"])
        dev_time_ms = int(r["dev_time_ms"])
        marker = (r.get("marker") or "").strip()

        require(route_idx == idx, f"{label}: row {idx} route_idx {route_idx} != {idx}")
        require(replay_frame == idx, f"{label}: row {idx} replay_frame {replay_frame} != {idx}")

        if is_flash:
            require(not seen_play, f"{label}: row {idx} flash after playback")
            require(play_frame == -1, f"{label}: row {idx} flash play_frame != -1")
            require(script_t_ms == -1.0, f"{label}: row {idx} flash script_t_ms != -1")
            require(marker == "flash", f"{label}: row {idx} flash row missing flash marker")
        else:
            seen_play = True
            require(marker != "flash", f"{label}: row {idx} non-flash row carries flash marker")
            expected_t = play_frame * FIXED_DT_MS
            require(abs(script_t_ms - expected_t) <= 1e-6, f"{label}: row {idx} script_t_ms {script_t_ms} != {expected_t}")

        pos = (float(r["actor_x"]), float(r["actor_y"]), float(r["actor_z"]))
        require(all(math.isfinite(c) for c in pos), f"{label}: row {idx} non-finite actor position")

        parsed_rows.append({
            "play_frame": play_frame,
            "flash": is_flash,
            "marker": marker,
            "dev_frame": dev_frame,
            "dev_time_ms": dev_time_ms,
            "pos": pos,
        })

    for a, b in zip(parsed_rows, parsed_rows[1:]):
        require(b["dev_frame"] == a["dev_frame"] + 1, f"{label}: non-contiguous dev_frame {a['dev_frame']}->{b['dev_frame']}")
        require(b["dev_time_ms"] == a["dev_time_ms"] + FIXED_DT_MS, f"{label}: non-contiguous dev_time_ms {a['dev_time_ms']}->{b['dev_time_ms']}")

    non_flash = [r for r in parsed_rows if not r["flash"]]
    require(len(non_flash) > 1, f"{label}: missing non-flash rows")
    play_frames = [r["play_frame"] for r in non_flash]
    require(play_frames == list(range(len(non_flash))), f"{label}: non-contiguous play_frame")

    markers = {}
    marker_order = []
    for r in non_flash:
        m = r["marker"]
        if m:
            require(m not in markers, f"{label}: duplicate marker {m}")
            markers[m] = {
                "play_frame": r["play_frame"],
                "dev_frame": r["dev_frame"],
                "pos": r["pos"],
            }
            marker_order.append(m)

    end_r = non_flash[-1]
    return {
        "rows": len(parsed_rows),
        "non_flash": len(non_flash),
        "first_dev": parsed_rows[0]["dev_frame"],
        "last_dev": parsed_rows[-1]["dev_frame"],
        "play_dev_pairs": [(r["dev_frame"], r["play_frame"]) for r in non_flash],
        "markers": markers,
        "marker_order": marker_order,
        "end_play": end_r["play_frame"],
        "end_pos": end_r["pos"],
        "sha256": sha256_hex(raw),
    }


def _check_routes(run_dir: Path) -> dict:
    save_route = _load_route(run_dir, "n64-save*.route.csv", "save_route")
    reload_route = _load_route(run_dir, "n64-reloaded*.route.csv", "reloaded_route")

    require(
        reload_route["first_dev"] > save_route["last_dev"],
        "reloaded route dev_frame does not follow save route dev_frame",
    )

    for m in ("baseline", "saving", "departed"):
        require(m in save_route["markers"], f"save_route missing marker {m}")
    pb = save_route["markers"]["baseline"]["play_frame"]
    ps = save_route["markers"]["saving"]["play_frame"]
    pd = save_route["markers"]["departed"]["play_frame"]
    require(pb < ps < pd, f"save_route marker order invalid: {pb}, {ps}, {pd}")

    require("restored" in reload_route["markers"], "reloaded_route missing marker restored")
    pr = reload_route["markers"]["restored"]["play_frame"]
    require(reload_route["end_play"] > pr, "reloaded_route has no frames after restored")

    pos_b = save_route["markers"]["baseline"]["pos"]
    pos_s = save_route["markers"]["saving"]["pos"]
    pos_d = save_route["markers"]["departed"]["pos"]
    pos_r = reload_route["markers"]["restored"]["pos"]
    pos_end = reload_route["end_pos"]

    disp_save = _dist3(pos_b, pos_s)
    disp_depart = _dist3(pos_s, pos_d)
    disp_reload_delta = _dist3(pos_s, pos_r)
    disp_after_reload = _dist3(pos_r, pos_end)

    require(disp_save > 1.0, f"baseline->saving displacement {disp_save:.4f}m <= 1.0m")
    require(disp_depart > 1.0, f"saving->departed displacement {disp_depart:.4f}m <= 1.0m")
    require(disp_reload_delta <= 0.15, f"saving->restored error {disp_reload_delta:.4f}m > 0.15m")
    require(disp_after_reload > 0.5, f"restored->end displacement {disp_after_reload:.4f}m <= 0.5m")

    return {
        "save_route": save_route,
        "reloaded_route": reload_route,
        "displacements_m": {
            "baseline_to_saving": round(disp_save, 4),
            "saving_to_departed": round(disp_depart, 4),
            "saving_to_restored": round(disp_reload_delta, 4),
            "restored_to_end": round(disp_after_reload, 4),
        },
    }


# ---------------------------------------------------------------- game.log parsing & checks

def _find_line_marker(stripped_lines: list[str], marker: str, start_idx: int) -> int:
    for idx in range(start_idx, len(stripped_lines)):
        if marker in stripped_lines[idx]:
            return idx
    return -1


def _check_log_lifecycle_and_runtime(text: str) -> dict:
    require(not FORBIDDEN_LOG_RE.search(text), "forbidden/fatal/error marker in game.log")
    notices = re.findall(r"R5VK game validation warning: (.*)", text)
    require(len(notices) <= MAX_GALAXY_NOTICES, f"too many validation warnings ({len(notices)})")
    for notice in notices:
        require(ALLOWED_LOADER_WARNING.fullmatch(notice) is not None, "unexpected validation warning in game.log")

    raw_lines = text.splitlines()
    stripped_lines = [LOG_PREFIX_RE.sub("", line).strip() for line in raw_lines]

    startup_markers = (
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation",
        "R5VK game ready ",
        "R5VK game device ready extent=2560x1440 validation=1",
        "R5VK live start frame=",
        "R5VK game first UI present ",
        "R5VK game first present ",
    )
    cur_idx = 0
    for marker in startup_markers:
        if marker != "R5VK live start frame=":
            count = sum(1 for ln in stripped_lines if marker in ln)
            require(count == 1, f"expected 1 startup marker {marker!r}, got {count}")
        found = _find_line_marker(stripped_lines, marker, cur_idx)
        require(found != -1, f"missing or unordered startup marker {marker!r}")
        cur_idx = found + 1
    require("slots=2 validation=1" in text, "missing slots=2 validation=1")

    live_starts = re.findall(r"R5VK live start frame=(\d+)", text)
    require(len(live_starts) == 2, f"expected 2 R5VK live start lines, got {len(live_starts)}")

    # Parse all save/load lines using 1-based line numbers.
    loaded_saves = []
    saved_saves = []
    for lineno, stripped in enumerate(stripped_lines, 1):
        m_load = RE_LOADED_SAVE.search(stripped)
        if m_load:
            loaded_saves.append({
                "lineno": lineno,
                "save_name": m_load.group(1),
                "file": Path(m_load.group(2).replace("\\", "/")).name,
            })
        m_save = RE_SAVED_SAVE.search(stripped)
        if m_save:
            saved_saves.append({
                "lineno": lineno,
                "save_name": m_save.group(1),
                "file": Path(m_save.group(2).replace("\\", "/")).name,
            })

    # Generation 1 & 2 lifecycle in order (line-index based, 0-based internally -> 1-based lineno).
    gen_line_ranges: dict[int, tuple[int, int]] = {}
    gen1_milestone_lines: dict[str, int] = {}
    gen2_milestone_lines: dict[str, int] = {}

    for gen in (1, 2):
        markers = []
        if gen > 1:
            markers.append("R5VK live start frame=")
        markers.extend([
            "is successfully loaded from file ",
            f"R5VK level_Load level={EXPECTED_LEVEL}",
            f"R5VK world staged generation={gen}",
            f"R5VK textures begin generation={gen}",
            f"R5VK textures ready generation={gen}",
            f"R5VK surface ready generation={gen}",
            f"R5VK surface begin generation={gen}",
            f"R5VK world loaded level={EXPECTED_LEVEL} generation={gen}",
            "R5VK live entering object creation",
            "- Game configuring : Started",
            "- Game configuring : Finished",
        ])
        if gen == 1:
            markers.extend([
                "immersion_replay: marker baseline ",
                "immersion_replay: marker saving ",
                "is successfully saved to file ",
                "immersion_replay: marker departed ",
                "immersion_replay: done ",
                "VKREPLAY continuation dev=",
                "R5VK live disconnect pending_start=1 frame=",
            ])
        else:
            markers.extend([
                "immersion_replay: marker restored ",
                "immersion_replay: done ",
            ])
        markers.extend([
            "- Disconnect",
            "~ ObjectResources unload...",
            "~ ObjectResources unload completed!",
            f"R5VK world unloaded generation={gen}",
            "LEVELTEX unload ",
            "R5VK level_Unload frame=",
        ])

        gen_start_idx = cur_idx
        for marker in markers:
            found = _find_line_marker(stripped_lines, marker, cur_idx)
            require(found != -1, f"cycle {gen} missing or unordered marker {marker!r}")
            lineno = found + 1
            if gen == 1:
                if marker == "is successfully loaded from file ":
                    gen1_milestone_lines["loaded"] = lineno
                elif marker == "immersion_replay: marker baseline ":
                    gen1_milestone_lines["baseline"] = lineno
                elif marker == "immersion_replay: marker saving ":
                    gen1_milestone_lines["saving"] = lineno
                elif marker == "is successfully saved to file ":
                    gen1_milestone_lines["saved"] = lineno
                elif marker == "immersion_replay: marker departed ":
                    gen1_milestone_lines["departed"] = lineno
                elif marker == "immersion_replay: done ":
                    gen1_milestone_lines["done"] = lineno
                elif marker == "R5VK live disconnect pending_start=1 frame=":
                    gen1_milestone_lines["pending_start"] = lineno
                elif marker == "- Disconnect":
                    gen1_milestone_lines["disconnect"] = lineno
            else:
                if marker == "is successfully loaded from file ":
                    gen2_milestone_lines["loaded"] = lineno
            cur_idx = found + 1
        gen_line_ranges[gen] = (gen_start_idx + 1, cur_idx)

    require(len(re.findall(rf"R5VK world loaded level={EXPECTED_LEVEL} generation=\d+", text)) == 2, "world loaded count != 2")
    require(len(re.findall(r"R5VK world unloaded generation=\d+", text)) == 2, "world unloaded count != 2")
    require(len(re.findall(r"LEVELTEX unload \d+", text)) == 2, "LEVELTEX unload count != 2")
    require(len(re.findall(r"- Disconnect\b", text)) == 2, "Disconnect count != 2")
    require(len(re.findall(r"R5VK level_Unload frame=", text)) == 2, "level_Unload count != 2")

    # Verify save and load log markers (alife_storage_manager.cpp: m_save_name includes .sav).
    require(len(saved_saves) == 1, f"expected 1 saved-save log line, got {len(saved_saves)}")
    saved = saved_saves[0]
    require(
        saved["save_name"] == SAVE_FILE_NAME and saved["file"] == SAVE_FILE_NAME,
        f"saved save {saved['save_name']!r}/{saved['file']!r} does not bind {SAVE_FILE_NAME!r}",
    )
    require(
        gen1_milestone_lines["baseline"] < saved["lineno"] < gen1_milestone_lines["departed"]
        and saved["lineno"] < gen1_milestone_lines["disconnect"],
        "saved-save log line not strictly between baseline and departed before disconnect",
    )

    require(len(loaded_saves) == 2, f"expected 2 loaded-save log lines, got {len(loaded_saves)}")
    load1, load2 = loaded_saves
    require(
        gen_line_ranges[1][0] <= load1["lineno"] <= gen_line_ranges[1][1],
        "cycle 1 loaded-save log outside cycle 1",
    )
    require(
        gen_line_ranges[2][0] <= load2["lineno"] <= gen_line_ranges[2][1],
        "cycle 2 loaded-save log outside cycle 2",
    )
    require(
        load1["save_name"] in (INITIAL_SAVE_STEM, INITIAL_SAVE_FILE_NAME)
        and load1["file"] == INITIAL_SAVE_FILE_NAME,
        f"cycle 1 loaded save {load1['save_name']!r}/{load1['file']!r} does not bind {INITIAL_SAVE_FILE_NAME!r}",
    )
    require(
        load2["save_name"] in (SAVE_SLOT_STEM, SAVE_FILE_NAME)
        and load2["file"] == SAVE_FILE_NAME,
        f"cycle 2 loaded save {load2['save_name']!r}/{load2['file']!r} does not bind {SAVE_FILE_NAME!r}",
    )
    require(
        load1["lineno"] < saved["lineno"] < gen1_milestone_lines["disconnect"] < load2["lineno"],
        "save/load chronology out of order",
    )

    # Shutdown markers in order.
    for marker in (
        "R5VK game closing",
        "VKUI teardown ",
        "R5VK game vkwsi: destroyed (swapchains created=1 destroyed=1)",
        "R5VK game UI teardown ",
        "R5VK game teardown ",
        "R5VK game exit=0",
    ):
        count = sum(1 for ln in stripped_lines if marker in ln)
        require(count == 1, f"expected 1 shutdown marker {marker!r}, got {count}")
        found = _find_line_marker(stripped_lines, marker, cur_idx)
        require(found != -1, f"unordered shutdown marker {marker!r}")
        cur_idx = found + 1

    vkui_td = _parse_counters(text, "VKUI teardown ")
    ui_td = _parse_counters(text, "R5VK game UI teardown ")
    game_td = _parse_counters(text, "R5VK game teardown ")

    require(game_td.get("validationErrors") == 0, "validationErrors != 0")
    require(game_td.get("validationWarnings") == 0, "validationWarnings != 0")
    require(vkui_td.get("drawFailures") == 0, "VKUI drawFailures != 0")
    require(game_td.get("swapchainsCreated") == game_td.get("swapchainsDestroyed") == 1, "swapchain create/destroy mismatch")
    require(game_td.get("begun") == game_td.get("presented") and game_td.get("begun", 0) > 1, "game begun/presented mismatch")
    require(ui_td.get("uiFrames") == ui_td.get("uiPresented") and ui_td.get("uiPresented", 0) > 1, "UI uiFrames/uiPresented mismatch")
    require(
        ui_td.get("texturesCreated") == ui_td.get("texturesDestroyed") == ui_td.get("handlesReleased")
        and ui_td.get("texturesCreated", 0) >= 1,
        "UI texture/handle imbalance",
    )
    require(ui_td.get("liveTextureBytes") == 0 and ui_td.get("handlesAtShutdown") == 0, "live UI resources at shutdown")

    # Parse per-frame flat, world, levelui, leveltorch, vksave, vkuidiag/vkuidraw streams.
    flat_presented = []
    world_recorded = []
    world_presented = []
    levelui_rows = []
    leveltorch_rows = []
    vksave_reqs = []
    vksave_thumbs = []
    vkreplay_conts = []
    vkuidiag_rows = []
    vkuidraw_rows = []
    diag_order = []  # ordered ("DIAG" | "DRAW", row)

    for lineno, stripped in enumerate(stripped_lines, 1):
        if stripped.startswith("R5VK flat presented "):
            m = RE_FLAT_PRESENTED.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed R5VK flat presented")
            flat_presented.append({
                "lineno": lineno,
                "dev": int(m[1]),
                "serial": int(m[2]),
                "menu": int(m[3]),
                "count": int(m[4]),
            })
        elif stripped.startswith("R5VK world recorded "):
            m = RE_WORLD_RECORDED.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed R5VK world recorded")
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
            require(m is not None, f"line {lineno}: malformed R5VK world presented")
            world_presented.append({
                "lineno": lineno,
                "generation": int(m[1]),
                "serial": int(m[2]),
            })
        elif stripped.startswith("LEVELUI "):
            m = RE_LEVELUI.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed LEVELUI")
            row = {
                "lineno": lineno,
                "dev": int(m[1]),
                "mode": m[2],
                "width": int(m[3]),
                "height": int(m[4]),
                "draws": int(m[5]),
                "expected_digest": m[6],
                "issued": int(m[7]),
                "result_digest": m[8],
                "sample": int(m[9]),
            }
            require(row["width"] == SRC_WIDTH and row["height"] == SRC_HEIGHT, f"line {lineno}: LEVELUI extent mismatch")
            require(row["draws"] == row["issued"], f"line {lineno}: LEVELUI draws != issued")
            require(row["expected_digest"] == row["result_digest"], f"line {lineno}: LEVELUI digest mismatch")
            if row["mode"] == "game":
                require(row["draws"] > 0 and row["expected_digest"] != EMPTY_FNV1A64_HEX, f"line {lineno}: empty game LEVELUI")
            levelui_rows.append(row)
        elif stripped.startswith("LEVELTORCH "):
            m = RE_LEVELTORCH.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed LEVELTORCH")
            leveltorch_rows.append({
                "lineno": lineno,
                "dev": int(m[1]),
                "play": int(m[2]),
                "actor_id": int(m[3]),
                "torch_id": int(m[4]),
                "on": int(m[5]),
            })
        elif stripped.startswith("VKSAVE request "):
            m = RE_VKSAVE_REQ.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed VKSAVE request")
            vksave_reqs.append({"lineno": lineno, "dev": int(m[1])})
        elif stripped.startswith("VKSAVE thumbnail "):
            m = RE_VKSAVE_THUMB.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed VKSAVE thumbnail")
            vksave_thumbs.append({
                "lineno": lineno,
                "dev": int(m[1]),
                "width": int(m[2]),
                "height": int(m[3]),
                "size": int(m[4]),
                "source": m[5],
                "dds": m[6],
                "bytes": int(m[7]),
            })
        elif stripped.startswith("VKREPLAY continuation "):
            m = RE_VKREPLAY_CONT.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed VKREPLAY continuation")
            vkreplay_conts.append({"lineno": lineno, "dev": int(m[1])})
        elif stripped.startswith("VKUIDIAG "):
            m = RE_VKUIDIAG.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed VKUIDIAG")
            row = {
                "lineno": lineno,
                "dev": int(m[1]),
                "registered": int(m[2]),
                "draws": int(m[3]),
                "logged": int(m[4]),
            }
            vkuidiag_rows.append(row)
            diag_order.append(("DIAG", row))
        elif stripped.startswith("VKUIDRAW "):
            m = RE_VKUIDRAW.fullmatch(stripped)
            require(m is not None, f"line {lineno}: malformed VKUIDRAW")
            row = {
                "lineno": lineno,
                "dev": int(m[1]),
                "ord": int(m[2]),
                "digest": m[3],
                "name": m[4],
                "image": m[5],
            }
            vkuidraw_rows.append(row)
            diag_order.append(("DRAW", row))

    require(len(vkreplay_conts) == 1, f"expected 1 VKREPLAY continuation line, got {len(vkreplay_conts)}")
    cont = vkreplay_conts[0]
    require(
        gen1_milestone_lines["done"] < cont["lineno"] < gen1_milestone_lines["pending_start"],
        "VKREPLAY continuation not strictly between cycle 1 done and pending_start=1",
    )

    # Balance flat / world / loading counts.
    ui_loading = ui_td["uiPresented"]
    begun = game_td["begun"]
    presented = game_td["presented"]
    require(ui_loading + len(flat_presented) == begun == presented, "loading UI + flat presented != begun/presented")
    require(len(flat_presented) == len(levelui_rows), "R5VK flat presented count != LEVELUI count")

    # Pair each flat_presented row with its LEVELUI row and assign to generation 1 or 2.
    g1_lo, g1_hi = gen_line_ranges[1]
    g2_lo, g2_hi = gen_line_ranges[2]
    fp_by_gen: dict[int, list[dict]] = {1: [], 2: []}
    for idx, (fp, ui) in enumerate(zip(flat_presented, levelui_rows)):
        expected_menu = 1 if ui["mode"] == "menu" else 0
        require(fp["dev"] == ui["dev"], f"flat presented[{idx}] dev != LEVELUI dev")
        require(fp["menu"] == expected_menu, f"flat presented dev {fp['dev']} menu mismatch")
        require(fp["count"] == ui["issued"] == ui["draws"], f"flat presented dev {fp['dev']} draw/issued count mismatch")
        require(fp["lineno"] < ui["lineno"], f"flat presented dev {fp['dev']} did not precede LEVELUI")

        if g1_lo <= fp["lineno"] <= ui["lineno"] <= g1_hi:
            gen = 1
        elif g2_lo <= fp["lineno"] <= ui["lineno"] <= g2_hi:
            gen = 2
        else:
            raise ValueError(f"flat presented dev {fp['dev']} outside cycle 1/2 boundaries")
        fp["generation"] = gen
        fp_by_gen[gen].append(fp)

    require(len(fp_by_gen[1]) > 0 and len(fp_by_gen[2]) > 0, "both cycles must have flat presented frames")

    # Serial timeline: two strictly positive UI gaps (before cycle 1 and before cycle 2),
    # contiguous within each cycle, starting from serial 0, sum(gaps) == uiPresented, final serial + 1 == presented.
    s1 = [fp["serial"] for fp in fp_by_gen[1]]
    s2 = [fp["serial"] for fp in fp_by_gen[2]]
    require(s1 == list(range(s1[0], s1[0] + len(s1))), "cycle 1 flat serials not contiguous")
    require(s2 == list(range(s2[0], s2[0] + len(s2))), "cycle 2 flat serials not contiguous")

    gap1 = s1[0]
    gap2 = s2[0] - (s1[-1] + 1)
    require(gap1 > 0, f"cycle 1 leading UI serial gap {gap1} must be > 0")
    require(gap2 > 0, f"cycle 2 leading UI serial gap {gap2} must be > 0")
    require(gap1 + gap2 == ui_loading, f"UI serial gaps ({gap1} + {gap2}) != uiPresented ({ui_loading})")
    require(s2[-1] + 1 == presented, f"final serial + 1 ({s2[-1] + 1}) != presented ({presented})")

    # World recorded / presented: exact ordered one-to-one binding to gameplay flat_presented per generation.
    rec_by_gen: dict[int, list[dict]] = {1: [], 2: []}
    pres_by_gen: dict[int, list[dict]] = {1: [], 2: []}
    for rec in world_recorded:
        g = rec["generation"]
        require(g in (1, 2), f"unexpected world recorded generation {g}")
        lo, hi = gen_line_ranges[g]
        require(lo <= rec["lineno"] <= hi, f"world recorded gen={g} serial={rec['serial']} outside cycle {g}")
        rec_by_gen[g].append(rec)
    for pres in world_presented:
        g = pres["generation"]
        require(g in (1, 2), f"unexpected world presented generation {g}")
        lo, hi = gen_line_ranges[g]
        require(lo <= pres["lineno"] <= hi, f"world presented gen={g} serial={pres['serial']} outside cycle {g}")
        pres_by_gen[g].append(pres)

    game_fp_by_gen = {g: [fp for fp in fp_by_gen[g] if fp["menu"] == 0] for g in (1, 2)}
    gen_counts = {}
    for g in (1, 2):
        require(
            len(rec_by_gen[g]) == len(pres_by_gen[g]) == len(game_fp_by_gen[g]) and len(rec_by_gen[g]) > 0,
            f"cycle {g}: world recorded/presented != gameplay flat presented",
        )
        for rec, pres, fp in zip(rec_by_gen[g], pres_by_gen[g], game_fp_by_gen[g]):
            require(rec["serial"] == pres["serial"] == fp["serial"], f"cycle {g}: world/flat serial mismatch")
            require(rec["extent"] == f"{SRC_WIDTH}x{SRC_HEIGHT}", f"world extent {rec['extent']} != {SRC_WIDTH}x{SRC_HEIGHT}")
            require(rec["draws"] > 0 and rec["triangles"] > 0, f"zero world draws at serial {rec['serial']}")
            require(fp["count"] > 0, f"gameplay flat frame with zero UI draws at serial {rec['serial']}")
            require(rec["lineno"] < pres["lineno"] < fp["lineno"], f"unordered world/flat at serial {rec['serial']}")
        gen_counts[g] = len(rec_by_gen[g])

    return {
        "allowed_overlay_warnings": len(notices),
        "loaded_saves": [{"save_name": s["save_name"], "file": s["file"]} for s in loaded_saves],
        "saved_save": {"save_name": saved["save_name"], "file": saved["file"]},
        "world_presents_by_gen": gen_counts,
        "ui_loading_presented": ui_loading,
        "ui_serial_gaps": [gap1, gap2],
        "flat_presented_count": len(flat_presented),
        "flat_presented": flat_presented,
        "levelui_rows": levelui_rows,
        "leveltorch_rows": leveltorch_rows,
        "vksave_reqs": vksave_reqs,
        "vksave_thumbs": vksave_thumbs,
        "vkreplay_continuation": cont,
        "vkuidiag_rows": vkuidiag_rows,
        "vkuidraw_rows": vkuidraw_rows,
        "diag_order": diag_order,
        "gen_line_ranges": gen_line_ranges,
        "vkui_td": vkui_td,
        "ui_td": ui_td,
        "game_td": game_td,
    }


def _check_leveltorch(log_info: dict, routes_info: dict) -> dict:
    leveltorch_rows = log_info["leveltorch_rows"]
    g1_lo, g1_hi = log_info["gen_line_ranges"][1]
    g2_lo, g2_hi = log_info["gen_line_ranges"][2]

    game_devs_by_gen = {
        1: {fp["dev"] for fp in log_info["flat_presented"] if fp["generation"] == 1 and fp["menu"] == 0},
        2: {fp["dev"] for fp in log_info["flat_presented"] if fp["generation"] == 2 and fp["menu"] == 0},
    }

    by_gen_dev_play: dict[tuple[int, int, int], dict] = {}
    actor_ids = set()
    torch_ids = set()
    stream = []

    for row in leveltorch_rows:
        if g1_lo <= row["lineno"] <= g1_hi:
            gen = 1
        elif g2_lo <= row["lineno"] <= g2_hi:
            gen = 2
        else:
            raise ValueError(f"LEVELTORCH dev={row['dev']} play={row['play']} outside cycle 1/2")

        require(row["dev"] in game_devs_by_gen[gen], f"LEVELTORCH dev={row['dev']} has no gameplay frame in cycle {gen}")
        require(row["actor_id"] >= 0 and row["torch_id"] > 0, f"invalid actor/torch ID at dev={row['dev']} play={row['play']}")
        key = (gen, row["dev"], row["play"])
        require(key not in by_gen_dev_play, f"duplicate LEVELTORCH row at cycle={gen} dev={row['dev']} play={row['play']}")
        by_gen_dev_play[key] = row
        actor_ids.add(row["actor_id"])
        torch_ids.add(row["torch_id"])
        stream.append([gen, row["dev"], row["play"], row["actor_id"], row["torch_id"], row["on"]])

    require(len(actor_ids) == 1, f"inconsistent actor_id across LEVELTORCH: {sorted(actor_ids)}")
    require(len(torch_ids) == 1, f"inconsistent torch_id across LEVELTORCH: {sorted(torch_ids)}")

    save_pairs = routes_info["save_route"]["play_dev_pairs"]
    reload_pairs = routes_info["reloaded_route"]["play_dev_pairs"]
    expected_total = len(save_pairs) + len(reload_pairs)
    require(
        len(leveltorch_rows) == expected_total,
        f"LEVELTORCH row count {len(leveltorch_rows)} != expected route plays {expected_total}",
    )

    for dev, play in save_pairs:
        require((1, dev, play) in by_gen_dev_play, f"cycle 1 missing LEVELTORCH at dev={dev} play={play}")
    for dev, play in reload_pairs:
        require((2, dev, play) in by_gen_dev_play, f"cycle 2 missing LEVELTORCH at dev={dev} play={play}")

    save_markers = routes_info["save_route"]["markers"]
    reload_markers = routes_info["reloaded_route"]["markers"]
    expected_markers = (
        ("baseline", 1, save_markers["baseline"], 0),
        ("saving", 1, save_markers["saving"], 1),
        ("departed", 1, save_markers["departed"], 0),
        ("restored", 2, reload_markers["restored"], 1),
    )

    marker_states = {}
    for name, gen, m_info, exp_on in expected_markers:
        row = by_gen_dev_play[(gen, m_info["dev_frame"], m_info["play_frame"])]
        require(row["on"] == exp_on, f"LEVELTORCH at {name} on={row['on']} != expected {exp_on}")
        marker_states[name] = {
            "dev": row["dev"],
            "play": row["play"],
            "actor_id": row["actor_id"],
            "torch_id": row["torch_id"],
            "on": row["on"],
        }

    return {
        "row_count": len(leveltorch_rows),
        "actor_id": next(iter(actor_ids)),
        "torch_id": next(iter(torch_ids)),
        "markers": marker_states,
        "stream": stream,
    }


def _check_vksave_and_thumbnail(run_dir: Path, run_meta: dict, log_info: dict, routes_info: dict) -> dict:
    sav_bytes = _read_bounded(run_dir / SAVE_FILE_NAME, MAX_SAV_BYTES, SAVE_FILE_NAME)
    sav_info = parse_alife_save(sav_bytes)
    sav_sha256 = sha256_hex(sav_bytes)

    dds_bytes = _read_bounded(run_dir / DDS_FILE_NAME, MAX_DDS_BYTES, DDS_FILE_NAME)
    dds_sha256 = sha256_hex(dds_bytes)

    slot_hashes = run_meta["slot_hashes"]
    require(slot_hashes[SAVE_FILE_NAME] == sav_sha256, f"run.json slotHashes[{SAVE_FILE_NAME}] mismatch")
    require(slot_hashes[DDS_FILE_NAME] == dds_sha256, f"run.json slotHashes[{DDS_FILE_NAME}] mismatch")
    require(sav_sha256 != run_meta["test_sav_sha256"], f"{SAVE_FILE_NAME} sha256 matches initial testSavSha256")

    reqs = log_info["vksave_reqs"]
    thumbs = log_info["vksave_thumbs"]
    require(len(reqs) == 1, f"expected 1 VKSAVE request line, got {len(reqs)}")
    require(len(thumbs) == 1, f"expected 1 VKSAVE thumbnail line, got {len(thumbs)}")

    req = reqs[0]
    thumb = thumbs[0]
    require(req["lineno"] < thumb["lineno"], "VKSAVE request did not precede VKSAVE thumbnail")

    g1_lo, g1_hi = log_info["gen_line_ranges"][1]
    require(g1_lo <= req["lineno"] < thumb["lineno"] <= g1_hi, "VKSAVE lines outside first cycle")

    game_devs_g1 = {fp["dev"] for fp in log_info["flat_presented"] if fp["generation"] == 1 and fp["menu"] == 0}
    require(thumb["dev"] in game_devs_g1, f"VKSAVE thumbnail dev={thumb['dev']} has no cycle 1 gameplay frame")

    save_markers = routes_info["save_route"]["markers"]
    b_dev = save_markers["baseline"]["dev_frame"]
    s_dev = save_markers["saving"]["dev_frame"]
    d_dev = save_markers["departed"]["dev_frame"]
    require(s_dev <= req["dev"] <= thumb["dev"] <= d_dev, "VKSAVE dev frames outside saving..departed")
    require(
        abs(thumb["dev"] - s_dev) <= MAX_SAVE_MARKER_DEV_DELTA,
        f"VKSAVE thumbnail dev {thumb['dev']} not near saving dev {s_dev}",
    )

    require(thumb["width"] == SRC_WIDTH and thumb["height"] == SRC_HEIGHT, "VKSAVE thumbnail source dimensions mismatch")
    require(thumb["size"] == THUMB_SIZE, f"VKSAVE thumbnail size {thumb['size']} != {THUMB_SIZE}")
    require(thumb["bytes"] == len(dds_bytes), f"VKSAVE bytes {thumb['bytes']} != {DDS_FILE_NAME} size {len(dds_bytes)}")

    actual_dds_fnv = hex16(fnv1a64(dds_bytes))
    require(thumb["dds"] == actual_dds_fnv, f"VKSAVE dds FNV1a64 {thumb['dds']} != {actual_dds_fnv}")

    src_path = run_dir / "world" / "thumbnail" / f"d{thumb['dev']}.rgba"
    src_rgba = _read_bounded(src_path, SRC_RGBA_BYTES, "world/thumbnail/rgba")
    require(len(src_rgba) == SRC_RGBA_BYTES, f"thumbnail source rgba size {len(src_rgba)} != {SRC_RGBA_BYTES}")
    actual_src_fnv = hex16(fnv1a64(src_rgba))
    require(thumb["source"] == actual_src_fnv, f"VKSAVE source FNV1a64 {thumb['source']} != {actual_src_fnv}")

    payload, dds_info = parse_bc3_dds(dds_bytes)
    dds_rgba = decode_bc3_blocks(payload, THUMB_SIZE, THUMB_SIZE)
    cmp_stats = _compare_thumbnail(src_rgba, dds_rgba)

    return {
        "sav_bytes": len(sav_bytes),
        "sav_sha256": sav_sha256,
        "sav_header": sav_info,
        "dds_bytes": len(dds_bytes),
        "dds_sha256": dds_sha256,
        "dds_fnv1a64": actual_dds_fnv,
        "source_rgba_sha256": sha256_hex(src_rgba),
        "source_fnv1a64": actual_src_fnv,
        "request_dev": req["dev"],
        "thumbnail_dev": thumb["dev"],
        "dds_header": dds_info,
        "comparison": cmp_stats,
    }


def _check_vkuidiag(log_info: dict) -> dict:
    diags = log_info["vkuidiag_rows"]
    draws = log_info["vkuidraw_rows"]
    diag_order = log_info["diag_order"]
    levelui_by_dev = {r["dev"]: r for r in log_info["levelui_rows"]}

    require(3 <= len(diags) <= MAX_VKUIDIAG_ROWS, f"VKUIDIAG count {len(diags)} outside 3..{MAX_VKUIDIAG_ROWS}")

    idx = 0
    total_logged = 0
    prev_dev = -1
    structured_diags = []
    for diag in diags:
        require(diag["dev"] > prev_dev, f"VKUIDIAG non-increasing dev {diag['dev']}")
        prev_dev = diag["dev"]
        require(diag["logged"] <= diag["draws"], f"VKUIDIAG dev={diag['dev']} logged > draws")
        require(diag["logged"] <= MAX_VKUIDIAG_ROWS, f"VKUIDIAG dev={diag['dev']} logged > {MAX_VKUIDIAG_ROWS}")
        require(idx < len(diag_order) and diag_order[idx] == ("DIAG", diag), "VKUIDIAG/VKUIDRAW ordering error")
        idx += 1

        row_draws = []
        for expected_ord in range(diag["logged"]):
            require(idx < len(diag_order) and diag_order[idx][0] == "DRAW", f"missing VKUIDRAW at dev={diag['dev']} ord={expected_ord}")
            dr = diag_order[idx][1]
            idx += 1
            require(dr["dev"] == diag["dev"], f"VKUIDRAW dev {dr['dev']} != VKUIDIAG dev {diag['dev']}")
            require(dr["ord"] == expected_ord, f"VKUIDRAW ord {dr['ord']} != expected {expected_ord}")
            row_draws.append({
                "dev": dr["dev"],
                "ord": dr["ord"],
                "digest": dr["digest"],
                "name": dr["name"],
                "image": dr["image"],
            })

        total_logged += diag["logged"]

        ui_row = levelui_by_dev.get(diag["dev"])
        if diag["registered"] == 1:
            require(ui_row is not None, f"VKUIDIAG dev={diag['dev']} registered=1 has no matching LEVELUI")
            require(diag["draws"] == ui_row["draws"] and diag["draws"] > 0, f"VKUIDIAG dev={diag['dev']} draws != LEVELUI")
            require(diag["logged"] > 0, f"VKUIDIAG dev={diag['dev']} registered=1 logged == 0")
        elif ui_row is not None:
            require(diag["draws"] == ui_row["draws"], f"VKUIDIAG dev={diag['dev']} draws != LEVELUI")

        structured_diags.append({
            "dev": diag["dev"],
            "registered": diag["registered"],
            "draws": diag["draws"],
            "logged": diag["logged"],
            "draws_rows": row_draws,
        })

    require(idx == len(diag_order) and total_logged == len(draws), "orphan or extra VKUIDRAW rows")

    states = [d["registered"] for d in diags]
    transitions = []
    for s in states:
        if not transitions or transitions[-1] != s:
            transitions.append(s)
    require(
        states[0] == 1 and len(transitions) >= 3 and transitions[:3] == [1, 0, 1],
        f"VKUIDIAG registration transitions {transitions} do not start with [1, 0, 1]",
    )

    return {
        "diag_count": len(diags),
        "draw_row_count": len(draws),
        "transitions": transitions,
        "rows": structured_diags,
    }


def _verify_single_run(run_dir: Path, label: str) -> dict:
    run_meta, run_sha = _check_run_json(run_dir)
    routes_info = _check_routes(run_dir)
    log_raw = _read_bounded(run_dir / "game.log", MAX_LOG_BYTES, f"{label}.game.log")
    log_text = log_raw.decode("utf-8", errors="replace")
    log_info = _check_log_lifecycle_and_runtime(log_text)
    torch_info = _check_leveltorch(log_info, routes_info)
    save_info = _check_vksave_and_thumbnail(run_dir, run_meta, log_info, routes_info)
    diag_info = _check_vkuidiag(log_info)

    return {
        "run_json": run_meta,
        "run_json_sha256": run_sha,
        "log_sha256": sha256_hex(log_raw),
        "allowed_overlay_warnings": log_info["allowed_overlay_warnings"],
        "continuation_dev": log_info["vkreplay_continuation"]["dev"],
        "loaded_saves": log_info["loaded_saves"],
        "saved_save": log_info["saved_save"],
        "world_presents_by_gen": log_info["world_presents_by_gen"],
        "ui_loading_presented": log_info["ui_loading_presented"],
        "ui_serial_gaps": log_info["ui_serial_gaps"],
        "flat_presented_count": log_info["flat_presented_count"],
        "displacements_m": routes_info["displacements_m"],
        "route_markers": {
            "save": {
                "order": routes_info["save_route"]["marker_order"],
                "markers": routes_info["save_route"]["markers"],
            },
            "reloaded": {
                "order": routes_info["reloaded_route"]["marker_order"],
                "markers": routes_info["reloaded_route"]["markers"],
            },
        },
        "torch": torch_info,
        "save_slot": save_info,
        "vkuidiag": diag_info,
    }


def verify(run_dir: Path, repeat_dir: Path | None = None) -> dict:
    checks = []

    def add(cid: str, ok: bool, detail: str):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    distinct_ok = True
    if repeat_dir is not None:
        distinct_ok = run_dir.resolve() != repeat_dir.resolve()
        add(
            "repeat_distinct_paths",
            distinct_ok,
            "repeat directory is distinct from primary directory"
            if distinct_ok
            else "repeat directory must differ from primary directory",
        )

    primary = None
    repeat = None
    try:
        primary = _verify_single_run(run_dir, "primary")
        add("primary_run", True, "primary run verified")
    except (OSError, ValueError, json.JSONDecodeError, UnicodeDecodeError) as exc:
        add("primary_run", False, str(exc))

    if repeat_dir is not None:
        if distinct_ok:
            try:
                repeat = _verify_single_run(repeat_dir, "repeat")
                add("repeat_run", True, "repeat run verified")
            except (OSError, ValueError, json.JSONDecodeError, UnicodeDecodeError) as exc:
                add("repeat_run", False, str(exc))
        else:
            add("repeat_run", False, "skipped due to identical --repeat path")

        if primary is not None and repeat is not None:
            exact_diag = primary["vkuidiag"]["rows"] == repeat["vkuidiag"]["rows"]
            add(
                "repeat_vkuidiag_exact",
                exact_diag,
                "VKUIDIAG and VKUIDRAW rows match exactly across --repeat"
                if exact_diag
                else "VKUIDIAG/VKUIDRAW mismatch across --repeat",
            )
            exact_save = (
                primary["save_slot"]["dds_sha256"] == repeat["save_slot"]["dds_sha256"]
                and primary["save_slot"]["dds_fnv1a64"] == repeat["save_slot"]["dds_fnv1a64"]
                and primary["save_slot"]["source_rgba_sha256"] == repeat["save_slot"]["source_rgba_sha256"]
                and primary["save_slot"]["source_fnv1a64"] == repeat["save_slot"]["source_fnv1a64"]
                and primary["save_slot"]["request_dev"] == repeat["save_slot"]["request_dev"]
                and primary["save_slot"]["thumbnail_dev"] == repeat["save_slot"]["thumbnail_dev"]
            )
            add(
                "repeat_thumbnail_exact",
                exact_save,
                "thumbnail source, DDS hashes, and dev frames match across --repeat"
                if exact_save
                else "thumbnail source, DDS hashes, or dev frames mismatch across --repeat",
            )
            exact_markers = (
                primary["route_markers"] == repeat["route_markers"]
                and primary["torch"]["markers"] == repeat["torch"]["markers"]
                and primary["torch"]["stream"] == repeat["torch"]["stream"]
            )
            add(
                "repeat_markers_and_torch_exact",
                exact_markers,
                "route markers, positions, and LEVELTORCH states match across --repeat"
                if exact_markers
                else "route markers, positions, or LEVELTORCH states mismatch across --repeat",
            )
        else:
            add("repeat_vkuidiag_exact", False, "skipped due to run verification failure")
            add("repeat_thumbnail_exact", False, "skipped due to run verification failure")
            add("repeat_markers_and_torch_exact", False, "skipped due to run verification failure")

    passed = sum(1 for c in checks if c["ok"])

    def _compact_run(info: dict | None) -> dict | None:
        if info is None:
            return None
        out = dict(info)
        diag = dict(out["vkuidiag"])
        diag["rows_sha256"] = sha256_hex(
            json.dumps(diag["rows"], sort_keys=True, separators=(",", ":")).encode("utf-8")
        )
        diag.pop("rows", None)
        out["vkuidiag"] = diag

        torch = dict(out["torch"])
        torch["stream_sha256"] = sha256_hex(
            json.dumps(torch["stream"], separators=(",", ":")).encode("utf-8")
        )
        torch.pop("stream", None)
        out["torch"] = torch
        return out

    raw = {
        "tool": "check_save_slot",
        "pinned_sha": PINNED_VULKAN_NATIVE_SHA,
        "ok": passed == len(checks) and len(checks) > 0,
        "checks": checks,
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
        "primary": _compact_run(primary),
        "repeat": _compact_run(repeat),
    }

    forbidden = [str(run_dir), run_dir.as_posix()]
    if repeat_dir is not None:
        forbidden.extend([str(repeat_dir), repeat_dir.as_posix()])
    return _sanitize_value(raw, tuple(forbidden))


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Verify N6.4 Vulkan save slot, BC3 thumbnail, and reload.")
    parser.add_argument("run_dir", type=Path, help="Primary run directory")
    parser.add_argument("--repeat", type=Path, default=None, help="Optional repeat run directory")
    args = parser.parse_args(argv)

    report = verify(args.run_dir, args.repeat)
    print(json.dumps(report, indent=2, sort_keys=True, allow_nan=False))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

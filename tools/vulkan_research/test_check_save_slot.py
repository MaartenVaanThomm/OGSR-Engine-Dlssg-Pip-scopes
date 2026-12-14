#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/vulkan_research/check_save_slot.py.

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only.
N64Check2 correction: Gemini 4 Hydrogen (Medium), December 2026.
N64Check3 update: Gemini 4 Hydrogen (Medium), December 2026.
Pinned vulkan-native baseline: d42c2df5f.
"""

from __future__ import annotations

import csv
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_save_slot as checker


def _sha256_upper(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _make_valid_sav(uncompressed_size: int = 4096, payload: bytes = b"\x01\x02\x03\x04" * 32) -> bytes:
    header = struct.pack("<3I", 0, 10, uncompressed_size)
    return header + checker.ZSTD_MAGIC + payload


def _make_source_rgba(variant: int = 0) -> bytes:
    """Create a deterministic, non-flat 2560x1440 RGBA8 image."""
    w, h = checker.SRC_WIDTH, checker.SRC_HEIGHT
    xs = np.linspace(0, 255, w, dtype=np.float32)[None, :]
    ys = np.linspace(0, 255, h, dtype=np.float32)[:, None]
    if variant == 0:
        r = np.clip((xs * 0.7 + ys * 0.3 + 40.0 * np.sin(xs * 0.02)), 0, 255).astype(np.uint8)
        g = np.broadcast_to(np.clip((ys * 0.8 + 50.0 * np.cos(ys * 0.03)), 0, 255).astype(np.uint8), (h, w))
        b = np.clip((255.0 - xs * 0.6 + 35.0 * np.sin((xs + ys) * 0.015)), 0, 255).astype(np.uint8)
    elif variant == 1:
        r = np.broadcast_to(np.clip(255.0 - ys, 0, 255).astype(np.uint8), (h, w))
        g = np.broadcast_to(np.clip(255.0 - xs, 0, 255).astype(np.uint8), (h, w))
        b = np.clip((xs * 0.5 + ys * 0.5), 0, 255).astype(np.uint8)
    else:
        arr = np.full((h, w, 4), 120, dtype=np.uint8)
        arr[:, :, 3] = 255
        return arr.tobytes()
    a = np.full((h, w), 255, dtype=np.uint8)
    return np.stack((r, g, b, a), axis=-1).tobytes()


def _encode_bc3_from_rgba(rgba: np.ndarray, alpha_val: int = 255) -> bytes:
    """Simple vectorized BC3/DXT5 encoder for synthetic tests."""
    h, w, _ = rgba.shape
    by, bx = h // 4, w // 4
    tiles = rgba.reshape(by, 4, bx, 4, 4).transpose(0, 2, 1, 3, 4).reshape(by, bx, 16, 4)

    out = np.zeros((by, bx, 16), dtype=np.uint8)
    out[:, :, 0] = alpha_val
    out[:, :, 1] = alpha_val

    rgb = tiles[:, :, :, :3].astype(np.float32)
    lum = rgb[:, :, :, 0] * 0.299 + rgb[:, :, :, 1] * 0.587 + rgb[:, :, :, 2] * 0.114
    idx_min = np.argmin(lum, axis=2)
    idx_max = np.argmax(lum, axis=2)

    gy, gx = np.meshgrid(np.arange(by), np.arange(bx), indexing="ij")
    p_max = tiles[gy, gx, idx_max, :3].astype(np.uint16)
    p_min = tiles[gy, gx, idx_min, :3].astype(np.uint16)

    def _pack565(p: np.ndarray) -> np.ndarray:
        return ((p[:, :, 0] >> 3) << 11) | ((p[:, :, 1] >> 2) << 5) | (p[:, :, 2] >> 3)

    c0 = _pack565(p_max)
    c1 = _pack565(p_min)
    out[:, :, 8] = (c0 & 0xFF).astype(np.uint8)
    out[:, :, 9] = (c0 >> 8).astype(np.uint8)
    out[:, :, 10] = (c1 & 0xFF).astype(np.uint8)
    out[:, :, 11] = (c1 >> 8).astype(np.uint8)

    def _unpack565(c: np.ndarray) -> np.ndarray:
        r = ((c >> 11) & 0x1F).astype(np.int32)
        g = ((c >> 5) & 0x3F).astype(np.int32)
        b = (c & 0x1F).astype(np.int32)
        return np.stack(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)), axis=-1)

    u0 = _unpack565(c0)
    u1 = _unpack565(c1)
    pal = np.stack((u0, u1, (2 * u0 + u1) // 3, (u0 + 2 * u1) // 3), axis=2).astype(np.float32)

    dists = np.sum((rgb[:, :, :, None, :] - pal[:, :, None, :, :]) ** 2, axis=-1)
    best = np.argmin(dists, axis=-1).astype(np.uint32)
    cbits = np.zeros((by, bx), dtype=np.uint32)
    for p in range(16):
        cbits |= best[:, :, p] << (2 * p)

    out[:, :, 12] = (cbits & 0xFF).astype(np.uint8)
    out[:, :, 13] = ((cbits >> 8) & 0xFF).astype(np.uint8)
    out[:, :, 14] = ((cbits >> 16) & 0xFF).astype(np.uint8)
    out[:, :, 15] = ((cbits >> 24) & 0xFF).astype(np.uint8)
    return out.tobytes()


def _build_dds(
    payload: bytes,
    *,
    width: int = 768,
    height: int = 768,
    mip_count: int = 1,
    fourcc: bytes = b"DXT5",
    dx10_fmt: int = 77,
) -> bytes:
    dw_flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000
    header = bytearray(128)
    header[0:4] = b"DDS "
    struct.pack_into("<7I", header, 4, 124, dw_flags, height, width, 0, 0, mip_count)
    struct.pack_into("<2I4s", header, 76, 32, 0x4, fourcc)
    struct.pack_into("<I", header, 108, 0x1000)
    if fourcc == b"DX10":
        ext = struct.pack("<5I", dx10_fmt, 3, 0, 1, 0)
        return bytes(header) + ext + payload
    return bytes(header) + payload


_SRC_BYTES_CACHE: dict[int, bytes] = {}
_SRC_FNV_CACHE: dict[int, str] = {}
_DDS_BYTES_CACHE: dict[tuple[int, bytes], bytes] = {}
_DDS_FNV_CACHE: dict[tuple[int, bytes], str] = {}


def _cached_source_and_dds(variant: int = 0, fourcc: bytes = b"DXT5") -> tuple[bytes, str, bytes, str]:
    if variant not in _SRC_BYTES_CACHE:
        src_bytes = _make_source_rgba(variant)
        _SRC_BYTES_CACHE[variant] = src_bytes
        _SRC_FNV_CACHE[variant] = checker.hex16(checker.fnv1a64(src_bytes))
    src = _SRC_BYTES_CACHE[variant]
    src_fnv = _SRC_FNV_CACHE[variant]
    key = (variant, fourcc)
    if key not in _DDS_BYTES_CACHE:
        src_arr = np.frombuffer(src, dtype=np.uint8).reshape(checker.SRC_HEIGHT, checker.SRC_WIDTH, 4)
        resized = np.asarray(
            Image.fromarray(src_arr, mode="RGBA").resize((checker.THUMB_SIZE, checker.THUMB_SIZE), Image.Resampling.BILINEAR),
            dtype=np.uint8,
        )
        payload = _encode_bc3_from_rgba(resized)
        dds = _build_dds(payload, fourcc=fourcc)
        _DDS_BYTES_CACHE[key] = dds
        _DDS_FNV_CACHE[key] = checker.hex16(checker.fnv1a64(dds))
    return src, src_fnv, _DDS_BYTES_CACHE[key], _DDS_FNV_CACHE[key]


def _write_route(path: Path, rows: list[dict]) -> None:
    fieldnames = [
        "route_idx", "replay_frame", "play_frame", "flash", "marker",
        "script_t_ms", "dev_frame", "dev_time_ms", "level", "sector", "state",
        "actor_x", "actor_y", "actor_z",
    ]
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)


def _build_synthetic_run(
    root: Path,
    *,
    run_overrides: dict | None = None,
    sav_override: bytes | None = None,
    src_variant: int = 0,
    dds_variant: int = 0,
    dds_fourcc: bytes = b"DXT5",
    dds_override: bytes | None = None,
    save_disp: float = 2.0,
    depart_disp: float = 2.5,
    reload_err: float = 0.05,
    after_disp: float = 1.2,
    swap_save_markers: bool = False,
    bad_dev_step: bool = False,
    bad_dev_time_step: bool = False,
    bad_script_t: bool = False,
    flash_after_play: bool = False,
    torch_states: tuple[int, int, int, int] = (0, 1, 0, 1),
    restored_torch_id: int = 77,
    drop_nonmarker_torch: bool = False,
    torch_error_line: bool = False,
    gen1_load_name: str = "test",
    gen1_save_log_name: str = "vkn64slot.sav",
    drop_saved_log: bool = False,
    saved_after_departed: bool = False,
    gen2_save_name: str = "vkn64slot.sav",
    forbidden_line: str | None = None,
    bad_warning: bool = False,
    extra_harmless_log_line: bool = False,
    validation_errors: int = 0,
    begun_delta: int = 0,
    old_serial_scheme: bool = False,
    drop_gen2_unload: bool = False,
    vksave_req_dev_override: int | None = None,
    vksave_thumb_dev_override: int | None = None,
    vksave_order_swap: bool = False,
    continuation_line: str | None = "VKREPLAY continuation dev=104",
    extra_continuation_line: bool = False,
    continuation_before_done: bool = False,
    continuation_after_disconnect: bool = False,
    src_alpha: int = 255,
    dds_alpha: int = 255,
    reversed_dds: bool = False,
    diag_states: tuple[int, ...] = (1, 0, 1),
    diag_draws_mismatch: bool = False,
    diag_zero_logged: bool = False,
    drop_vkuidraw: bool = False,
    extra_vkuidraw: bool = False,
    diag_count_override: int | None = None,
    levelui_digest_mismatch: bool = False,
) -> Path:
    root.mkdir(parents=True, exist_ok=True)

    sav_bytes = sav_override if sav_override is not None else _make_valid_sav()
    (root / "vkn64slot.sav").write_bytes(sav_bytes)

    src_rgba, src_fnv, dds_bytes, dds_fnv = _cached_source_and_dds(src_variant, dds_fourcc)
    if src_alpha != 255:
        src_arr = np.frombuffer(src_rgba, dtype=np.uint8).reshape(checker.SRC_HEIGHT, checker.SRC_WIDTH, 4).copy()
        src_arr[0, 0, 3] = src_alpha
        src_rgba = src_arr.tobytes()
        src_fnv = checker.hex16(checker.fnv1a64(src_rgba))
    if dds_variant != src_variant and dds_override is None:
        _, _, dds_bytes, dds_fnv = _cached_source_and_dds(dds_variant, dds_fourcc)
    if dds_alpha != 255 or reversed_dds:
        src_arr = np.frombuffer(src_rgba, dtype=np.uint8).reshape(checker.SRC_HEIGHT, checker.SRC_WIDTH, 4)
        resized = np.asarray(
            Image.fromarray(src_arr, mode="RGBA").resize((checker.THUMB_SIZE, checker.THUMB_SIZE), Image.Resampling.BILINEAR),
            dtype=np.uint8,
        )
        if reversed_dds:
            resized = resized[::-1, :, :]
        dds_bytes = _build_dds(_encode_bc3_from_rgba(resized, alpha_val=dds_alpha), fourcc=dds_fourcc)
        dds_fnv = checker.hex16(checker.fnv1a64(dds_bytes))
    if dds_override is not None:
        dds_bytes = dds_override
        dds_fnv = checker.hex16(checker.fnv1a64(dds_bytes))
    (root / "vkn64slot.dds").write_bytes(dds_bytes)

    run_json = {
        "exit": 0,
        "expected": 0,
        "restored": True,
        "testSavSha256": "7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799",
        "saveInputs": [
            {
                "file": fname,
                "dst": f"synth_appdata/{fname}",
                "sha256": fsha.upper(),
            }
            for fname, fsha in checker.EXPECTED_SAVE_INPUT_HASHES.items()
        ],
        "slotHashes": {
            "vkn64slot.sav": _sha256_upper(sav_bytes),
            "vkn64slot.dds": _sha256_upper(dds_bytes),
        },
        "args": (
            "-renderer_r5_vk -vk_validation -vk_world -vk_textures -vk_surface "
            "-vk_live -level_ui -level_hands -immersion_reference -immersion_sim "
            "-immersion_replay immersion_replay\\n64-save.imr "
            "-vk_replay_next immersion_replay\\n64-reloaded.imr"
        ),
    }
    if run_overrides:
        run_json.update(run_overrides)
    (root / "run.json").write_text(json.dumps(run_json), encoding="utf-8")

    thumb_dev = vksave_thumb_dev_override if vksave_thumb_dev_override is not None else 104
    thumb_dir = root / "world" / "thumbnail"
    thumb_dir.mkdir(parents=True, exist_ok=True)
    (thumb_dir / f"d{thumb_dev}.rgba").write_bytes(src_rgba)

    # Route 1: n64-save*.route.csv (flash dev 100, play 0..3 dev 101..104)
    m_save_1 = "saving" if not swap_save_markers else "departed"
    m_save_2 = "departed" if not swap_save_markers else "saving"
    save_rows = [
        {"route_idx": "0", "replay_frame": "0", "play_frame": "-1", "flash": "1", "marker": "flash", "script_t_ms": "-1", "dev_frame": "100", "dev_time_ms": "1000", "level": "l01_escape", "sector": "15", "state": "0", "actor_x": "0.0", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "1", "replay_frame": "1", "play_frame": "0", "flash": "0", "marker": "baseline", "script_t_ms": "0", "dev_frame": "101", "dev_time_ms": "1010", "level": "l01_escape", "sector": "15", "state": "0", "actor_x": "0.0", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "2", "replay_frame": "2", "play_frame": "1", "flash": "0", "marker": "", "script_t_ms": "15" if bad_script_t else "10", "dev_frame": "102", "dev_time_ms": "1020", "level": "l01_escape", "sector": "15", "state": "1", "actor_x": f"{save_disp * 0.5:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "3", "replay_frame": "3", "play_frame": "2", "flash": "0", "marker": m_save_1, "script_t_ms": "20", "dev_frame": "103", "dev_time_ms": "1030", "level": "l01_escape", "sector": "15", "state": "1", "actor_x": f"{save_disp:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "4", "replay_frame": "4", "play_frame": "3", "flash": "0", "marker": m_save_2, "script_t_ms": "30", "dev_frame": "105" if bad_dev_step else "104", "dev_time_ms": "1045" if bad_dev_time_step else "1040", "level": "l01_escape", "sector": "15", "state": "1", "actor_x": f"{save_disp + depart_disp:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
    ]
    if flash_after_play:
        save_rows.append(
            {"route_idx": "5", "replay_frame": "5", "play_frame": "-1", "flash": "1", "marker": "flash", "script_t_ms": "-1", "dev_frame": "105", "dev_time_ms": "1050", "level": "l01_escape", "sector": "15", "state": "1", "actor_x": "0.0", "actor_y": "0.0", "actor_z": "0.0"}
        )
    _write_route(root / "n64-save_synth.route.csv", save_rows)

    # Route 2: n64-reloaded*.route.csv (flash dev 200, play 0..1 dev 201..202)
    reload_rows = [
        {"route_idx": "0", "replay_frame": "0", "play_frame": "-1", "flash": "1", "marker": "flash", "script_t_ms": "-1", "dev_frame": "200", "dev_time_ms": "2000", "level": "l01_escape", "sector": "15", "state": "0", "actor_x": f"{save_disp + reload_err:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "1", "replay_frame": "1", "play_frame": "0", "flash": "0", "marker": "restored", "script_t_ms": "0", "dev_frame": "201", "dev_time_ms": "2010", "level": "l01_escape", "sector": "15", "state": "0", "actor_x": f"{save_disp + reload_err:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
        {"route_idx": "2", "replay_frame": "2", "play_frame": "1", "flash": "0", "marker": "", "script_t_ms": "10", "dev_frame": "202", "dev_time_ms": "2020", "level": "l01_escape", "sector": "15", "state": "1", "actor_x": f"{save_disp + reload_err + after_disp:.4f}", "actor_y": "0.0", "actor_z": "0.0"},
    ]
    _write_route(root / "n64-reloaded_synth.route.csv", reload_rows)

    src_fnv = src_fnv  # precomputed or updated above
    dds_fnv = dds_fnv  # precomputed or updated above

    # Serial timeline:
    # Default (valid): gap1=3 (0..2), cycle1=3..6 (4 frames), gap2=2 (7..8), cycle2=9..10 (2 frames)
    # Old wrong serial scheme: gap1=5 (0..4), cycle1=5..8, gap2=0, cycle2=9..10
    if old_serial_scheme:
        c1_serials = [5, 6, 7, 8]
        c2_serials = [9, 10]
    else:
        c1_serials = [3, 4, 5, 6]
        c2_serials = [9, 10]

    lines = [
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4.363 impl 1",
        "R5VK game validation warning: Layer name GalaxyOverlayVkLayer does not conform to naming standard (Policy #LLP_LAYER_3)",
        "R5VK game ready hwnd=0000000000000001 slots=2 validation=1",
        "R5VK game device ready extent=2560x1440 validation=1",
        "R5VK live start frame=0",
        "R5VK game first UI present batches=2 vertices=12 descriptors=1 slot=0",
        "R5VK game first present extent=2560x1440 format=44 slot=0",
    ]
    if extra_harmless_log_line:
        lines.append("R5VK deferring world object and model prefetch")
    if forbidden_line:
        lines.append(forbidden_line)
    if bad_warning:
        lines.append("R5VK game validation warning: UnexpectedLayer does not conform")

    # Cycle 1
    lines.extend([
        f"* Game {gen1_load_name} is successfully loaded from file 'saves\\{gen1_load_name}.sav' (0.100s)",
        "R5VK level_Load level=l01_escape bytes=5588481 frame=10",
        "R5VK world staged generation=1 vbs=22 ibs=10 bytes=64034736",
        "R5VK textures begin generation=1 count=403",
        "R5VK textures ready generation=1 count=403",
        "R5VK surface ready generation=1 bindings=549 vbs=22 textures=403",
        "R5VK surface begin generation=1 bindings=549 vbs=22",
        "R5VK world loaded level=l01_escape generation=1",
        "R5VK live entering object creation",
        "- Game configuring : Started",
        "- Game configuring : Finished",
        "immersion_replay: marker baseline frame=0",
        f"LEVELTORCH 101 0 0 77 {torch_states[0]}",
        f"R5VK world recorded generation=1 extent=2560x1440 draws=120 triangles=5000 slot=0 serial={c1_serials[0]}",
        f"R5VK world presented generation=1 serial={c1_serials[0]}",
        f"R5VK flat presented dev=101 serial={c1_serials[0]} menu=0 count=4",
        f"LEVELUI 101 game 2560 1440 4 0123456789abcdef 4 {'ffffffffffffffff' if levelui_digest_mismatch else '0123456789abcdef'} 0",
    ])
    if not drop_nonmarker_torch:
        lines.append("LEVELTORCH 102 1 0 77 0")
    lines.extend([
        f"R5VK world recorded generation=1 extent=2560x1440 draws=120 triangles=5000 slot=1 serial={c1_serials[1]}",
        f"R5VK world presented generation=1 serial={c1_serials[1]}",
        f"R5VK flat presented dev=102 serial={c1_serials[1]} menu=0 count=4",
        "LEVELUI 102 game 2560 1440 4 0123456789abcdef 4 0123456789abcdef 0",
        f"LEVELTORCH 103 2 0 77 {torch_states[1]}",
        "immersion_replay: marker saving frame=2",
        f"R5VK world recorded generation=1 extent=2560x1440 draws=120 triangles=5000 slot=0 serial={c1_serials[2]}",
        f"R5VK world presented generation=1 serial={c1_serials[2]}",
        f"R5VK flat presented dev=103 serial={c1_serials[2]} menu=0 count=4",
        "LEVELUI 103 game 2560 1440 4 0123456789abcdef 4 0123456789abcdef 0",
    ])
    req_dev = vksave_req_dev_override if vksave_req_dev_override is not None else 103
    vksave_lines = [
        f"VKSAVE request dev={req_dev}",
        f"VKSAVE thumbnail dev={thumb_dev} width=2560 height=1440 size=768 source={src_fnv} dds={dds_fnv} bytes={len(dds_bytes)}",
    ]
    if vksave_order_swap:
        vksave_lines.reverse()
    lines.extend(vksave_lines)

    if not drop_saved_log and not saved_after_departed:
        lines.append(f"* Game {gen1_save_log_name} is successfully saved to file 'saves\\{gen1_save_log_name}'")

    lines.extend([
        f"LEVELTORCH 104 3 0 77 {torch_states[2]}",
        "immersion_replay: marker departed frame=3",
        f"R5VK world recorded generation=1 extent=2560x1440 draws=120 triangles=5000 slot=1 serial={c1_serials[3]}",
        f"R5VK world presented generation=1 serial={c1_serials[3]}",
        f"R5VK flat presented dev=104 serial={c1_serials[3]} menu=0 count=4",
        "LEVELUI 104 game 2560 1440 4 0123456789abcdef 4 0123456789abcdef 0",
    ])
    if not drop_saved_log and saved_after_departed:
        lines.append(f"* Game {gen1_save_log_name} is successfully saved to file 'saves\\{gen1_save_log_name}'")

    if continuation_line is not None and continuation_before_done:
        lines.append(continuation_line)
    lines.append("immersion_replay: done frames=4 csv=n64-save_synth.route.csv")
    if continuation_line is not None and not continuation_before_done and not continuation_after_disconnect:
        lines.append(continuation_line)
    if extra_continuation_line:
        lines.append("VKREPLAY continuation dev=104")
    lines.append("R5VK live disconnect pending_start=1 frame=105")
    if continuation_line is not None and continuation_after_disconnect:
        lines.append(continuation_line)
    lines.extend([
        "- Disconnect",
        "~ ObjectResources unload...",
        "~ ObjectResources unload completed!",
        "R5VK world unloaded generation=1",
        "LEVELTEX unload 403",
        "R5VK level_Unload frame=106",
    ])

    # Cycle 2 (reload vkn64slot.sav)
    gen2_file_name = gen2_save_name if gen2_save_name.endswith(".sav") else f"{gen2_save_name}.sav"
    lines.extend([
        "R5VK live start frame=190",
        f"* Game {gen2_save_name} is successfully loaded from file 'saves\\{gen2_file_name}' (0.120s)",
        "R5VK level_Load level=l01_escape bytes=5588481 frame=191",
        "R5VK world staged generation=2 vbs=22 ibs=10 bytes=64034736",
        "R5VK textures begin generation=2 count=403",
        "R5VK textures ready generation=2 count=403",
        "R5VK surface ready generation=2 bindings=549 vbs=22 textures=403",
        "R5VK surface begin generation=2 bindings=549 vbs=22",
        "R5VK world loaded level=l01_escape generation=2",
        "R5VK live entering object creation",
        "- Game configuring : Started",
        "- Game configuring : Finished",
        f"LEVELTORCH 201 0 0 {restored_torch_id} {torch_states[3]}",
        "immersion_replay: marker restored frame=0",
        f"R5VK world recorded generation=2 extent=2560x1440 draws=115 triangles=4800 slot=1 serial={c2_serials[0]}",
        f"R5VK world presented generation=2 serial={c2_serials[0]}",
        f"R5VK flat presented dev=201 serial={c2_serials[0]} menu=0 count=3",
        "LEVELUI 201 game 2560 1440 3 fedcba9876543210 3 fedcba9876543210 0",
        f"LEVELTORCH 202 1 0 {restored_torch_id} {torch_states[3]}",
        f"R5VK world recorded generation=2 extent=2560x1440 draws=115 triangles=4800 slot=0 serial={c2_serials[1]}",
        f"R5VK world presented generation=2 serial={c2_serials[1]}",
        f"R5VK flat presented dev=202 serial={c2_serials[1]} menu=0 count=3",
        "LEVELUI 202 game 2560 1440 3 fedcba9876543210 3 fedcba9876543210 0",
        "immersion_replay: done frames=2 csv=n64-reloaded_synth.route.csv",
        "- Disconnect",
        "~ ObjectResources unload...",
        "~ ObjectResources unload completed!",
        "R5VK world unloaded generation=2",
    ])
    if not drop_gen2_unload:
        lines.append("LEVELTEX unload 403")
    lines.append("R5VK level_Unload frame=210")

    if torch_error_line:
        lines.append("LEVELTORCH error 102 1 0 absent")

    # VKUIDIAG + VKUIDRAW rows
    diag_devs = [101, 150, 201]
    if diag_count_override is not None:
        diag_states_list = [1, 0, 1] + [1] * (diag_count_override - 3)
        diag_devs = [101, 150] + [201 + i for i in range(diag_count_override - 2)]
    else:
        diag_states_list = list(diag_states)

    for idx_d, (d_dev, reg) in enumerate(zip(diag_devs, diag_states_list)):
        if reg == 1:
            draws_n = 4 if d_dev == 101 else 3
            if diag_draws_mismatch and idx_d == 0:
                draws_n = 99
            logged_n = 0 if (diag_zero_logged and idx_d == 0) else 2
        else:
            draws_n = 0
            logged_n = 0
        lines.append(f"VKUIDIAG dev={d_dev} registered={reg} draws={draws_n} logged={logged_n}")
        for o in range(logged_n):
            if drop_vkuidraw and idx_d == 0 and o == 1:
                continue
            lines.append(f"VKUIDRAW dev={d_dev} ord={o} digest={o + 1:016x} name={o + 10:016x} image={o + 20:016x}")
        if extra_vkuidraw and idx_d == 0:
            lines.append(f"VKUIDRAW dev={d_dev} ord=2 digest=0000000000000099 name=0000000000000099 image=0000000000000099")

    # Teardown: uiPresented = 5, flat_presented = 6, presented = 11, begun = 11 + begun_delta
    begun = 11 + begun_delta
    lines.extend([
        "R5VK game closing",
        "VKUI teardown texturedBatches=4 texturedTriangles=14 fontBatches=0 fontGlyphQuads=0 scissoredBatches=1 drawFailures=0",
        "R5VK game vkwsi: destroyed (swapchains created=1 destroyed=1)",
        "R5VK game UI teardown uiFrames=5 uiPresented=5 texturesCreated=4 texturesDestroyed=4 handlesReleased=4 liveTextureBytes=0 handlesAtShutdown=0",
        f"R5VK game teardown begun={begun} presented=11 swapchainsCreated=1 swapchainsDestroyed=1 validationErrors={validation_errors} validationWarnings=0",
        "R5VK game exit=0",
    ])
    (root / "game.log").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return root


class CheckSaveSlotTests(unittest.TestCase):
    def test_positive_dxt5_and_repeat_tolerates_sav_and_lineno_diffs(self):
        with tempfile.TemporaryDirectory() as tmp:
            p1 = _build_synthetic_run(Path(tmp) / "run1")
            p2 = _build_synthetic_run(
                Path(tmp) / "run2",
                sav_override=_make_valid_sav(uncompressed_size=4096, payload=b"\x09\x08\x07\x06" * 32),
                extra_harmless_log_line=True,
            )
            rep = checker.verify(p1, p2)
            self.assertTrue(rep["ok"], rep)
            self.assertEqual(rep["pinned_sha"], "d42c2df5f")
            self.assertEqual(rep["primary"]["loaded_saves"][1]["file"], "vkn64slot.sav")
            self.assertEqual(rep["primary"]["ui_serial_gaps"], [3, 2])
            blob = json.dumps(rep, allow_nan=False)
            self.assertNotIn(tmp, blob)
            self.assertNotRegex(blob, r"[A-Za-z]:[/\\]")

    def test_positive_dx10_bc3(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = _build_synthetic_run(Path(tmp), dds_fourcc=b"DX10")
            rep = checker.verify(p)
            self.assertTrue(rep["ok"], rep)
            self.assertEqual(rep["primary"]["save_slot"]["dds_header"]["format"], "DX10(dxgi=77)")

    def test_cli_nonzero_on_failure_and_pathless(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = _build_synthetic_run(Path(tmp), run_overrides={"restored": False})
            script = Path(__file__).resolve().with_name("check_save_slot.py")
            proc = subprocess.run(
                [sys.executable, "-B", str(script), str(p)],
                capture_output=True,
                text=True,
            )
            self.assertEqual(proc.returncode, 1)
            rep = json.loads(proc.stdout)
            self.assertFalse(rep["ok"])
            self.assertNotIn(tmp, proc.stdout)
            self.assertNotRegex(proc.stdout, r"[A-Za-z]:[/\\]")

    def test_negative_run_json_flags_hashes_and_inputs(self):
        valid_inputs = [
            {"file": k, "dst": f"synth_appdata/{k}", "sha256": v.upper()}
            for k, v in checker.EXPECTED_SAVE_INPUT_HASHES.items()
        ]
        base_flags = (
            "-renderer_r5_vk -vk_validation -vk_world -vk_textures -vk_surface "
            "-vk_live -level_ui -level_hands -immersion_reference -immersion_sim "
            "-immersion_replay immersion_replay\\n64-save.imr"
        )
        for label, overrides in (
            ("exit1", {"exit": 1}),
            ("missing_flag", {"args": "-renderer_r5_vk -vk_validation -immersion_replay n64-save.imr -vk_replay_next immersion_replay\\n64-reloaded.imr"}),
            ("wrong_replay", {"args": "-renderer_r5_vk -vk_validation -vk_world -vk_textures -vk_surface -vk_live -level_ui -level_hands -immersion_reference -immersion_sim -immersion_replay other.imr -vk_replay_next immersion_replay\\n64-reloaded.imr"}),
            ("missing_vk_replay_next", {"args": base_flags}),
            ("duplicate_vk_replay_next", {"args": f"{base_flags} -vk_replay_next immersion_replay\\n64-reloaded.imr -vk_replay_next immersion_replay\\n64-reloaded.imr"}),
            ("wrong_vk_replay_next_target", {"args": f"{base_flags} -vk_replay_next immersion_replay\\other.imr"}),
            ("wrong_vk_replay_next_bare", {"args": f"{base_flags} -vk_replay_next n64-reloaded.imr"}),
            ("missing_vk_replay_next_val", {"args": f"{base_flags} -vk_replay_next"}),
            ("missing_slot_hashes", {"slotHashes": {}}),
            ("missing_dds_slot_hash", {"slotHashes": {"vkn64slot.sav": "a" * 64}}),
            ("wrong_sav_slot_hash", {"slotHashes": {"vkn64slot.sav": "0" * 64, "vkn64slot.dds": "0" * 64}}),
            ("missing_test_sav_sha", {"testSavSha256": ""}),
            ("malformed_test_sav_sha", {"testSavSha256": "not-a-sha"}),
            ("duplicate_save_inputs", {"saveInputs": [valid_inputs[0], valid_inputs[0], valid_inputs[1]]}),
            ("wrong_save_input_hash", {"saveInputs": [valid_inputs[0], valid_inputs[1], {"file": "n64-load.ltx", "sha256": "0" * 64}]}),
        ):
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), run_overrides=overrides)
                self.assertFalse(checker.verify(p)["ok"])

        # Fresh save SHA256 equal to testSavSha256 must fail.
        with tempfile.TemporaryDirectory() as tmp:
            sav = _make_valid_sav()
            p = _build_synthetic_run(
                Path(tmp),
                sav_override=sav,
                run_overrides={"testSavSha256": _sha256_upper(sav)},
            )
            self.assertFalse(checker.verify(p)["ok"])

    def test_negative_sav_binary_corruption_and_missing(self):
        cases = (
            ("bogus_text", b"XRAY_SAV_SYNTH_V1" * 64),
            ("empty", b""),
            ("bad_tag", struct.pack("<3I", 1, 10, 4096) + checker.ZSTD_MAGIC + b"\x01\x02"),
            ("bad_version", struct.pack("<3I", 0, 9, 4096) + checker.ZSTD_MAGIC + b"\x01\x02"),
            ("zero_uncompressed", struct.pack("<3I", 0, 10, 0) + checker.ZSTD_MAGIC + b"\x01\x02"),
            ("bad_zstd_magic", struct.pack("<3I", 0, 10, 4096) + b"\x00\x00\x00\x00\x01\x02"),
            ("empty_zstd_payload", struct.pack("<3I", 0, 10, 4096) + checker.ZSTD_MAGIC),
        )
        for label, bad_sav in cases:
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), sav_override=bad_sav)
                self.assertFalse(checker.verify(p)["ok"])

        with tempfile.TemporaryDirectory() as tmp:
            p = _build_synthetic_run(Path(tmp))
            (p / "vkn64slot.sav").unlink()
            self.assertFalse(checker.verify(p)["ok"])

    def test_negative_log_serial_and_save_binding(self):
        cases = (
            ("forbidden_fatal", {"forbidden_line": "FATAL ERROR synthetic"}),
            ("bad_warning", {"bad_warning": True}),
            ("validation_errors", {"validation_errors": 1}),
            ("unbalanced_begun", {"begun_delta": 1}),
            ("old_wrong_serial_scheme", {"old_serial_scheme": True}),
            ("drop_unload", {"drop_gen2_unload": True}),
            ("wrong_gen1_load", {"gen1_load_name": "other"}),
            ("drop_saved_log", {"drop_saved_log": True}),
            ("saved_name_no_ext", {"gen1_save_log_name": "vkn64slot"}),
            ("saved_after_departed", {"saved_after_departed": True}),
            ("wrong_gen2_save", {"gen2_save_name": "other_slot"}),
            ("torch_error", {"torch_error_line": True}),
            ("drop_nonmarker_torch", {"drop_nonmarker_torch": True}),
            ("levelui_digest_mismatch", {"levelui_digest_mismatch": True}),
            ("missing_continuation", {"continuation_line": None}),
            ("duplicate_continuation", {"extra_continuation_line": True}),
            ("malformed_continuation", {"continuation_line": "VKREPLAY continuation dev=abc"}),
            ("continuation_before_done", {"continuation_before_done": True}),
            ("continuation_after_disconnect", {"continuation_after_disconnect": True}),
        )
        for label, kw in cases:
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), **kw)
                self.assertFalse(checker.verify(p)["ok"])

    def test_negative_routes_clocks_and_torch(self):
        cases = (
            ("short_save_disp", {"save_disp": 0.4}),
            ("short_depart_disp", {"depart_disp": 0.5}),
            ("large_reload_err", {"reload_err": 0.30}),
            ("short_after_disp", {"after_disp": 0.2}),
            ("swap_save_markers", {"swap_save_markers": True}),
            ("bad_dev_step", {"bad_dev_step": True}),
            ("bad_dev_time_step", {"bad_dev_time_step": True}),
            ("bad_script_t", {"bad_script_t": True}),
            ("flash_after_play", {"flash_after_play": True}),
            ("bad_torch_baseline", {"torch_states": (1, 1, 0, 1)}),
            ("bad_torch_restored", {"torch_states": (0, 1, 0, 0)}),
            ("diff_torch_id", {"restored_torch_id": 88}),
        )
        for label, kw in cases:
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), **kw)
                self.assertFalse(checker.verify(p)["ok"])

    def test_negative_thumbnail_swapped_flat_corrupt_and_header(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = _build_synthetic_run(Path(tmp), dds_variant=1)
            self.assertFalse(checker.verify(p)["ok"])
        with tempfile.TemporaryDirectory() as tmp:
            p = _build_synthetic_run(Path(tmp), src_variant=2, dds_variant=2)
            self.assertFalse(checker.verify(p)["ok"])
        with tempfile.TemporaryDirectory() as tmp:
            corrupt = _build_dds(b"\x00" * checker.THUMB_PAYLOAD_BYTES)
            p = _build_synthetic_run(Path(tmp), dds_override=corrupt)
            self.assertFalse(checker.verify(p)["ok"])

        _, _, valid_dds, _ = _cached_source_and_dds(0, b"DXT5")
        payload = valid_dds[128:]
        for label, bad_dds in (
            ("wrong_dims", _build_dds(payload, width=512, height=512)),
            ("multi_mip", _build_dds(payload, mip_count=2)),
            ("wrong_fourcc", _build_dds(payload, fourcc=b"DXT1")),
            ("truncated", valid_dds[:-16]),
        ):
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), dds_override=bad_dds)
                self.assertFalse(checker.verify(p)["ok"])

        for label, kw in (
            ("vksave_swap", {"vksave_order_swap": True}),
            ("vksave_far_dev", {"vksave_thumb_dev_override": 199}),
            ("stale_thumb_before_saving", {"vksave_req_dev_override": 102, "vksave_thumb_dev_override": 102}),
            ("stale_thumb_before_req", {"vksave_req_dev_override": 104, "vksave_thumb_dev_override": 103}),
            ("nonopaque_source", {"src_alpha": 254}),
            ("nonopaque_dds", {"dds_alpha": 254}),
            ("reversed_thumbnail", {"reversed_dds": True}),
        ):
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), **kw)
                self.assertFalse(checker.verify(p)["ok"])

    def test_negative_vkuidiag_and_repeat_regressions(self):
        for label, kw in (
            ("wrong_transitions", {"diag_states": (1, 1, 1)}),
            ("over_cap_128", {"diag_count_override": 129}),
            ("draws_mismatch", {"diag_draws_mismatch": True}),
            ("zero_logged_registered", {"diag_zero_logged": True}),
            ("drop_vkuidraw", {"drop_vkuidraw": True}),
            ("extra_vkuidraw", {"extra_vkuidraw": True}),
        ):
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                p = _build_synthetic_run(Path(tmp), **kw)
                self.assertFalse(checker.verify(p)["ok"])

        # Same run path passed twice must be rejected.
        with tempfile.TemporaryDirectory() as tmp:
            p1 = _build_synthetic_run(Path(tmp) / "r1")
            rep_same = checker.verify(p1, p1)
            self.assertFalse(rep_same["ok"])
            checks_same = {c["id"]: c["ok"] for c in rep_same["checks"]}
            self.assertFalse(checks_same["repeat_distinct_paths"])

        # Mutate VKUIDRAW digest across repeat.
        with tempfile.TemporaryDirectory() as tmp:
            p1 = _build_synthetic_run(Path(tmp) / "r1")
            p2 = _build_synthetic_run(Path(tmp) / "r2")
            log2 = (p2 / "game.log").read_text(encoding="utf-8")
            log2 = log2.replace("digest=0000000000000001", "digest=00000000000000ff", 1)
            (p2 / "game.log").write_text(log2, encoding="utf-8")
            rep = checker.verify(p1, p2)
            self.assertFalse(rep["ok"])
            checks = {c["id"]: c["ok"] for c in rep["checks"]}
            self.assertTrue(checks["primary_run"])
            self.assertTrue(checks["repeat_run"])
            self.assertFalse(checks["repeat_vkuidiag_exact"])

        # Mutate marker position across repeat.
        with tempfile.TemporaryDirectory() as tmp:
            p1 = _build_synthetic_run(Path(tmp) / "r1", save_disp=2.0)
            p2 = _build_synthetic_run(Path(tmp) / "r2", save_disp=2.5)
            rep = checker.verify(p1, p2)
            self.assertFalse(rep["ok"])
            checks = {c["id"]: c["ok"] for c in rep["checks"]}
            self.assertFalse(checks["repeat_markers_and_torch_exact"])


if __name__ == "__main__":
    unittest.main()

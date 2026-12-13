#!/usr/bin/env python3
"""Offline validator for world-render plane capture directories (main view).

Python 3.11 + NumPy. CPU only. No D3D/DXGI/Vulkan dependencies.
Author: glm-5.3-flash. Receipt integer bounds by GPT-6.3 Astra (Codex).

Validates:
- Exact file set main.issued, main.id.raw, main.color.raw, main.depth.raw:
  no missing, no extra, no symlinks/path tricks.
- main.issued: nonempty ASCII, LF-only with trailing LF, one row per actual
  submission, 10 space-separated unsigned decimal uint32 fields (ordinal
  visual material vb ib stride baseVertex vertexCount firstIndex indexCount),
  ordinal contiguous from 0, unique visual, positive vertex/index counts,
  indexCount multiple of 3, stride >= 12, material within 24 bits,
  visual + 1 within uint32 (overflow guarded).
- Raw planes: tightly packed little-endian 4 bytes per pixel, row-major W*H,
  exact 4*W*H bytes each (size checked before read).
- Every pixel validated against the issued mapping without hostile-ID-sized
  allocation: id = visual + 1 or 0 (background), color = material |
  0xff000000 or 0, depth finite in [0, 1] and exactly 1.0 iff background,
  nonempty foreground.
- Optional --reference DIR: same full validation, exact issued receipt
  equality and byte-for-byte raw equality (per-plane changed pixel counts are
  reported even when receipts fail).

Conventions reused from tools/renderer_research/level_draw/level_draw.py
@ ad9dcf4b0: lstat regular-file guard, exact dump-file set scan, raw
size-before-read guard, bounded sorted-ID lookup (searchsorted) for unbound
hostile IDs, fg/bg color and depth rules, receipt parsing tokens, strict
JSON (allow_nan=False), exit codes 0 ok / 1 rejected / 2 usage.

Usage:
    python -B check_world_planes.py DIR --width W --height H [--reference DIR]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import stat
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

MAX_RENDER_DIM = 16384
VIEW = "main"
CAPTURE_FILES = ("main.issued", "main.id.raw", "main.color.raw", "main.depth.raw")
EXPECTED_CAPTURE_FILES = frozenset(CAPTURE_FILES)
UINT_RE = re.compile(r"^\d+$")
UINT32_MAX = 0xFFFFFFFF
MIN_STRIDE = 12
FG_COLOR_MASK = 0xFF000000
DEPTH_CLEAR = np.float32(1.0)


@dataclass
class ParsedCapture:
    label: str
    dir_path: str
    width: int
    height: int
    errors: list[str] = field(default_factory=list)
    rows: list[tuple[int, ...]] | None = None
    receipt_meta: dict[str, Any] | None = None
    output_meta: dict[str, Any] = field(default_factory=dict)
    raw_bytes: dict[str, bytes] = field(default_factory=dict)


# provenance: level_draw.py@ad9dcf4b0 parse_uint
def parse_uint(tok: str) -> int | None:
    if len(tok) > 10 or (len(tok) > 1 and tok.startswith("0")) or not UINT_RE.fullmatch(tok):
        return None
    return int(tok)


# provenance: level_draw.py@ad9dcf4b0 lstat_regular_file
def lstat_regular_file(path: Path) -> tuple[os.stat_result | None, str | None]:
    try:
        st = os.lstat(path)
    except OSError as e:
        return None, str(e)
    if stat.S_ISLNK(st.st_mode):
        return None, "symlink"
    if not stat.S_ISREG(st.st_mode):
        return None, "not_regular_file"
    return st, None


def validate_issued_rows(rows: list[tuple[int, ...]], run: ParsedCapture) -> None:
    # provenance: level_draw.py@ad9dcf4b0 material/visual/stride row rules
    seen_visuals: set[int] = set()
    for expected_ordinal, row in enumerate(rows):
        (ordinal, visual, material, _vb, _ib, stride, _base_vertex,
         vertex_count, _first_index, index_count) = row
        if ordinal != expected_ordinal:
            run.errors.append(
                f"ordinal_not_contiguous_{VIEW}_line_{expected_ordinal + 1}:{ordinal}!={expected_ordinal}"
            )
        if visual in seen_visuals:
            run.errors.append(f"duplicate_visual_{VIEW}:{visual}")
        seen_visuals.add(visual)
        if material > 0xFFFFFF:
            run.errors.append(f"material_exceeds_24bits_{VIEW}_ord_{ordinal}:{material}")
        if visual + 1 > UINT32_MAX:
            run.errors.append(f"visual_id_overflow_{VIEW}_ord_{ordinal}:{visual}")
        if stride < MIN_STRIDE:
            run.errors.append(f"stride_below_minimum_{VIEW}_ord_{ordinal}:{stride}")
        if vertex_count == 0:
            run.errors.append(f"zero_vertex_count_{VIEW}_ord_{ordinal}")
        if index_count == 0:
            run.errors.append(f"zero_index_count_{VIEW}_ord_{ordinal}")
        elif index_count % 3 != 0:
            run.errors.append(f"index_count_not_multiple_of_3_{VIEW}_ord_{ordinal}:{index_count}")


# provenance: level_draw.py@ad9dcf4b0 parse_receipt
def parse_issued(path: Path, run: ParsedCapture) -> None:
    st, stat_err = lstat_regular_file(path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_receipt_{VIEW}")
        return
    if stat_err is not None or st is None:
        run.errors.append(f"receipt_read_error_{VIEW}:{stat_err}")
        return
    if st.st_size == 0:
        run.errors.append(f"empty_receipt:{VIEW}")
        return
    try:
        raw = path.read_bytes()
    except OSError as e:
        run.errors.append(f"receipt_read_error_{VIEW}:{e}")
        return
    if b"\r" in raw:
        run.errors.append(f"crlf_in_receipt:{VIEW}")
        return
    if not raw.endswith(b"\n"):
        run.errors.append(f"missing_trailing_lf_receipt:{VIEW}")
        return
    try:
        text = raw[:-1].decode("ascii")
    except UnicodeDecodeError:
        run.errors.append(f"non_ascii_receipt:{VIEW}")
        return

    rows: list[tuple[int, ...]] = []
    for idx, line in enumerate(text.split("\n"), 1):
        if not line:
            run.errors.append(f"blank_row_receipt_{VIEW}_line_{idx}")
            return
        parts = line.split(" ")
        if len(parts) != 10:
            run.errors.append(f"malformed_receipt_{VIEW}_line_{idx}")
            return
        vals: list[int] = []
        for tok in parts:
            v = parse_uint(tok)
            if v is None:
                run.errors.append(f"non_uint_receipt_{VIEW}_line_{idx}")
                return
            if v > UINT32_MAX:
                run.errors.append(f"receipt_uint_overflow_{VIEW}_line_{idx}:{v}")
                return
            vals.append(v)
        rows.append(tuple(vals))

    validate_issued_rows(rows, run)
    run.rows = rows
    run.receipt_meta = {
        "path": str(path),
        "count": len(rows),
        "sha256": hashlib.sha256(raw).hexdigest(),
    }


# provenance: level_draw.py@ad9dcf4b0 validate_dump directory scan
def scan_capture_dir(dir_path: Path, run: ParsedCapture) -> set[str] | None:
    try:
        dst = os.lstat(dir_path)
    except OSError:
        run.errors.append(f"invalid_capture_dir:{dir_path}")
        return None
    if stat.S_ISLNK(dst.st_mode) or not stat.S_ISDIR(dst.st_mode):
        run.errors.append(f"invalid_capture_dir:{dir_path}")
        return None

    found_names: set[str] = set()
    try:
        with os.scandir(dir_path) as it:
            for entry in it:
                if entry.is_symlink():
                    run.errors.append(f"symlink_in_dump:{entry.name}")
                    continue
                if not entry.is_file(follow_symlinks=False):
                    run.errors.append(f"non_regular_entry_in_dump:{entry.name}")
                    continue
                found_names.add(entry.name)
    except OSError as e:
        run.errors.append(f"dump_scan_error:{e}")
        return None

    missing = sorted(EXPECTED_CAPTURE_FILES - found_names)
    extra = sorted(found_names - EXPECTED_CAPTURE_FILES)
    if missing:
        run.errors.append(f"missing_dump_files:{','.join(missing)}")
    if extra:
        run.errors.append(f"extra_dump_files:{','.join(extra)}")
    return found_names


def validate_capture(dir_path: Path, width: int, height: int, label: str) -> ParsedCapture:
    run = ParsedCapture(label=label, dir_path=str(dir_path), width=width, height=height)
    found = scan_capture_dir(dir_path, run)
    if found is None:
        return run

    if f"{VIEW}.issued" in found:
        parse_issued(dir_path / f"{VIEW}.issued", run)

    expected_bytes = width * height * 4
    view_raw: dict[str, bytes] = {}
    meta: dict[str, Any] = {}
    for kind in ("id", "color", "depth"):
        fname = f"{VIEW}.{kind}.raw"
        if fname not in found:
            continue
        raw_path = dir_path / fname
        st, stat_err = lstat_regular_file(raw_path)
        if stat_err == "symlink":
            run.errors.append(f"symlink_in_dump:{fname}")
            continue
        if stat_err is not None or st is None:
            run.errors.append(f"raw_stat_error_{fname}:{stat_err}")
            continue
        if st.st_size != expected_bytes:
            run.errors.append(f"raw_size_mismatch_{VIEW}_{kind}:{st.st_size}!={expected_bytes}")
            continue
        try:
            raw = raw_path.read_bytes()
        except OSError as e:
            run.errors.append(f"raw_read_error_{fname}:{e}")
            continue
        if len(raw) != expected_bytes:
            run.errors.append(f"raw_size_mismatch_{VIEW}_{kind}:{len(raw)}!={expected_bytes}")
            continue
        view_raw[kind] = raw
        meta[kind] = {"bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}

    id_arr: np.ndarray | None = None
    fg: np.ndarray | None = None
    if "id" in meta:
        id_arr = np.frombuffer(view_raw["id"], dtype="<u4").reshape((height, width))
        fg = id_arr != 0
        fg_count = int(np.count_nonzero(fg))
        meta["id"]["foreground_pixels"] = fg_count
        meta["id"]["background_pixels"] = int(id_arr.size - fg_count)
        if fg_count == 0:
            run.errors.append(f"empty_foreground:{VIEW}")
        else:
            fg_ids = id_arr[fg]
            meta["id"]["visible_id_count"] = int(np.unique(fg_ids).size)

            vis_to_mat: dict[int, int | None] = {}
            for row in run.rows or []:
                ordinal, visual, material = row[0], row[1], row[2]
                if visual + 1 > UINT32_MAX:
                    continue  # id is not representable; already reported
                if visual not in vis_to_mat:
                    vis_to_mat[visual] = material if material <= 0xFFFFFF else None
                elif vis_to_mat[visual] != material:
                    vis_to_mat[visual] = None

            # Bounded lookup sorted by expected ID (visual + 1); no allocation
            # sized by hostile IDs. provenance: level_draw.py@ad9dcf4b0
            sorted_visuals = sorted(vis_to_mat.keys())
            expected_ids = np.array([v + 1 for v in sorted_visuals], dtype="<u4")
            expected_colors = np.array(
                [(vis_to_mat[v] | FG_COLOR_MASK) if vis_to_mat[v] is not None else 0 for v in sorted_visuals],
                dtype="<u4",
            )
            has_expected_color = np.array([vis_to_mat[v] is not None for v in sorted_visuals], dtype=bool)

            if expected_ids.size == 0:
                run.errors.append(f"unbound_id_{VIEW}:count={fg_count}_sample={int(fg_ids[0]) - 1}")
            else:
                pos = np.searchsorted(expected_ids, fg_ids)
                in_bounds = pos < expected_ids.size
                matched = np.zeros(fg_ids.shape, dtype=bool)
                matched[in_bounds] = expected_ids[pos[in_bounds]] == fg_ids[in_bounds]
                if not np.all(matched):
                    unbound_vals = fg_ids[~matched]
                    run.errors.append(
                        f"unbound_id_{VIEW}:count={int(unbound_vals.size)}_sample={int(unbound_vals[0]) - 1}"
                    )

                if "color" in meta:
                    color_u32 = np.frombuffer(view_raw["color"], dtype="<u4").reshape((height, width))
                    fg_colors = color_u32[fg]
                    matched_pos = pos[matched]
                    check_color_mask = has_expected_color[matched_pos]
                    if np.any(check_color_mask):
                        mismatches = fg_colors[matched][check_color_mask] != expected_colors[
                            matched_pos[check_color_mask]
                        ]
                        bad_fg_color = int(np.count_nonzero(mismatches))
                        if bad_fg_color > 0:
                            run.errors.append(f"fg_color_mismatch_{VIEW}:pixels={bad_fg_color}")

            if "color" in meta:
                color_u32 = np.frombuffer(view_raw["color"], dtype="<u4").reshape((height, width))
                bg_nonzero = int(np.count_nonzero(color_u32[~fg] != 0))
                if bg_nonzero > 0:
                    run.errors.append(f"nonzero_bg_color_{VIEW}:pixels={bg_nonzero}")

    if "depth" in meta:
        depth_arr = np.frombuffer(view_raw["depth"], dtype="<f4").reshape((height, width))
        finite_mask = np.isfinite(depth_arr)
        if not np.all(finite_mask):
            bad = int(depth_arr.size - np.count_nonzero(finite_mask))
            run.errors.append(f"nonfinite_depth_{VIEW}:pixels={bad}")
        else:
            oob_mask = (depth_arr < 0.0) | (depth_arr > 1.0)
            if np.any(oob_mask):
                bad = int(np.count_nonzero(oob_mask))
                run.errors.append(f"out_of_range_depth_{VIEW}:pixels={bad}")
            meta["depth"]["min"] = float(np.min(depth_arr))
            meta["depth"]["max"] = float(np.max(depth_arr))

        if id_arr is not None and fg is not None:
            bg_bad_depth = int(np.count_nonzero((~fg) & (depth_arr != DEPTH_CLEAR)))
            if bg_bad_depth > 0:
                run.errors.append(f"bg_depth_not_one_{VIEW}:pixels={bg_bad_depth}")
            fg_bad_depth = int(np.count_nonzero(fg & (depth_arr == DEPTH_CLEAR)))
            if fg_bad_depth > 0:
                run.errors.append(f"fg_depth_is_one_{VIEW}:pixels={fg_bad_depth}")

    run.raw_bytes = view_raw
    run.output_meta = meta
    return run


def serialize_capture(run: ParsedCapture) -> dict[str, Any]:
    outputs = run.output_meta
    id_meta = outputs.get("id", {})
    depth_meta = outputs.get("depth", {})
    return {
        "label": run.label,
        "dir": run.dir_path,
        "issued": run.receipt_meta or {},
        "issued_rows": len(run.rows) if run.rows is not None else 0,
        "outputs": outputs,
        "foreground_pixels": id_meta.get("foreground_pixels", 0),
        "background_pixels": id_meta.get("background_pixels", 0),
        "visible_id_count": id_meta.get("visible_id_count", 0),
        "depth_min": depth_meta.get("min"),
        "depth_max": depth_meta.get("max"),
        "errors": run.errors,
    }


# provenance: level_draw.py@ad9dcf4b0 compare_pair (receipts + raw changed pixels)
def compare_reference(primary: ParsedCapture, reference: ParsedCapture) -> dict[str, Any]:
    errors: list[str] = []
    receipts_exact = bool(
        primary.rows is not None and reference.rows is not None and primary.rows == reference.rows
    )
    if not receipts_exact:
        errors.append(f"reference_receipt_mismatch_{VIEW}")

    images: dict[str, Any] = {}
    for kind in ("id", "color", "depth"):
        bytes_a = primary.raw_bytes.get(kind)
        bytes_b = reference.raw_bytes.get(kind)
        if bytes_a is None or bytes_b is None:
            continue
        exact_bytes = bytes_a == bytes_b
        info: dict[str, Any] = {"exact_bytes": exact_bytes, "bytes": len(bytes_a)}
        if exact_bytes:
            info["total_pixels"] = len(bytes_a) // 4
            info["changed_pixels"] = 0
        else:
            if kind == "color":
                arr_a = np.frombuffer(bytes_a, dtype=np.uint8).reshape((-1, 4))
                arr_b = np.frombuffer(bytes_b, dtype=np.uint8).reshape((-1, 4))
                changed = int(np.count_nonzero(np.any(arr_a != arr_b, axis=-1)))
            else:
                arr_a = np.frombuffer(bytes_a, dtype="<u4")
                arr_b = np.frombuffer(bytes_b, dtype="<u4")
                changed = int(np.count_nonzero(arr_a != arr_b))
            info["total_pixels"] = int(arr_a.shape[0])
            info["changed_pixels"] = changed
            errors.append(f"reference_raw_mismatch_{VIEW}_{kind}:changed_pixels={changed}")
        images[kind] = info

    return {
        "receipts_exact_match": receipts_exact,
        "images": images,
        "errors": errors,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate world-render plane capture directories.")
    parser.add_argument("capture", type=Path, help="Capture directory with main.issued and main.{id,color,depth}.raw")
    parser.add_argument("--width", type=int, required=True, help="Plane width in pixels")
    parser.add_argument("--height", type=int, required=True, help="Plane height in pixels")
    parser.add_argument(
        "--reference", type=Path, default=None,
        help="Optional reference capture directory requiring exact equality",
    )
    args = parser.parse_args(argv)

    if args.width <= 0 or args.height <= 0:
        print("Error: --width and --height must be positive", file=sys.stderr)
        return 2
    if args.width > MAX_RENDER_DIM or args.height > MAX_RENDER_DIM:
        print(f"Error: --width and --height must not exceed {MAX_RENDER_DIM}", file=sys.stderr)
        return 2

    primary = validate_capture(args.capture, args.width, args.height, "primary")
    report: dict[str, Any] = {
        "ok": False,
        "mode": "reference" if args.reference is not None else "single",
        "width": args.width,
        "height": args.height,
        "primary": serialize_capture(primary),
    }
    all_errors = list(primary.errors)

    if args.reference is not None:
        reference = validate_capture(args.reference, args.width, args.height, "reference")
        comparison = compare_reference(primary, reference)
        report["reference"] = serialize_capture(reference)
        report["reference_comparison"] = comparison
        all_errors.extend(reference.errors)
        all_errors.extend(comparison["errors"])

    report["errors"] = all_errors
    report["ok"] = len(all_errors) == 0

    print(json.dumps(report, indent=2, allow_nan=False))

    if not report["ok"]:
        for err in all_errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

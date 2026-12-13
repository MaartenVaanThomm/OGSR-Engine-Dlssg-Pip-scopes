#!/usr/bin/env python3
"""Offline validator for N2 M2/M3/M4 per-view level diagnostic dumps and logs.

Python 3.11 + NumPy. CPU only. No D3D/DXGI/Vulkan dependencies.

Validates:
- Exact LEVELDRAW sequence per view (pip then main) at --play, same device frame
  as R4DRAW and LEVELINV ordered static blocks.
- Separate LEVELDRAW_FILTER prefix consistency if present.
- Any LEVELDRAW error or LEVELDRAW_FAULT marker fails immediately.
- Full cross-check against LEVELINV draw rows (reason=ok, pass=0, type=0, set=n,
  non-LOD, range=ok, shader starting with 'default/'), LEVELINV shader,
  LEVELINV vb n (stride, layout s0:o0:f3:pos0, vertex count bound), and
  LEVELINV ib n (index count bound).
- R4SNAP matrix W=identity and live V@P camera within R4DRAW static scopes
  (atol=2e-6, rtol=2e-7 in float64 vs LEVELDRAW vp).
- Exact 8 dump files (pip/main x id.raw/color.raw/depth.raw/issued), no missing,
  no extra, no symlinks/path tricks.
- Exact receipt match against LEVELDRAW draw rows.
- Raw image sizes, non-empty foreground, bound visual IDs, finite depth in [0, 1].
- Optional pair mode (--other-log, --other-dump): exact VP bits, exact draw
  and receipt sequences, and exact byte-for-byte raw image equality (reporting
  ID/color/depth changed pixels even if receipts fail).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import stat
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

MAX_RENDER_DIM = 16384
HEX8_RE = re.compile(r"^[0-9a-fA-F]{8}$")
UINT_RE = re.compile(r"^\d+$")
LOG_PREFIX_RE = re.compile(
    r"^(?:\[\d{2}\.\d{2}\.\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?(.*)$"
)

EXPECTED_VIEWS = ("pip", "main")
EXPECTED_DUMP_FILES = frozenset(
    f"{view}.{ext}"
    for view in EXPECTED_VIEWS
    for ext in ("id.raw", "color.raw", "depth.raw", "issued")
)


@dataclass
class DrawRecord:
    ordinal: int
    visual: int
    material: int
    vb: int
    ib: int
    stride: int
    base_vertex: int
    vertex_count: int
    first_index: int
    index_count: int

    def as_tuple(self) -> tuple[int, ...]:
        return (
            self.ordinal,
            self.visual,
            self.material,
            self.vb,
            self.ib,
            self.stride,
            self.base_vertex,
            self.vertex_count,
            self.first_index,
            self.index_count,
        )


@dataclass
class LevelDrawView:
    view: str
    dev_frame: int
    play: int
    width: int
    height: int
    source_static_count: int
    selected_count: int
    vp_bits: tuple[str, ...] = ()
    vp_f32: np.ndarray | None = None
    draws: list[DrawRecord] = field(default_factory=list)
    filter_stats: dict[str, int] | None = None
    ended: bool = False


@dataclass
class InvDrawRow:
    view: str
    ordinal: int
    r4obj: int
    reason: str
    pass_idx: int
    visual: int | None
    vis_type: int | None
    shader_id: int | None
    geom_set: str
    vb: int | None
    ib: int | None
    base_vertex: int | None
    first_index: int | None
    index_count: int | None
    lod: str
    win_off: str
    win_tris: str
    win_verts: str
    lod_count: str
    range_tok: str


@dataclass
class ParsedRun:
    log_path: str
    dump_path: str
    errors: list[str] = field(default_factory=list)
    leveldraw_views: dict[str, LevelDrawView] = field(default_factory=dict)
    dev_frame: int | None = None
    r4draw_frame: int | None = None
    r4draw_scopes: dict[tuple[str, str], int] = field(default_factory=dict)
    levelinv_frame: int | None = None
    levelinv_counts: dict[str, int] = field(default_factory=dict)
    r4snap_vp_bits: dict[str, dict[str, tuple[str, ...]]] = field(default_factory=dict)
    receipts: dict[str, list[tuple[int, ...]]] = field(default_factory=dict)
    receipt_meta: dict[str, dict[str, Any]] = field(default_factory=dict)
    raw_bytes: dict[str, dict[str, bytes]] = field(default_factory=dict)
    output_meta: dict[str, dict[str, Any]] = field(default_factory=dict)


def parse_uint(tok: str) -> int | None:
    if not UINT_RE.match(tok):
        return None
    return int(tok)


def parse_uint_or_dash(tok: str) -> tuple[bool, int | None]:
    if tok == "-":
        return True, None
    v = parse_uint(tok)
    if v is None:
        return False, None
    return True, v


def hex_words_to_f32_matrix(words: list[str]) -> np.ndarray | None:
    if len(words) != 16:
        return None
    vals: list[float] = []
    for w in words:
        if not HEX8_RE.match(w):
            return None
        vals.append(struct.unpack(">f", bytes.fromhex(w))[0])
    return np.array(vals, dtype=np.float32).reshape(4, 4)


def strip_log_prefix(line: str) -> str:
    line = line.rstrip("\r\n")
    m = LOG_PREFIX_RE.match(line)
    return m.group(1) if m else line


def parse_filter_line(payload: str) -> tuple[str, dict[str, int]] | None:
    parts = payload.split()
    if len(parts) != 11 or parts[1] not in EXPECTED_VIEWS:
        return None
    view = parts[1]
    expected_keys = (
        "total",
        "selected",
        "reason",
        "not_level",
        "type",
        "set",
        "lod",
        "pass",
        "shader",
    )
    parsed: dict[str, int] = {}
    for tok, key in zip(parts[2:], expected_keys):
        if not tok.startswith(f"{key}="):
            return None
        val = parse_uint(tok[len(key) + 1 :])
        if val is None:
            return None
        parsed[key] = val
    return view, parsed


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


def parse_and_validate_log(log_path: Path, expected_play: int, run: ParsedRun) -> None:
    _, stat_err = lstat_regular_file(log_path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_log:{log_path}")
        return
    if stat_err is not None:
        run.errors.append(f"missing_log:{log_path}")
        return

    views_order: list[str] = []
    current_view: LevelDrawView | None = None

    r4draw_active = False
    r4draw_blocks = 0
    r4draw_frame: int | None = None
    r4draw_end_seen = False
    current_scope: tuple[str, str] | None = None
    r4snap_mats: dict[str, dict[str, set[tuple[str, ...]]]] = {
        "pip": {"W": set(), "V": set(), "P": set()},
        "main": {"W": set(), "V": set(), "P": set()},
    }

    inv_active = False
    inv_blocks = 0
    inv_frame: int | None = None
    inv_end_seen = False
    inv_expected_total: int | None = None
    inv_draws: dict[str, list[InvDrawRow]] = {"pip": [], "main": []}
    inv_seen_ords: dict[str, set[int]] = {"pip": set(), "main": set()}
    inv_shaders: dict[int, str] = {}
    inv_vb_n: dict[int, tuple[int, int, str]] = {}
    inv_ib_n: dict[int, int] = {}

    with log_path.open("r", encoding="utf-8", errors="replace") as f:
        for lineno, raw_line in enumerate(f, 1):
            msg = strip_log_prefix(raw_line)

            if msg == "LEVELDRAW_FAULT" or msg.startswith("LEVELDRAW_FAULT ") or msg.startswith("LEVELDRAW_FAULT:"):
                run.errors.append(f"leveldraw_fault_line_{lineno}:{msg}")
                continue

            if msg == "LEVELDRAW_FILTER" or msg.startswith("LEVELDRAW_FILTER "):
                parsed_filter = parse_filter_line(msg)
                if parsed_filter is None:
                    run.errors.append(f"malformed_leveldraw_filter_line_{lineno}")
                    continue
                fview, fstats = parsed_filter
                if current_view is None or current_view.ended or current_view.view != fview:
                    run.errors.append(f"unexpected_leveldraw_filter_line_{lineno}:{fview}")
                    continue
                if current_view.filter_stats is not None:
                    run.errors.append(f"duplicate_leveldraw_filter_line_{lineno}:{fview}")
                    continue
                if current_view.vp_bits:
                    run.errors.append(f"leveldraw_filter_after_vp_line_{lineno}:{fview}")
                    continue
                current_view.filter_stats = fstats
                continue

            if msg == "LEVELDRAW" or msg.startswith("LEVELDRAW "):
                parts = msg.split()
                if len(parts) < 2:
                    run.errors.append(f"malformed_leveldraw_line_{lineno}")
                    continue
                sub = parts[1]
                if sub == "error":
                    run.errors.append(f"leveldraw_error_line_{lineno}:{msg}")
                    continue

                if sub == "begin":
                    if len(parts) != 9 or parts[2] not in EXPECTED_VIEWS:
                        run.errors.append(f"malformed_leveldraw_begin_line_{lineno}")
                        continue
                    vname = parts[2]
                    nums = [parse_uint(t) for t in parts[3:]]
                    if any(n is None for n in nums):
                        run.errors.append(f"malformed_leveldraw_begin_ints_line_{lineno}")
                        continue
                    if current_view is not None and not current_view.ended:
                        run.errors.append(f"nested_leveldraw_begin_line_{lineno}")
                        continue
                    if vname in run.leveldraw_views:
                        run.errors.append(f"duplicate_leveldraw_view_{vname}_line_{lineno}")
                        continue
                    dev_frame, play, width, height, src_cnt, sel_cnt = nums  # type: ignore[misc]
                    ldv = LevelDrawView(
                        view=vname,
                        dev_frame=dev_frame,
                        play=play,
                        width=width,
                        height=height,
                        source_static_count=src_cnt,
                        selected_count=sel_cnt,
                    )
                    run.leveldraw_views[vname] = ldv
                    views_order.append(vname)
                    current_view = ldv
                    continue

                if sub == "vp":
                    if len(parts) != 19 or parts[2] not in EXPECTED_VIEWS:
                        run.errors.append(f"malformed_leveldraw_vp_line_{lineno}")
                        continue
                    vname = parts[2]
                    if current_view is None or current_view.ended or current_view.view != vname:
                        run.errors.append(f"unexpected_leveldraw_vp_line_{lineno}")
                        continue
                    if current_view.vp_bits:
                        run.errors.append(f"duplicate_leveldraw_vp_line_{lineno}")
                        continue
                    words = parts[3:]
                    mat = hex_words_to_f32_matrix(words)
                    if mat is None:
                        run.errors.append(f"invalid_leveldraw_vp_hex_line_{lineno}")
                        continue
                    current_view.vp_bits = tuple(w.lower() for w in words)
                    current_view.vp_f32 = mat
                    continue

                if sub == "draw":
                    if len(parts) != 13 or parts[2] not in EXPECTED_VIEWS:
                        run.errors.append(f"malformed_leveldraw_draw_line_{lineno}")
                        continue
                    vname = parts[2]
                    if current_view is None or current_view.ended or current_view.view != vname:
                        run.errors.append(f"unexpected_leveldraw_draw_line_{lineno}")
                        continue
                    if not current_view.vp_bits:
                        run.errors.append(f"leveldraw_draw_before_vp_line_{lineno}")
                        continue
                    nums = [parse_uint(t) for t in parts[3:]]
                    if any(n is None for n in nums):
                        run.errors.append(f"malformed_leveldraw_draw_ints_line_{lineno}")
                        continue
                    current_view.draws.append(DrawRecord(*nums))  # type: ignore[arg-type]
                    continue

                if sub == "end":
                    if len(parts) != 4 or parts[2] not in EXPECTED_VIEWS:
                        run.errors.append(f"malformed_leveldraw_end_line_{lineno}")
                        continue
                    vname = parts[2]
                    end_cnt = parse_uint(parts[3])
                    if end_cnt is None:
                        run.errors.append(f"malformed_leveldraw_end_count_line_{lineno}")
                        continue
                    if current_view is None or current_view.ended or current_view.view != vname:
                        run.errors.append(f"unexpected_leveldraw_end_line_{lineno}")
                        continue
                    if end_cnt != current_view.selected_count:
                        run.errors.append(
                            f"leveldraw_end_count_mismatch_{vname}:{end_cnt}!={current_view.selected_count}"
                        )
                    current_view.ended = True
                    continue

                run.errors.append(f"unknown_leveldraw_subcommand_line_{lineno}:{sub}")
                continue

            if msg.startswith("R4DRAW "):
                parts = msg.split()
                if len(parts) >= 2 and parts[1] == "begin":
                    if len(parts) != 3 or parse_uint(parts[2]) is None:
                        run.errors.append(f"malformed_r4draw_begin_line_{lineno}")
                        continue
                    r4draw_blocks += 1
                    r4draw_active = True
                    r4draw_frame = int(parts[2])
                    current_scope = None
                elif len(parts) >= 2 and parts[1] == "scope":
                    if not r4draw_active or len(parts) != 5 or parts[2] not in EXPECTED_VIEWS or parts[3] not in ("static", "dynamic"):
                        run.errors.append(f"malformed_r4draw_scope_line_{lineno}")
                        continue
                    cnt = parse_uint(parts[4])
                    if cnt is None:
                        run.errors.append(f"malformed_r4draw_scope_count_line_{lineno}")
                        continue
                    current_scope = (parts[2], parts[3])
                    run.r4draw_scopes[current_scope] = cnt
                elif len(parts) >= 2 and parts[1] == "end":
                    if not r4draw_active or len(parts) != 4 or parse_uint(parts[2]) is None or parse_uint(parts[3]) is None:
                        run.errors.append(f"malformed_r4draw_end_line_{lineno}")
                        continue
                    if int(parts[2]) != r4draw_frame:
                        run.errors.append(f"r4draw_frame_mismatch_end_line_{lineno}")
                    r4draw_active = False
                    r4draw_end_seen = True
                    current_scope = None
                continue

            if msg.startswith("R4SNAP matrix ") and r4draw_active and current_scope is not None:
                vname, kind = current_scope
                if kind == "static":
                    parts = msg.split()
                    if len(parts) == 19 and parts[2] in ("W", "V", "P"):
                        words = tuple(w.lower() for w in parts[3:])
                        if not all(HEX8_RE.match(w) for w in words):
                            run.errors.append(f"malformed_r4snap_matrix_hex_line_{lineno}")
                            continue
                        r4snap_mats[vname][parts[2]].add(words)
                continue

            if msg.startswith("LEVELINV "):
                parts = msg.split()
                if len(parts) >= 3 and parts[1] == "begin" and parts[2] == "draw":
                    if len(parts) != 5 or parse_uint(parts[3]) is None or parse_uint(parts[4]) is None:
                        run.errors.append(f"malformed_levelinv_begin_draw_line_{lineno}")
                        continue
                    inv_blocks += 1
                    inv_active = True
                    inv_frame = int(parts[3])
                    run.levelinv_counts["visuals"] = int(parts[4])
                    continue
                if len(parts) >= 3 and parts[1] == "end" and parts[2] == "draw":
                    if not inv_active or len(parts) != 5 or parse_uint(parts[3]) is None or parse_uint(parts[4]) is None:
                        run.errors.append(f"malformed_levelinv_end_draw_line_{lineno}")
                        continue
                    if int(parts[3]) != inv_frame:
                        run.errors.append(f"levelinv_frame_mismatch_end_line_{lineno}")
                    inv_expected_total = int(parts[4])
                    inv_active = False
                    inv_end_seen = True
                    continue
                if not inv_active:
                    continue

                sub = parts[1] if len(parts) >= 2 else ""
                if sub == "draw":
                    if len(parts) != 22 or parts[2] not in EXPECTED_VIEWS:
                        run.errors.append(f"malformed_levelinv_draw_line_{lineno}")
                        continue
                    vname = parts[2]
                    ord_val = parse_uint(parts[3])
                    r4obj = parse_uint(parts[4])
                    reason = parts[5]
                    pass_idx = parse_uint(parts[6])
                    ok_vis, visual = parse_uint_or_dash(parts[7])
                    ok_type, vis_type = parse_uint_or_dash(parts[8])
                    ok_sh, shader_id = parse_uint_or_dash(parts[9])
                    geom_set = parts[10]
                    ok_vb, vb = parse_uint_or_dash(parts[11])
                    ok_ib, ib = parse_uint_or_dash(parts[12])
                    ok_base, base_v = parse_uint_or_dash(parts[13])
                    ok_first, first_i = parse_uint_or_dash(parts[14])
                    ok_cnt, count_i = parse_uint_or_dash(parts[15])
                    lod, win_off, win_tris, win_verts, lod_count, range_tok = parts[16:22]
                    if (
                        ord_val is None
                        or r4obj is None
                        or pass_idx is None
                        or not (ok_vis and ok_type and ok_sh and ok_vb and ok_ib and ok_base and ok_first and ok_cnt)
                    ):
                        run.errors.append(f"malformed_levelinv_draw_ints_line_{lineno}")
                        continue
                    if ord_val in inv_seen_ords[vname]:
                        run.errors.append(f"duplicate_levelinv_draw_ord_{vname}_{ord_val}")
                        continue
                    inv_seen_ords[vname].add(ord_val)
                    inv_draws[vname].append(
                        InvDrawRow(
                            view=vname,
                            ordinal=ord_val,
                            r4obj=r4obj,
                            reason=reason,
                            pass_idx=pass_idx,
                            visual=visual,
                            vis_type=vis_type,
                            shader_id=shader_id,
                            geom_set=geom_set,
                            vb=vb,
                            ib=ib,
                            base_vertex=base_v,
                            first_index=first_i,
                            index_count=count_i,
                            lod=lod,
                            win_off=win_off,
                            win_tris=win_tris,
                            win_verts=win_verts,
                            lod_count=lod_count,
                            range_tok=range_tok,
                        )
                    )
                elif sub == "shader":
                    rest = msg[len("LEVELINV shader ") :]
                    sp = rest.split(None, 1)
                    if len(sp) != 2 or parse_uint(sp[0]) is None:
                        run.errors.append(f"malformed_levelinv_shader_line_{lineno}")
                        continue
                    sid = int(sp[0])
                    sname = sp[1]
                    if sid in inv_shaders and inv_shaders[sid] != sname:
                        run.errors.append(f"conflicting_levelinv_shader_{sid}")
                        continue
                    inv_shaders[sid] = sname
                elif sub == "vb" and len(parts) >= 3 and parts[2] == "n":
                    if len(parts) != 7:
                        run.errors.append(f"malformed_levelinv_vb_n_line_{lineno}")
                        continue
                    vid = parse_uint(parts[3])
                    vcnt = parse_uint(parts[4])
                    stride = parse_uint(parts[5])
                    layout = parts[6]
                    if vid is None or vcnt is None or stride is None or ";truncated" in layout:
                        run.errors.append(f"invalid_levelinv_vb_n_line_{lineno}")
                        continue
                    if vid in inv_vb_n:
                        run.errors.append(f"duplicate_levelinv_vb_n_{vid}")
                        continue
                    inv_vb_n[vid] = (vcnt, stride, layout)
                elif sub == "ib" and len(parts) >= 3 and parts[2] == "n":
                    if len(parts) != 5:
                        run.errors.append(f"malformed_levelinv_ib_n_line_{lineno}")
                        continue
                    iid = parse_uint(parts[3])
                    icnt = parse_uint(parts[4])
                    if iid is None or icnt is None:
                        run.errors.append(f"invalid_levelinv_ib_n_line_{lineno}")
                        continue
                    if iid in inv_ib_n:
                        run.errors.append(f"duplicate_levelinv_ib_n_{iid}")
                        continue
                    inv_ib_n[iid] = icnt

    # Validate LEVELDRAW sequence completeness & order
    if tuple(views_order) != EXPECTED_VIEWS:
        run.errors.append(f"invalid_leveldraw_view_order:{views_order}")

    for vname in EXPECTED_VIEWS:
        ldv = run.leveldraw_views.get(vname)
        if ldv is None:
            continue
        if not ldv.ended:
            run.errors.append(f"unterminated_leveldraw_view:{vname}")
        if ldv.play != expected_play:
            run.errors.append(f"play_frame_mismatch_{vname}:{ldv.play}!={expected_play}")
        if ldv.width == 0 or ldv.height == 0 or ldv.width > MAX_RENDER_DIM or ldv.height > MAX_RENDER_DIM:
            run.errors.append(f"invalid_dimensions_{vname}:{ldv.width}x{ldv.height}")
        if ldv.selected_count == 0:
            run.errors.append(f"empty_leveldraw_selection:{vname}")
        if len(ldv.draws) != ldv.selected_count:
            run.errors.append(f"leveldraw_draw_count_mismatch_{vname}:{len(ldv.draws)}!={ldv.selected_count}")
        if not ldv.vp_bits or ldv.vp_f32 is None:
            run.errors.append(f"missing_leveldraw_vp:{vname}")
        elif not np.all(np.isfinite(ldv.vp_f32)):
            run.errors.append(f"nonfinite_leveldraw_vp:{vname}")
        if ldv.filter_stats is None:
            run.errors.append(f"missing_leveldraw_filter:{vname}")
        else:
            fs = ldv.filter_stats
            if fs["total"] != ldv.source_static_count:
                run.errors.append(f"filter_total_mismatch_{vname}:{fs['total']}!={ldv.source_static_count}")
            if fs["selected"] != ldv.selected_count:
                run.errors.append(f"filter_selected_mismatch_{vname}:{fs['selected']}!={ldv.selected_count}")
            part_sum = (
                fs["selected"]
                + fs["reason"]
                + fs["not_level"]
                + fs["type"]
                + fs["set"]
                + fs["lod"]
                + fs["pass"]
                + fs["shader"]
            )
            if part_sum != fs["total"]:
                run.errors.append(f"filter_sum_mismatch_{vname}:{part_sum}!={fs['total']}")

        vis_to_mat: dict[int, int] = {}
        for d in ldv.draws:
            if d.material > 0xFFFFFF:
                run.errors.append(f"material_exceeds_24bits_{vname}_ord_{d.ordinal}:{d.material}")
            if d.visual + 1 > 0xFFFFFFFF:
                run.errors.append(f"visual_id_overflow_{vname}_ord_{d.ordinal}:{d.visual}")
            if d.visual in vis_to_mat:
                if vis_to_mat[d.visual] != d.material:
                    run.errors.append(
                        f"conflicting_visual_material_{vname}:{d.visual}({vis_to_mat[d.visual]}!={d.material})"
                    )
            else:
                vis_to_mat[d.visual] = d.material

    if "pip" in run.leveldraw_views and "main" in run.leveldraw_views:
        f_pip = run.leveldraw_views["pip"].dev_frame
        f_main = run.leveldraw_views["main"].dev_frame
        if f_pip != f_main:
            run.errors.append(f"leveldraw_dev_frame_mismatch:{f_pip}!={f_main}")
        else:
            run.dev_frame = f_pip

    # Validate R4DRAW & R4SNAP
    if r4draw_blocks != 1 or not r4draw_end_seen:
        run.errors.append(f"invalid_r4draw_block_count:{r4draw_blocks}")
    run.r4draw_frame = r4draw_frame
    if run.dev_frame is not None and r4draw_frame != run.dev_frame:
        run.errors.append(f"r4draw_dev_frame_mismatch:{r4draw_frame}!={run.dev_frame}")

    for vname in EXPECTED_VIEWS:
        if (vname, "static") not in run.r4draw_scopes:
            run.errors.append(f"missing_r4draw_static_scope:{vname}")
        for mname in ("W", "V", "P"):
            s = r4snap_mats[vname][mname]
            if len(s) != 1:
                run.errors.append(f"r4snap_{vname}_{mname}_unique_count:{len(s)}")
        if len(r4snap_mats[vname]["W"]) == 1:
            w_mat = hex_words_to_f32_matrix(list(next(iter(r4snap_mats[vname]["W"]))))
            if w_mat is None or not np.all(np.isfinite(w_mat)) or not np.array_equal(w_mat, np.eye(4, dtype=np.float32)):
                run.errors.append(f"r4snap_{vname}_W_not_identity")
        if len(r4snap_mats[vname]["V"]) == 1 and len(r4snap_mats[vname]["P"]) == 1:
            v_words = next(iter(r4snap_mats[vname]["V"]))
            p_words = next(iter(r4snap_mats[vname]["P"]))
            run.r4snap_vp_bits[vname] = {"V": v_words, "P": p_words}
            v_mat = hex_words_to_f32_matrix(list(v_words))
            p_mat = hex_words_to_f32_matrix(list(p_words))
            if v_mat is None or p_mat is None or not np.all(np.isfinite(v_mat)) or not np.all(np.isfinite(p_mat)):
                run.errors.append(f"r4snap_{vname}_VP_nonfinite")
            else:
                ldv = run.leveldraw_views.get(vname)
                if ldv is not None and ldv.vp_f32 is not None:
                    vp_expected = v_mat.astype(np.float64) @ p_mat.astype(np.float64)
                    if not np.allclose(ldv.vp_f32.astype(np.float64), vp_expected, rtol=2e-7, atol=2e-6):
                        max_diff = float(np.max(np.abs(ldv.vp_f32.astype(np.float64) - vp_expected)))
                        run.errors.append(f"vp_matrix_mismatch_{vname}:max_abs={max_diff:.3e}")

    # Validate LEVELINV
    if inv_blocks != 1 or not inv_end_seen:
        run.errors.append(f"invalid_levelinv_draw_block_count:{inv_blocks}")
    run.levelinv_frame = inv_frame
    if run.dev_frame is not None and inv_frame != run.dev_frame:
        run.errors.append(f"levelinv_dev_frame_mismatch:{inv_frame}!={run.dev_frame}")
    total_inv = len(inv_draws["pip"]) + len(inv_draws["main"])
    run.levelinv_counts["draws_total"] = total_inv
    run.levelinv_counts["shaders"] = len(inv_shaders)
    run.levelinv_counts["vb_n"] = len(inv_vb_n)
    run.levelinv_counts["ib_n"] = len(inv_ib_n)
    if inv_expected_total is not None and total_inv != inv_expected_total:
        run.errors.append(f"levelinv_total_mismatch:{total_inv}!={inv_expected_total}")

    for vname in EXPECTED_VIEWS:
        rows = inv_draws[vname]
        run.levelinv_counts[f"{vname}_static"] = len(rows)
        if sorted(inv_seen_ords[vname]) != list(range(len(rows))):
            run.errors.append(f"levelinv_noncontiguous_ordinals:{vname}")
        if (vname, "static") in run.r4draw_scopes and len(rows) != run.r4draw_scopes[(vname, "static")]:
            run.errors.append(
                f"levelinv_vs_r4draw_count_mismatch_{vname}:{len(rows)}!={run.r4draw_scopes[(vname, 'static')]}"
            )
        ldv = run.leveldraw_views.get(vname)
        if ldv is None:
            continue
        if len(rows) != ldv.source_static_count:
            run.errors.append(
                f"leveldraw_source_static_count_mismatch_{vname}:{ldv.source_static_count}!={len(rows)}"
            )

        inv_filter_counts = {
            "total": len(rows),
            "selected": 0,
            "reason": 0,
            "not_level": 0,
            "type": 0,
            "set": 0,
            "lod": 0,
            "pass": 0,
            "shader": 0,
        }
        selected_inv: list[InvDrawRow] = []
        for r in rows:
            if r.reason != "ok":
                inv_filter_counts["reason"] += 1
                continue
            if r.visual is None:
                inv_filter_counts["not_level"] += 1
                continue
            if r.vis_type != 0:
                inv_filter_counts["type"] += 1
                continue
            if r.geom_set != "n":
                inv_filter_counts["set"] += 1
                continue
            if r.lod != "-":
                inv_filter_counts["lod"] += 1
                continue
            if r.pass_idx != 0:
                inv_filter_counts["pass"] += 1
                continue
            if r.shader_id is None:
                inv_filter_counts["shader"] += 1
                run.errors.append(f"levelinv_ok_dash_field_{vname}_{r.ordinal}")
                continue
            sname = inv_shaders.get(r.shader_id)
            if sname is None:
                inv_filter_counts["shader"] += 1
                run.errors.append(f"levelinv_missing_shader_{vname}_{r.ordinal}:{r.shader_id}")
                continue
            if not sname.startswith("default/"):
                inv_filter_counts["shader"] += 1
                continue

            inv_filter_counts["selected"] += 1
            if (
                r.win_off == "-"
                and r.win_tris == "-"
                and r.win_verts == "-"
                and r.lod_count == "-"
                and r.range_tok == "ok"
            ):
                if r.r4obj == 0:
                    run.errors.append(f"levelinv_ok_zero_r4obj_{vname}_{r.ordinal}")
                    continue
                if any(
                    x is None
                    for x in (r.vb, r.ib, r.base_vertex, r.first_index, r.index_count)
                ):
                    run.errors.append(f"levelinv_ok_dash_field_{vname}_{r.ordinal}")
                    continue
                selected_inv.append(r)

        if ldv.filter_stats is not None:
            for k, expected_val in inv_filter_counts.items():
                actual_val = ldv.filter_stats.get(k)
                if actual_val != expected_val:
                    run.errors.append(
                        f"filter_vs_levelinv_mismatch_{vname}_{k}:{actual_val}!={expected_val}"
                    )

        if len(selected_inv) != len(ldv.draws):
            run.errors.append(
                f"leveldraw_selected_mismatch_{vname}:{len(ldv.draws)}!={len(selected_inv)}"
            )
        else:
            for idx, (inv_r, ld_d) in enumerate(zip(selected_inv, ldv.draws)):
                if (
                    ld_d.ordinal != inv_r.ordinal
                    or ld_d.visual != inv_r.visual
                    or ld_d.material != inv_r.shader_id
                    or ld_d.vb != inv_r.vb
                    or ld_d.ib != inv_r.ib
                    or ld_d.base_vertex != inv_r.base_vertex
                    or ld_d.first_index != inv_r.first_index
                    or ld_d.index_count != inv_r.index_count
                ):
                    run.errors.append(f"leveldraw_vs_levelinv_mismatch_{vname}_idx_{idx}_ord_{ld_d.ordinal}")
                    break
                vb_info = inv_vb_n.get(ld_d.vb)
                ib_cnt = inv_ib_n.get(ld_d.ib)
                if vb_info is None or ib_cnt is None:
                    run.errors.append(f"leveldraw_missing_buffer_inv_{vname}_ord_{ld_d.ordinal}")
                    break
                vb_vcount, vb_stride, vb_layout = vb_info
                if ld_d.stride != vb_stride or vb_stride == 0:
                    run.errors.append(f"leveldraw_stride_mismatch_{vname}_ord_{ld_d.ordinal}:{ld_d.stride}!={vb_stride}")
                    break
                if "s0:o0:f3:pos0" not in vb_layout.split(";"):
                    run.errors.append(f"leveldraw_missing_pos0_layout_{vname}_ord_{ld_d.ordinal}")
                    break
                if ld_d.vertex_count == 0 or ld_d.base_vertex + ld_d.vertex_count > vb_vcount:
                    run.errors.append(
                        f"leveldraw_vb_bounds_exceeded_{vname}_ord_{ld_d.ordinal}:{ld_d.base_vertex}+{ld_d.vertex_count}>{vb_vcount}"
                    )
                    break
                if ld_d.index_count == 0 or ld_d.first_index + ld_d.index_count > ib_cnt:
                    run.errors.append(
                        f"leveldraw_ib_bounds_exceeded_{vname}_ord_{ld_d.ordinal}:{ld_d.first_index}+{ld_d.index_count}>{ib_cnt}"
                    )
                    break


def parse_receipt(path: Path, view: str, run: ParsedRun) -> list[tuple[int, ...]] | None:
    st, stat_err = lstat_regular_file(path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_receipt_{view}")
        return None
    if stat_err is not None or st is None:
        run.errors.append(f"receipt_read_error_{view}:{stat_err}")
        return None
    if st.st_size == 0:
        run.errors.append(f"empty_receipt:{view}")
        return None
    try:
        raw = path.read_bytes()
    except OSError as e:
        run.errors.append(f"receipt_read_error_{view}:{e}")
        return None
    if b"\r" in raw:
        run.errors.append(f"crlf_in_receipt:{view}")
        return None
    if not raw.endswith(b"\n"):
        run.errors.append(f"missing_trailing_lf_receipt:{view}")
        return None
    try:
        text = raw[:-1].decode("ascii")
    except UnicodeDecodeError:
        run.errors.append(f"non_ascii_receipt:{view}")
        return None

    rows: list[tuple[int, ...]] = []
    for idx, line in enumerate(text.split("\n"), 1):
        if not line:
            run.errors.append(f"blank_row_receipt_{view}_line_{idx}")
            return None
        parts = line.split(" ")
        if len(parts) != 10:
            run.errors.append(f"malformed_receipt_{view}_line_{idx}")
            return None
        vals: list[int] = []
        for tok in parts:
            v = parse_uint(tok)
            if v is None:
                run.errors.append(f"non_uint_receipt_{view}_line_{idx}")
                return None
            vals.append(v)
        rows.append(tuple(vals))

    run.receipt_meta[view] = {
        "path": str(path),
        "count": len(rows),
        "sha256": hashlib.sha256(raw).hexdigest(),
    }
    return rows


def validate_dump(dump_path: Path, run: ParsedRun) -> None:
    try:
        dst = os.lstat(dump_path)
    except OSError:
        run.errors.append(f"invalid_dump_dir:{dump_path}")
        return
    if stat.S_ISLNK(dst.st_mode) or not stat.S_ISDIR(dst.st_mode):
        run.errors.append(f"invalid_dump_dir:{dump_path}")
        return

    found_names: set[str] = set()
    try:
        with os.scandir(dump_path) as it:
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
        return

    missing = sorted(EXPECTED_DUMP_FILES - found_names)
    extra = sorted(found_names - EXPECTED_DUMP_FILES)
    if missing:
        run.errors.append(f"missing_dump_files:{','.join(missing)}")
    if extra:
        run.errors.append(f"extra_dump_files:{','.join(extra)}")

    for vname in EXPECTED_VIEWS:
        issued_path = dump_path / f"{vname}.issued"
        if f"{vname}.issued" in found_names:
            rows = parse_receipt(issued_path, vname, run)
            if rows is not None:
                run.receipts[vname] = rows
                ldv = run.leveldraw_views.get(vname)
                if ldv is not None:
                    expected_rows = [d.as_tuple() for d in ldv.draws]
                    if rows != expected_rows:
                        run.errors.append(
                            f"receipt_mismatch_{vname}:receipt_rows={len(rows)}_expected={len(expected_rows)}"
                        )

        ldv = run.leveldraw_views.get(vname)
        view_raw: dict[str, bytes] = {}
        run.raw_bytes[vname] = view_raw

        if ldv is None or ldv.width == 0 or ldv.height == 0 or ldv.width > MAX_RENDER_DIM or ldv.height > MAX_RENDER_DIM:
            continue

        expected_bytes = ldv.width * ldv.height * 4
        meta: dict[str, Any] = {}
        for kind in ("id", "color", "depth"):
            fname = f"{vname}.{kind}.raw"
            if fname not in found_names:
                continue
            raw_path = dump_path / fname
            st, stat_err = lstat_regular_file(raw_path)
            if stat_err == "symlink":
                run.errors.append(f"symlink_in_dump:{fname}")
                continue
            if stat_err is not None or st is None:
                run.errors.append(f"raw_stat_error_{fname}:{stat_err}")
                continue
            if st.st_size != expected_bytes:
                run.errors.append(f"raw_size_mismatch_{vname}_{kind}:{st.st_size}!={expected_bytes}")
                continue
            try:
                raw = raw_path.read_bytes()
            except OSError as e:
                run.errors.append(f"raw_read_error_{fname}:{e}")
                continue
            if len(raw) != expected_bytes:
                run.errors.append(f"raw_size_mismatch_{vname}_{kind}:{len(raw)}!={expected_bytes}")
                continue
            view_raw[kind] = raw
            meta[kind] = {"bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}

        id_arr: np.ndarray | None = None
        fg: np.ndarray | None = None
        if "id" in meta:
            id_arr = np.frombuffer(view_raw["id"], dtype="<u4").reshape((ldv.height, ldv.width))
            fg = id_arr != 0
            fg_count = int(np.count_nonzero(fg))
            meta["id"]["foreground_pixels"] = fg_count
            if fg_count == 0:
                run.errors.append(f"empty_foreground:{vname}")

            # Build bounded lookup table sorted by expected ID (visual + 1).
            vis_mat_state: dict[int, int | None] = {}
            for d in ldv.draws:
                if d.visual > 0xFFFFFFFE:
                    continue
                if d.visual not in vis_mat_state:
                    vis_mat_state[d.visual] = d.material if d.material <= 0xFFFFFF else None
                elif vis_mat_state[d.visual] != d.material:
                    vis_mat_state[d.visual] = None

            sorted_visuals = sorted(vis_mat_state.keys())
            expected_ids = np.array([v + 1 for v in sorted_visuals], dtype="<u4")
            expected_colors = np.array(
                [(vis_mat_state[v] | 0xFF000000) if vis_mat_state[v] is not None else 0 for v in sorted_visuals],
                dtype="<u4",
            )
            has_expected_color = np.array([vis_mat_state[v] is not None for v in sorted_visuals], dtype=bool)

            if fg_count > 0:
                fg_ids = id_arr[fg]
                if expected_ids.size == 0:
                    sample_vis = int(fg_ids[0]) - 1
                    run.errors.append(f"unbound_id_{vname}:count={fg_count}_sample={sample_vis}")
                else:
                    pos = np.searchsorted(expected_ids, fg_ids)
                    in_bounds = pos < expected_ids.size
                    matched = np.zeros(fg_ids.shape, dtype=bool)
                    matched[in_bounds] = expected_ids[pos[in_bounds]] == fg_ids[in_bounds]
                    if not np.all(matched):
                        unbound_vals = fg_ids[~matched]
                        sample_vis = int(unbound_vals[0]) - 1
                        run.errors.append(f"unbound_id_{vname}:count={int(unbound_vals.size)}_sample={sample_vis}")

                    if "color" in meta:
                        color_u32 = np.frombuffer(view_raw["color"], dtype="<u4").reshape((ldv.height, ldv.width))
                        fg_colors = color_u32[fg]
                        matched_pos = pos[matched]
                        check_color_mask = has_expected_color[matched_pos]
                        if np.any(check_color_mask):
                            mismatches = fg_colors[matched][check_color_mask] != expected_colors[matched_pos[check_color_mask]]
                            bad_fg_color = int(np.count_nonzero(mismatches))
                            if bad_fg_color > 0:
                                run.errors.append(f"fg_color_mismatch_{vname}:pixels={bad_fg_color}")

            if "color" in meta:
                color_u32 = np.frombuffer(view_raw["color"], dtype="<u4").reshape((ldv.height, ldv.width))
                bg_nonzero = int(np.count_nonzero(color_u32[~fg] != 0))
                if bg_nonzero > 0:
                    run.errors.append(f"nonzero_bg_color_{vname}:pixels={bg_nonzero}")

        if "depth" in meta:
            depth_arr = np.frombuffer(view_raw["depth"], dtype="<f4").reshape((ldv.height, ldv.width))
            finite_mask = np.isfinite(depth_arr)
            if not np.all(finite_mask):
                bad = int(depth_arr.size - np.count_nonzero(finite_mask))
                run.errors.append(f"nonfinite_depth_{vname}:pixels={bad}")
            else:
                oob_mask = (depth_arr < 0.0) | (depth_arr > 1.0)
                if np.any(oob_mask):
                    bad = int(np.count_nonzero(oob_mask))
                    run.errors.append(f"out_of_range_depth_{vname}:pixels={bad}")
                meta["depth"]["min"] = float(np.min(depth_arr))
                meta["depth"]["max"] = float(np.max(depth_arr))

            if id_arr is not None and fg is not None:
                bg_bad_depth = int(np.count_nonzero((~fg) & (depth_arr != np.float32(1.0))))
                if bg_bad_depth > 0:
                    run.errors.append(f"bg_depth_not_one_{vname}:pixels={bg_bad_depth}")
                fg_bad_depth = int(np.count_nonzero(fg & (depth_arr == np.float32(1.0))))
                if fg_bad_depth > 0:
                    run.errors.append(f"fg_depth_is_one_{vname}:pixels={fg_bad_depth}")

        run.output_meta[vname] = meta


def compare_pair(a: ParsedRun, b: ParsedRun) -> dict[str, Any]:
    pair_errors: list[str] = []
    vp_exact: dict[str, bool] = {}
    input_vp_exact: dict[str, bool] = {}
    draws_exact: dict[str, bool] = {}
    receipts_exact: dict[str, bool] = {}
    images: dict[str, Any] = {}

    if a.dev_frame is not None and b.dev_frame is not None and a.dev_frame != b.dev_frame:
        pair_errors.append(f"pair_dev_frame_mismatch:{a.dev_frame}!={b.dev_frame}")

    for vname in EXPECTED_VIEWS:
        ld_a = a.leveldraw_views.get(vname)
        ld_b = b.leveldraw_views.get(vname)
        if ld_a is not None and ld_b is not None:
            if ld_a.dev_frame != ld_b.dev_frame:
                pair_errors.append(f"pair_view_dev_frame_mismatch_{vname}:{ld_a.dev_frame}!={ld_b.dev_frame}")
            if (ld_a.width, ld_a.height) != (ld_b.width, ld_b.height):
                pair_errors.append(f"pair_dimensions_mismatch_{vname}:{ld_a.width}x{ld_a.height}!={ld_b.width}x{ld_b.height}")
            if ld_a.source_static_count != ld_b.source_static_count:
                pair_errors.append(f"pair_source_count_mismatch_{vname}:{ld_a.source_static_count}!={ld_b.source_static_count}")
            if ld_a.filter_stats is not None and ld_b.filter_stats is not None and ld_a.filter_stats != ld_b.filter_stats:
                pair_errors.append(f"pair_filter_mismatch_{vname}")
            vp_match = bool(ld_a.vp_bits and ld_a.vp_bits == ld_b.vp_bits)
            vp_exact[vname] = vp_match
            if not vp_match:
                pair_errors.append(f"pair_vp_bits_mismatch_{vname}")

            v_a = a.r4snap_vp_bits.get(vname, {}).get("V")
            v_b = b.r4snap_vp_bits.get(vname, {}).get("V")
            p_a = a.r4snap_vp_bits.get(vname, {}).get("P")
            p_b = b.r4snap_vp_bits.get(vname, {}).get("P")
            in_v_match = bool(v_a is not None and v_b is not None and v_a == v_b)
            in_p_match = bool(p_a is not None and p_b is not None and p_a == p_b)
            input_vp_exact[vname] = in_v_match and in_p_match
            if v_a is not None and v_b is not None and not in_v_match:
                pair_errors.append(f"pair_r4snap_v_bits_mismatch_{vname}")
            if p_a is not None and p_b is not None and not in_p_match:
                pair_errors.append(f"pair_r4snap_p_bits_mismatch_{vname}")

            draws_match = [d.as_tuple() for d in ld_a.draws] == [d.as_tuple() for d in ld_b.draws]
            draws_exact[vname] = draws_match
            if not draws_match:
                pair_errors.append(f"pair_draws_mismatch_{vname}")

        rec_a = a.receipts.get(vname)
        rec_b = b.receipts.get(vname)
        if rec_a is not None and rec_b is not None:
            rmatch = rec_a == rec_b
            receipts_exact[vname] = rmatch
            if not rmatch:
                pair_errors.append(f"pair_receipts_mismatch_{vname}")

        view_imgs: dict[str, Any] = {}
        for kind in ("id", "color", "depth"):
            bytes_a = a.raw_bytes.get(vname, {}).get(kind)
            bytes_b = b.raw_bytes.get(vname, {}).get(kind)
            if bytes_a is None or bytes_b is None:
                continue
            if len(bytes_a) != len(bytes_b):
                pair_errors.append(f"pair_raw_size_mismatch_{vname}_{kind}:{len(bytes_a)}!={len(bytes_b)}")
                view_imgs[kind] = {
                    "exact_bytes": False,
                    "bytes_a": len(bytes_a),
                    "bytes_b": len(bytes_b),
                }
                continue
            exact_bytes = bytes_a == bytes_b
            info: dict[str, Any] = {"exact_bytes": exact_bytes, "bytes": len(bytes_a)}
            if len(bytes_a) % 4 == 0:
                total_pixels = len(bytes_a) // 4
                info["total_pixels"] = total_pixels
                if kind in ("id", "depth"):
                    arr_a = np.frombuffer(bytes_a, dtype="<u4")
                    arr_b = np.frombuffer(bytes_b, dtype="<u4")
                    changed = int(np.count_nonzero(arr_a != arr_b))
                else:
                    arr_a = np.frombuffer(bytes_a, dtype=np.uint8).reshape((-1, 4))
                    arr_b = np.frombuffer(bytes_b, dtype=np.uint8).reshape((-1, 4))
                    changed = int(np.count_nonzero(np.any(arr_a != arr_b, axis=-1)))
                info["changed_pixels"] = changed
            if not exact_bytes:
                pair_errors.append(
                    f"pair_raw_mismatch_{vname}_{kind}:changed_pixels={info.get('changed_pixels', 'unknown')}"
                )
            view_imgs[kind] = info
        images[vname] = view_imgs

    return {
        "vp_exact_bits_match": vp_exact,
        "input_vp_exact_bits_match": input_vp_exact,
        "draws_exact_match": draws_exact,
        "receipts_exact_match": receipts_exact,
        "images": images,
        "errors": pair_errors,
    }


def serialize_run(run: ParsedRun) -> dict[str, Any]:
    diag: dict[str, Any] = {}
    for vname, ldv in run.leveldraw_views.items():
        diag[vname] = {
            "dev_frame": ldv.dev_frame,
            "play": ldv.play,
            "width": ldv.width,
            "height": ldv.height,
            "source_static_count": ldv.source_static_count,
            "selected_count": ldv.selected_count,
            "vp_bits": list(ldv.vp_bits),
            "filter": ldv.filter_stats,
        }
    return {
        "log_path": run.log_path,
        "dump_path": run.dump_path,
        "actual_log": {
            "dev_frame": run.dev_frame,
            "r4draw_frame": run.r4draw_frame,
            "r4draw_scopes": {f"{k[0]}_{k[1]}": v for k, v in run.r4draw_scopes.items()},
            "levelinv_frame": run.levelinv_frame,
            "levelinv_counts": run.levelinv_counts,
        },
        "diagnostic": diag,
        "receipt": run.receipt_meta,
        "outputs": run.output_meta,
        "errors": run.errors,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate N2 M2/M3/M4 level diagnostic logs and dumps.")
    parser.add_argument("--log", required=True, help="Primary engine log file")
    parser.add_argument("--dump", required=True, help="Primary diagnostic dump directory")
    parser.add_argument("--play", type=int, default=250, help="Expected play frame (default: 250)")
    parser.add_argument("--other-log", default=None, help="Optional secondary engine log file for pair comparison")
    parser.add_argument("--other-dump", default=None, help="Optional secondary dump directory for pair comparison")
    parser.add_argument("--output", default=None, help="Path to write JSON report")
    args = parser.parse_args(argv)

    if args.play < 0:
        print("Error: --play must be non-negative", file=sys.stderr)
        return 2
    if (args.other_log is None) != (args.other_dump is None):
        print("Error: --other-log and --other-dump must be provided together", file=sys.stderr)
        return 2

    primary = ParsedRun(log_path=args.log, dump_path=args.dump)
    parse_and_validate_log(Path(args.log), args.play, primary)
    validate_dump(Path(args.dump), primary)

    all_errors = list(primary.errors)
    report: dict[str, Any] = {
        "ok": False,
        "mode": "pair" if args.other_log else "single",
        "play_frame": args.play,
        "primary": serialize_run(primary),
    }

    if args.other_log is not None and args.other_dump is not None:
        other = ParsedRun(log_path=args.other_log, dump_path=args.other_dump)
        parse_and_validate_log(Path(args.other_log), args.play, other)
        validate_dump(Path(args.other_dump), other)
        pair_cmp = compare_pair(primary, other)
        report["other"] = serialize_run(other)
        report["pair_comparison"] = pair_cmp
        all_errors.extend(other.errors)
        all_errors.extend(pair_cmp["errors"])

    report["errors"] = all_errors
    report["ok"] = len(all_errors) == 0

    payload = json.dumps(report, indent=2, allow_nan=False)
    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(payload + "\n", encoding="utf-8")
    else:
        print(payload)

    if not report["ok"]:
        for err in all_errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

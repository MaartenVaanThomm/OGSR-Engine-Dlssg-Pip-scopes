#!/usr/bin/env python3
"""Offline validator for N3 live main-view level draw receipts against level sources.

Python 3.11 + NumPy. CPU only. No D3D/DXGI/Vulkan dependencies, no engine build,
no game or GPU run, and no dependency on LEVELIVE / LEVELINV / R4DRAW logs.

For each requested play frame the tool reads <dump>/f<play>/main.{issued,id.raw,depth.raw}
(one sample folder, main view only, dense ordinals 0..n-1 as produced by the N3 live
dump) and checks the sample against the original level sources only:

- Receipt file: LF text, exactly 10 non-negative decimal fields per row
  (ordinal visual material vb ib stride baseVertex vertexCount firstIndex indexCount).
- Each receipt is independently resolved from <level-dir>/level and
  <level-dir>/level.geom: the visual table entry must exist, be type 0 (non-LOD),
  use a shader starting with 'default/', and match all nine non-ordinal fields,
  including the vertex stride decoded from the level.geom vertex declaration.
  Unknown / out-of-range / malformed / partial draws are rejected and fail the
  sample (fail closed).
- A sparse pixel-centre oracle (the N2 homogeneous barycentric method, 80 px grid,
  default 2560x1440) re-renders the eligible triangles from the view-projection
  camera reconstructed from the matching play_frame row of the route CSV
  (view0..15 / proj0..15). The composition mirrors xrCore/_matrix.h mul exactly:
  float32 products accumulated by sequential float32 additions, widened to float64
  afterwards (a float64 V @ P rounds differently and produced false depth
  failures). Triangles are pre-binned by projected bounds (superset) for runtime.
  Sample pixels where the winner is well conditioned (interior min barycentric
  >= 0.04 and next-further depth gap > 1e-5) must show winner visual + 1 in id.raw
  and matching D32 depth within atol 1e-5 (no widening).

Exit status: 0 pass, 1 validation failure, 2 usage / IO / structural error.
A finite JSON report is written to --output whenever the output path is usable.
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

TOOL_NAME = "level_projection"
BYLINE = "GLM 5.3 Flash (Z.ai)"

UINT_RE = re.compile(r"^(0|[1-9]\d*)$")
RECEIPT_FIELDS = 10
DEPTH_ATOL = 1e-5
MIN_WINNER_BARY = 0.04
MIN_DEPTH_GAP = 1e-5
DEFAULT_WIDTH = 2560
DEFAULT_HEIGHT = 1440
GRID_STEP = 80
DEFAULT_SHADER_PREFIX = b"default/"
DECL_TYPE_SIZE = [4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8]
DECL_END_STREAM = 255
MAX_REPORTED = 20
MAX_EXAMPLE_RAYS = 10
BIN_EPS = 1e-9


class LevelDataError(Exception):
    """Raised when level / geom / route / receipt structure is unusable."""


@dataclass
class VertexBuffer:
    stride: int
    positions: np.ndarray  # (vertex_count, 3) float32, compact copy

    @property
    def vertex_count(self) -> int:
        return int(self.positions.shape[0])


@dataclass
class LevelModel:
    shaders: list[bytes]
    visuals: dict[int, bytes]  # visual index -> raw entry bytes
    vertex_buffers: list[VertexBuffer]
    index_buffers: list[np.ndarray]  # u16 arrays


@dataclass
class Draw:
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


@dataclass
class SampleResult:
    play: int
    ok: bool = True
    issued_lines: int = 0
    eligible: int = 0
    grid_points: int = 0
    checked_points: int = 0
    skipped_nonfinite: int = 0
    id_mismatch_count: int = 0
    depth_mismatch_count: int = 0
    rejected: list[dict] = field(default_factory=list)
    failures: list[str] = field(default_factory=list)
    id_mismatches: list[dict] = field(default_factory=list)
    depth_mismatches: list[dict] = field(default_factory=list)
    max_abs_depth_error: float = 0.0
    example_rays: list[dict] = field(default_factory=list)


# ---------------------------------------------------------------------------
# Chunk / level parsing
# ---------------------------------------------------------------------------

def read_chunks(data: bytes, what: str) -> dict[int, bytes]:
    out: dict[int, bytes] = {}
    i = 0
    n = len(data)
    while i < n:
        if i + 8 > n:
            raise LevelDataError(f"{what}: truncated chunk header at {i}")
        cid, size = struct.unpack_from("<II", data, i)
        start = i + 8
        end = start + size
        if end > n:
            raise LevelDataError(f"{what}: chunk {cid} overruns file")
        if cid in out:
            raise LevelDataError(f"{what}: duplicate chunk {cid}")
        out[cid] = data[start:end]
        i = end
    return out


def parse_vertex_buffers(data: bytes) -> list[VertexBuffer]:
    # Chunk 9 of level.geom: u32 buffer count, then per buffer a D3D9-style
    # vertex declaration (8 byte elements, stream byte 255 ends it), a u32
    # vertex count and count * stride bytes of vertex data. Stride follows the
    # N2 reference decoder (offset + type size of the last element).
    buffers: list[VertexBuffer] = []
    if len(data) < 4:
        raise LevelDataError("level.geom: vertex buffer chunk shorter than count header")
    count = struct.unpack_from("<I", data, 0)[0]
    i = 4
    for index in range(count):
        stride = 0
        while True:
            if i + 8 > len(data):
                raise LevelDataError("level.geom: truncated vertex declaration")
            if data[i] == DECL_END_STREAM:
                i += 8
                break
            offset, decl_type = struct.unpack_from("<HB", data, i + 2)
            if decl_type >= len(DECL_TYPE_SIZE):
                raise LevelDataError(f"level.geom: vb {index}: unknown declaration type {decl_type}")
            stride = offset + DECL_TYPE_SIZE[decl_type]
            i += 8
        if stride <= 0:
            raise LevelDataError(f"level.geom: vb {index}: empty vertex declaration")
        if i + 4 > len(data):
            raise LevelDataError("level.geom: truncated vertex count")
        vertex_count = struct.unpack_from("<I", data, i)[0]
        i += 4
        end = i + vertex_count * stride
        if end > len(data):
            raise LevelDataError(f"level.geom: vb {index}: vertex data overruns chunk")
        positions = np.ndarray((vertex_count, 3), "<f4", buffer=data, offset=i, strides=(stride, 4)).copy()
        buffers.append(VertexBuffer(stride=stride, positions=positions))
        i = end
    if i != len(data):
        raise LevelDataError("level.geom: trailing bytes in vertex buffer chunk")
    return buffers


def parse_index_buffers(data: bytes) -> list[np.ndarray]:
    buffers: list[np.ndarray] = []
    if len(data) < 4:
        raise LevelDataError("level.geom: index buffer chunk shorter than count header")
    count = struct.unpack_from("<I", data, 0)[0]
    i = 4
    for index in range(count):
        if i + 4 > len(data):
            raise LevelDataError("level.geom: truncated index count")
        n = struct.unpack_from("<I", data, i)[0]
        i += 4
        end = i + 2 * n
        if end > len(data):
            raise LevelDataError(f"level.geom: ib {index}: index data overruns chunk")
        buffers.append(np.frombuffer(data, dtype="<u2", count=n, offset=i))
        i = end
    if i != len(data):
        raise LevelDataError("level.geom: trailing bytes in index buffer chunk")
    return buffers


def load_level(level_dir: Path) -> LevelModel:
    try:
        level_bytes = (level_dir / "level").read_bytes()
        geom_bytes = (level_dir / "level.geom").read_bytes()
    except OSError as exc:
        raise LevelDataError(f"level_read_error:{exc}") from exc
    top = read_chunks(level_bytes, "level")
    geom = read_chunks(geom_bytes, "level.geom")
    if 2 not in top:
        raise LevelDataError("level: missing shader table chunk 2")
    if 3 not in top:
        raise LevelDataError("level: missing visual table chunk 3")
    if 9 not in geom:
        raise LevelDataError("level.geom: missing vertex buffer chunk 9")
    if 10 not in geom:
        raise LevelDataError("level.geom: missing index buffer chunk 10")

    shader_data = top[2]
    if len(shader_data) < 4:
        raise LevelDataError("level: shader table shorter than count header")
    shaders = shader_data[4:].split(b"\0")

    visuals = read_chunks(top[3], "level: visual table")
    if sorted(visuals) != list(range(len(visuals))):
        raise LevelDataError("level: visual table not dense 0..n-1")

    return LevelModel(
        shaders=shaders,
        visuals=visuals,
        vertex_buffers=parse_vertex_buffers(geom[9]),
        index_buffers=parse_index_buffers(geom[10]),
    )


# ---------------------------------------------------------------------------
# Receipt / route parsing
# ---------------------------------------------------------------------------

def parse_receipt(path: Path) -> list[list[int]]:
    try:
        raw = path.read_bytes()
    except OSError as exc:
        raise LevelDataError(f"issued_read_error:{exc}") from exc
    if not raw:
        raise LevelDataError("empty_receipt")
    if b"\r" in raw:
        raise LevelDataError("crlf_in_receipt")
    if not raw.endswith(b"\n"):
        raise LevelDataError("missing_trailing_lf_receipt")
    try:
        text = raw[:-1].decode("ascii")
    except UnicodeDecodeError as exc:
        raise LevelDataError("non_ascii_receipt") from exc
    rows: list[list[int]] = []
    for lineno, line in enumerate(text.split("\n"), 1):
        if not line:
            raise LevelDataError(f"blank_row_receipt_line_{lineno}")
        parts = line.split(" ")
        if len(parts) != RECEIPT_FIELDS:
            raise LevelDataError(f"malformed_receipt_line_{lineno}")
        values: list[int] = []
        for token in parts:
            if not UINT_RE.match(token):
                raise LevelDataError(f"malformed_receipt_line_{lineno}")
            values.append(int(token))
        rows.append(values)
    for ordinal, row in enumerate(rows):
        if row[0] != ordinal:
            raise LevelDataError(f"non_dense_ordinal_line_{ordinal + 1}:got_{row[0]}")
    return rows


def parse_frames(spec: str) -> list[int]:
    frames: list[int] = []
    for token in spec.split(","):
        token = token.strip()
        if not UINT_RE.match(token):
            raise LevelDataError(f"bad_frame_token:{token!r}")
        value = int(token)
        if value in frames:
            raise LevelDataError(f"duplicate_frame:{value}")
        frames.append(value)
    if not frames:
        raise LevelDataError("empty_frames_list")
    return frames


def parse_matrix(row: list[str], header: list[str], prefix: str) -> np.ndarray:
    values = []
    for i in range(16):
        name = f"{prefix}{i}"
        try:
            token = row[header.index(name)]
        except IndexError as exc:
            raise LevelDataError(f"route: short row for {name}") from exc
        except ValueError as exc:
            raise LevelDataError(f"route: missing column {name}") from exc
        try:
            value = np.float32(token)
        except (ValueError, OverflowError) as exc:
            raise LevelDataError(f"route: bad {name} value {token!r}") from exc
        if not np.isfinite(value):
            raise LevelDataError(f"route: non-finite {name}")
        values.append(value)
    return np.array(values, dtype=np.float32).reshape(4, 4)


def compose_view_proj(view: np.ndarray, proj: np.ndarray) -> np.ndarray:
    """Compose V @ P with the engine's arithmetic: float32 products accumulated
    by sequential float32 additions, left to right, exactly as xrCore/_matrix.h
    mul(mProject, mView) evaluates them. Explicit outer products, no BLAS
    matmul and no FMA, so the rounding matches the engine bit for bit. The
    float64 return feeds the unchanged float64 geometry / intersection oracle.
    """
    v = np.asarray(view, dtype=np.float32)
    p = np.asarray(proj, dtype=np.float32)
    acc = v[:, 0:1] * p[0:1, :]
    acc = acc + v[:, 1:2] * p[1:2, :]
    acc = acc + v[:, 2:3] * p[2:3, :]
    acc = acc + v[:, 3:4] * p[3:4, :]
    if not np.all(np.isfinite(acc)):
        raise LevelDataError("route: non-finite view*proj composition")
    return acc.astype(np.float64)


def load_route_cameras(path: Path, frames: list[int]) -> dict[int, np.ndarray]:
    """Map each requested play frame to its engine-exact view-projection: the
    route row's float32 view/proj matrices composed like xrCore/_matrix.h mul
    (float32 products, sequential float32 adds) and widened to float64."""
    try:
        with path.open("r", encoding="utf-8", newline="") as handle:
            rows = list(csv.reader(handle))
    except (OSError, UnicodeDecodeError) as exc:
        raise LevelDataError(f"route_read_error:{exc}") from exc
    if not rows:
        raise LevelDataError("route: empty file")
    header = rows[0]
    for name in ["play_frame"] + [f"view{i}" for i in range(16)] + [f"proj{i}" for i in range(16)]:
        if name not in header:
            raise LevelDataError(f"route: missing column {name}")
    wanted: dict[int, list[list[str]]] = {play: [] for play in frames}
    for lineno, row in enumerate(rows[1:], 2):
        try:
            token = row[header.index("play_frame")]
        except IndexError as exc:
            raise LevelDataError(f"route: short row at line {lineno}") from exc
        if not UINT_RE.match(token):
            continue  # sentinel rows (e.g. -1) carry no playable frame
        play = int(token)
        if play in wanted:
            wanted[play].append(row)
    cameras: dict[int, np.ndarray] = {}
    for play, matches in wanted.items():
        if len(matches) > 1:
            raise LevelDataError(f"route: play {play} matched {len(matches)} rows")
        if not matches:
            continue  # absent row is reported per sample as route_row_missing
        view = parse_matrix(matches[0], header, "view")
        proj = parse_matrix(matches[0], header, "proj")
        cameras[play] = compose_view_proj(view, proj)
    return cameras


# ---------------------------------------------------------------------------
# Draw resolution against the level sources
# ---------------------------------------------------------------------------

def resolve_draw(model: LevelModel, row: list[int]) -> tuple[Draw | None, str | None]:
    ordinal, visual, material, vb, ib, stride, base_vertex, vertex_count, first_index, index_count = row
    entry = model.visuals.get(visual)
    if entry is None:
        return None, f"visual_out_of_range:{visual}"
    try:
        chunks = read_chunks(entry, f"visual {visual}")
    except LevelDataError as exc:
        return None, f"visual_entry_malformed:{exc}"
    header = chunks.get(1)
    if header is None or len(header) < 4:
        return None, "visual_header_malformed"
    if header[1] != 0:
        return None, f"type_not_zero:{header[1]}"
    source_material = struct.unpack_from("<H", header, 2)[0]
    if source_material != material:
        return None, f"material_mismatch:source_{source_material}"
    if material >= len(model.shaders):
        return None, f"material_out_of_range:{material}"
    shader = model.shaders[material]
    if not shader.startswith(DEFAULT_SHADER_PREFIX):
        return None, "shader_not_default:" + shader.decode("cp1251", "replace")
    geometry = chunks.get(21)
    if geometry is None:
        return None, "geometry_missing"
    if len(geometry) != 24:
        return None, f"geometry_malformed:{len(geometry)}"
    source = struct.unpack("<6I", geometry)
    if source != (vb, base_vertex, vertex_count, ib, first_index, index_count):
        return None, "geometry_field_mismatch:source_" + ",".join(map(str, source))
    if not 0 <= vb < len(model.vertex_buffers):
        return None, f"vb_out_of_range:{vb}"
    if not 0 <= ib < len(model.index_buffers):
        return None, f"ib_out_of_range:{ib}"
    vbuf = model.vertex_buffers[vb]
    if vbuf.stride != stride:
        return None, f"stride_mismatch:source_{vbuf.stride}"
    if vertex_count == 0:
        return None, "vertex_count_zero"
    if index_count == 0:
        return None, "index_count_zero"
    if index_count % 3 != 0:
        return None, f"index_count_not_multiple_of_3:{index_count}"
    if base_vertex + vertex_count > vbuf.vertex_count:
        return None, f"vertex_range_overflow:{base_vertex}+{vertex_count}>{vbuf.vertex_count}"
    indices = model.index_buffers[ib]
    if first_index + index_count > len(indices):
        return None, f"index_range_overflow:{first_index}+{index_count}>{len(indices)}"
    used = indices[first_index:first_index + index_count].astype(np.int64) + base_vertex
    if used.size and int(used.max()) >= vbuf.vertex_count:
        return None, f"index_out_of_vb_range:{int(used.max())}>={vbuf.vertex_count}"
    return Draw(
        ordinal=ordinal, visual=visual, material=material, vb=vb, ib=ib, stride=stride,
        base_vertex=base_vertex, vertex_count=vertex_count,
        first_index=first_index, index_count=index_count,
    ), None


# ---------------------------------------------------------------------------
# Sparse pixel-centre oracle (N2 homogeneous barycentric method)
# ---------------------------------------------------------------------------

def grid_axes(width: int, height: int) -> tuple[list[int], list[int]]:
    xs = list(range(GRID_STEP // 2, width, GRID_STEP))
    ys = list(range(GRID_STEP // 2, height, GRID_STEP))
    if not xs or not ys:
        raise LevelDataError(f"render_size_too_small:{width}x{height}")
    return xs, ys


def bin_triangles(clip: np.ndarray, width: int, height: int) -> tuple[list[list[int]], np.ndarray]:
    """Pre-bin triangle indices per grid cell by projected bounds (superset).

    The per-pixel straddle test can only pass while u stays inside the min/max
    of the per-vertex x/w ratios (and v inside y/w) as long as w keeps a single
    sign across the triangle, so uniform-sign triangles bin exactly; triangles
    with mixed or zero w fall back to the global list.
    """
    xs, ys = grid_axes(width, height)
    nx, ny = len(xs), len(ys)
    bins: list[list[int]] = [[] for _ in range(nx * ny)]
    w = clip[:, :, 3]
    uniform = np.all(w > 0, axis=1) | np.all(w < 0, axis=1)
    with np.errstate(divide="ignore", invalid="ignore"):
        ratio_u = clip[:, :, 0] / w
        ratio_v = clip[:, :, 1] / w
    idx = np.nonzero(uniform)[0]
    if idx.size:
        lo_u = ratio_u[idx].min(axis=1) - BIN_EPS
        hi_u = ratio_u[idx].max(axis=1) + BIN_EPS
        lo_v = ratio_v[idx].min(axis=1) - BIN_EPS
        hi_v = ratio_v[idx].max(axis=1) + BIN_EPS
        # Grid centres: u = 2*(x+0.5)/width - 1, v = 1 - 2*(y+0.5)/height.
        # Solve for the pixel coordinate, then map to the 80 px cell index.
        half = GRID_STEP / 2.0
        px_lo_u = (lo_u + 1.0) * width / 2.0 - 0.5
        px_hi_u = (hi_u + 1.0) * width / 2.0 - 0.5
        px_lo_v = (1.0 - hi_v) * height / 2.0 - 0.5
        px_hi_v = (1.0 - lo_v) * height / 2.0 - 0.5
        kx0 = np.clip(np.ceil((px_lo_u - half) / GRID_STEP), 0, nx - 1).astype(np.int64)
        kx1 = np.clip(np.floor((px_hi_u - half) / GRID_STEP), 0, nx - 1).astype(np.int64)
        ky0 = np.clip(np.ceil((px_lo_v - half) / GRID_STEP), 0, ny - 1).astype(np.int64)
        ky1 = np.clip(np.floor((px_hi_v - half) / GRID_STEP), 0, ny - 1).astype(np.int64)
        for t, a, b, c, d in zip(idx.tolist(), kx0.tolist(), kx1.tolist(), ky0.tolist(), ky1.tolist()):
            for ky in range(c, d + 1):
                base = ky * nx
                for kx in range(a, b + 1):
                    bins[base + kx].append(t)
    return bins, np.nonzero(~uniform)[0]


def oracle_points(
    clip: np.ndarray,
    tri_ids: np.ndarray,
    xs: list[int],
    ys: list[int],
    bins: list[list[int]],
    global_ids: np.ndarray,
    width: int,
    height: int,
    use_bins: bool = True,
) -> tuple[list[dict], int]:
    """Sample grid pixels and return conditioned winners (N2 method, thresholds included)."""
    points: list[dict] = []
    skipped_nonfinite = 0
    nx = len(xs)
    for y in ys:
        v = 1.0 - 2.0 * (y + 0.5) / height
        for x in xs:
            u = 2.0 * (x + 0.5) / width - 1.0
            if use_bins:
                ky = (y - GRID_STEP // 2) // GRID_STEP
                kx = (x - GRID_STEP // 2) // GRID_STEP
                cand = np.asarray(bins[ky * nx + kx] + global_ids.tolist(), dtype=np.int64)
                if cand.size == 0:
                    continue
                sub = clip[cand]
                sub_ids = tri_ids[cand]
            else:
                sub = clip
                sub_ids = tri_ids
            X = sub[:, :, 0] - u * sub[:, :, 3]
            Y = sub[:, :, 1] - v * sub[:, :, 3]
            mask = (X.min(1) <= 0) & (X.max(1) >= 0) & (Y.min(1) <= 0) & (Y.max(1) >= 0)
            if not mask.any():
                continue
            p = np.cross(X[mask], Y[mask])
            q = sub[mask]
            ix = sub_ids[mask]
            nz = p.sum(1) != 0
            if not nz.any():
                continue
            p = p[nz] / p[nz].sum(1)[:, None]
            q = q[nz]
            ix = ix[nz]
            pos = (p[:, :, None] * q).sum(1)
            m = (p.min(1) >= 0) & (pos[:, 2] > 0) & (pos[:, 2] < pos[:, 3])
            if not m.any():
                continue
            d = pos[m, 2] / pos[m, 3]
            j = int(d.argmin())
            bary = p[m][j]
            gap: float | None
            if len(d) > 1:
                gap = float(np.partition(d, 1)[1] - d[j])
                if gap < MIN_DEPTH_GAP:
                    continue
            else:
                gap = None
            if bary.min() < MIN_WINNER_BARY:
                continue
            depth = float(d[j])
            if not np.isfinite(depth):
                skipped_nonfinite += 1
                continue
            points.append({
                "x": x,
                "y": y,
                "id": int(ix[m][j]),
                "depth": depth,
                "min_bary": float(bary.min()),
                "depth_gap": gap,
            })
    return points, skipped_nonfinite


# ---------------------------------------------------------------------------
# Sample processing
# ---------------------------------------------------------------------------

def project_draws(model: LevelModel, draws: list[Draw], vp: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    positions: list[np.ndarray] = []
    ids: list[np.ndarray] = []
    for draw in draws:
        vbuf = model.vertex_buffers[draw.vb]
        idx = model.index_buffers[draw.ib][draw.first_index:draw.first_index + draw.index_count].astype(np.int64)
        positions.append(vbuf.positions[draw.base_vertex + idx].astype(np.float64))
        ids.append(np.full(draw.index_count // 3, draw.visual + 1, dtype=np.int64))
    xyz = np.vstack(positions)
    tri_ids = np.concatenate(ids)
    hom = np.hstack((xyz, np.ones((len(xyz), 1)))) @ vp
    return hom.reshape(-1, 3, 4), tri_ids


def process_sample(play: int, dump_dir: Path, model: LevelModel, vp: np.ndarray | None,
                   width: int, height: int) -> SampleResult:
    res = SampleResult(play=play)
    folder = dump_dir / f"f{play}"
    issued_path = folder / "main.issued"
    id_path = folder / "main.id.raw"
    depth_path = folder / "main.depth.raw"

    if vp is None:
        res.failures.append(f"route_row_missing:{play}")
    for path in (issued_path, id_path, depth_path):
        if not path.is_file():
            res.failures.append(f"missing_file:{path.name}")
    raw_size = width * height * 4
    for path in (id_path, depth_path):
        if path.is_file() and path.stat().st_size != raw_size:
            res.failures.append(f"raw_size_mismatch:{path.name}:{path.stat().st_size}!={raw_size}")
    if res.failures:
        res.ok = False
        return res

    try:
        rows = parse_receipt(issued_path)
    except LevelDataError as exc:
        res.failures.append(str(exc))
        res.ok = False
        return res
    res.issued_lines = len(rows)

    eligible: list[Draw] = []
    for line, row in enumerate(rows, 1):
        draw, reason = resolve_draw(model, row)
        if draw is None:
            res.rejected.append({"line": line, "ordinal": row[0], "reason": reason})
        else:
            eligible.append(draw)
    res.eligible = len(eligible)
    if res.rejected:
        res.failures.append(f"receipt_resolution_rejected:{len(res.rejected)}")
    if res.eligible == 0:
        res.failures.append("no_eligible_draws")
    if res.failures:
        res.ok = False
        return res

    clip, tri_ids = project_draws(model, eligible, vp)
    xs, ys = grid_axes(width, height)
    bins, global_ids = bin_triangles(clip, width, height)
    points, skipped = oracle_points(clip, tri_ids, xs, ys, bins, global_ids, width, height)
    res.grid_points = len(xs) * len(ys)
    res.checked_points = len(points)
    res.skipped_nonfinite = skipped
    if res.checked_points == 0:
        res.failures.append("no_conditioned_sample_points")
        res.ok = False
        return res

    id_raw = np.fromfile(id_path, dtype="<u4").reshape(height, width)
    depth_raw = np.fromfile(depth_path, dtype="<f4").reshape(height, width)

    def finite_or_none(value: float) -> float | None:
        return value if np.isfinite(value) else None

    max_err = 0.0
    for point in points:
        x, y, expected_id, expected_depth = point["x"], point["y"], point["id"], point["depth"]
        file_id = int(id_raw[y, x])
        file_depth = float(depth_raw[y, x])
        base = {
            "x": x, "y": y,
            "expected_id": expected_id, "file_id": file_id,
            "expected_depth": expected_depth, "file_depth": finite_or_none(file_depth),
        }
        if file_id != expected_id:
            res.id_mismatch_count += 1
            if len(res.id_mismatches) < MAX_REPORTED:
                res.id_mismatches.append(base)
            continue
        if not np.isfinite(file_depth):
            res.depth_mismatch_count += 1
            if len(res.depth_mismatches) < MAX_REPORTED:
                res.depth_mismatches.append({**base, "abs_error": None, "note": "non_finite_depth"})
            continue
        error = abs(file_depth - expected_depth)
        max_err = max(max_err, error)
        if error > DEPTH_ATOL:
            res.depth_mismatch_count += 1
            if len(res.depth_mismatches) < MAX_REPORTED:
                res.depth_mismatches.append({**base, "abs_error": error})
    res.max_abs_depth_error = max_err
    if res.id_mismatch_count:
        res.failures.append(f"id_mismatch_count:{res.id_mismatch_count}")
    if res.depth_mismatch_count:
        res.failures.append(f"depth_mismatch_count:{res.depth_mismatch_count}")

    for point in points[:MAX_EXAMPLE_RAYS]:
        u = 2.0 * (point["x"] + 0.5) / width - 1.0
        v = 1.0 - 2.0 * (point["y"] + 0.5) / height
        res.example_rays.append({
            "x": point["x"], "y": point["y"], "u": u, "v": v,
            "expected_id": point["id"], "expected_depth": point["depth"],
            "file_id": int(id_raw[point["y"], point["x"]]),
            "file_depth": finite_or_none(float(depth_raw[point["y"], point["x"]])),
            "min_bary": point["min_bary"], "depth_gap": point["depth_gap"],
        })

    res.ok = not res.failures
    return res


# ---------------------------------------------------------------------------
# Report / CLI
# ---------------------------------------------------------------------------

def sample_report(res: SampleResult) -> dict:
    return {
        "play": res.play,
        "ok": res.ok,
        "issued_lines": res.issued_lines,
        "eligible": res.eligible,
        "rejected_count": len(res.rejected),
        "rejected": res.rejected[:MAX_REPORTED],
        "failures": res.failures,
        "grid_points": res.grid_points,
        "checked_points": res.checked_points,
        "skipped_nonfinite": res.skipped_nonfinite,
        "id_mismatch_count": res.id_mismatch_count,
        "id_mismatches": res.id_mismatches,
        "depth_mismatch_count": res.depth_mismatch_count,
        "depth_mismatches": res.depth_mismatches,
        "max_abs_depth_error": res.max_abs_depth_error,
        "example_rays": res.example_rays,
    }


def run(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog=TOOL_NAME,
        description="Offline N3 check of sampled main-view draw receipts vs level geometry and camera.",
    )
    parser.add_argument("--level-dir", required=True, help="directory holding the original 'level' and 'level.geom'")
    parser.add_argument("--route", required=True, help="route CSV with play_frame,view0..15,proj0..15 columns")
    parser.add_argument("--dump", required=True, help="dump root containing f<play>/main.{issued,id.raw,depth.raw}")
    parser.add_argument("--frames", required=True, help="comma-separated play frames, e.g. 250,800")
    parser.add_argument("--output", required=True, help="JSON report path")
    parser.add_argument("--width", type=int, default=DEFAULT_WIDTH, help="render width (default 2560)")
    parser.add_argument("--height", type=int, default=DEFAULT_HEIGHT, help="render height (default 1440)")
    args = parser.parse_args(argv)

    output_path = Path(args.output)

    def finish(report: dict, code: int) -> int:
        try:
            with output_path.open("w", encoding="utf-8", newline="\n") as handle:
                handle.write(json.dumps(report, indent=2, allow_nan=False) + "\n")
        except (OSError, ValueError) as exc:
            print(f"{TOOL_NAME}: cannot write report: {exc}", file=sys.stderr)
            return 2
        return code

    if args.width <= 0 or args.height <= 0:
        return finish({"tool": TOOL_NAME, "byline": BYLINE, "ok": False,
                       "error": "bad_render_size"}, 2)

    try:
        frames = parse_frames(args.frames)
        model = load_level(Path(args.level_dir))
        cameras = load_route_cameras(Path(args.route), frames)
    except LevelDataError as exc:
        return finish({"tool": TOOL_NAME, "byline": BYLINE, "ok": False, "error": str(exc)}, 2)
    except OSError as exc:
        return finish({"tool": TOOL_NAME, "byline": BYLINE, "ok": False, "error": f"io_error:{exc}"}, 2)

    samples = [
        process_sample(play, Path(args.dump), model, cameras.get(play), args.width, args.height)
        for play in frames
    ]
    ok = all(res.ok for res in samples)
    report = {
        "tool": TOOL_NAME,
        "byline": BYLINE,
        "ok": ok,
        "level_dir": args.level_dir,
        "route": args.route,
        "dump": args.dump,
        "frames": frames,
        "render_size": [args.width, args.height],
        "grid_step": GRID_STEP,
        "depth_atol": DEPTH_ATOL,
        "min_winner_bary": MIN_WINNER_BARY,
        "min_depth_gap": MIN_DEPTH_GAP,
        "totals": {
            "samples": len(samples),
            "samples_ok": sum(1 for res in samples if res.ok),
            "issued_lines": sum(res.issued_lines for res in samples),
            "eligible": sum(res.eligible for res in samples),
            "rejected": sum(len(res.rejected) for res in samples),
            "grid_points": sum(res.grid_points for res in samples),
            "checked_points": sum(res.checked_points for res in samples),
            "id_mismatches": sum(res.id_mismatch_count for res in samples),
            "depth_mismatches": sum(res.depth_mismatch_count for res in samples),
            "max_abs_depth_error": max((res.max_abs_depth_error for res in samples), default=0.0),
        },
        "samples": [sample_report(res) for res in samples],
    }
    return finish(report, 0 if ok else 1)


def main() -> int:
    return run()


if __name__ == "__main__":
    sys.exit(main())

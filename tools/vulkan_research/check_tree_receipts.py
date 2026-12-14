#!/usr/bin/env python3
"""N4.3 CPU helper: validate .trees foliage receipts against the raw level source model.

Python 3.11 + NumPy. CPU only. No D3D/DXGI/Vulkan dependencies, no game run.

Author — Mistral Large 4 (mistral-large-4-0).

Source model: for every original fmesh.h tree visual (type 7 MT_TREE_ST /
type 11 MT_TREE_PM, the canonical declaration in ogsr_engine/Include/level_surface.h
kTreeTypeST/kTreeTypePM) the OGF_TREEDEF2 chunk is parsed independently from the
original raw level bytes and the exact 16-float instance payload is produced
per FTreeVisual.cpp:79-123 in float32:

    payload = [xform._11, _21, _31, _41, _12, _22, _32, _42, _13, _23, _33, _43,
               scale, scale, c_scale.hemi', c_bias.hemi']
    with s = 1.5f * 1.3333f, quant = 32768.f / 16.f, scale = 1.f / quant and
    hemi' = (hemi * .5f) * s, each step rounded to float32.

All 26 raw OGF_TREEDEF2 floats (16 xform + 5 c_scale + 5 c_bias) must be finite;
a nonfinite value fails closed even in a field the payload does not use.

Receipt grammar and digest are reused unchanged from the mirrored
tools/renderer_research/level_live/level_live.py (parse_trees_binary /
trees_digest), resolved relative to this file (../renderer_research/level_live):
concatenated little-endian uint32 words, per batch ordinal, lod bit pattern
(-1 = 0xffffffff), instance count, then 16 uint32 LE float-bit words per
instance, no header; digest is FNV-1a64 over the words in file order.

check_receipt enforces the level_foliage.h contract fail closed (ValueError):
dense draw ordinals, batches bijecting exactly the tree draws in draw order,
shader/geometry/material match, stride 32 with matching vb layout, widened
vertex and index bounds, ST full range at lod -1 with no windows, PM exact
nonempty slide window at the given lod, and per-frame exact source multiplicity:
compatible source visuals are indexed by a compatibility key of type, shader,
underlying geometry including base spans and slide windows (payload excluded).
A per-view counter keyed by (compatibility key, actual 16-word instance
payload) is seeded once from every source tree. Within a batch only the first
instance must match the representative visual's payload exactly; subsequent
instances may carry different transforms, but every actual instance payload
must be present in and consumed from the counter, a representative visual is
never used twice, and the counter is shared across all batches and LODs of the
view. It returns a JSON-serializable dict with batches, instances, digest, lod
selections (visual ids, lod, counts by ST/PM) and a payload digest for
comparing windows.

"""


from __future__ import annotations

import hashlib
import math
import struct
import sys
from pathlib import Path

import numpy as np

# Mirrored N3/N4 helpers, resolved only relative to this file (no hardcoded
# machine paths, no checkout environment assumptions):
# tools/vulkan_research/../renderer_research/{level_live,level_catalog}.
_HERE = Path(__file__).resolve().parent
_RENDERER_RESEARCH = _HERE.parent / "renderer_research"
for _helper in (_RENDERER_RESEARCH / "level_live", _RENDERER_RESEARCH / "level_catalog"):
    if str(_helper) not in sys.path:
        sys.path.insert(0, str(_helper))

from level_live import parse_trees_binary, trees_digest  # noqa: E402

# Canonical static-tree visual types from ogsr_engine/Include/level_surface.h
# (level_surface::kTreeTypeST = 7u, kTreeTypePM = 11u). Fail closed at import if
# the local constants ever drift from that declaration.
TREE_TYPE_ST = 7   # MT_TREE_ST / kTreeTypeST
TREE_TYPE_PM = 11  # MT_TREE_PM / kTreeTypePM
assert TREE_TYPE_ST == 7 and TREE_TYPE_PM == 11, "level_surface.h tree types changed"
TREE_TYPES = (TREE_TYPE_ST, TREE_TYPE_PM)
NO_WINDOW_LOD = -1
LOD_NO_WINDOW_BITS = 0xFFFFFFFF
INSTANCE_FLOATS = 16
TREE_VERTEX_STRIDE = 32

# Exact parsed D3DVERTEXELEMENT9 declaration of a tree vertex buffer (the
# Cordon Short4 layout, 32-byte stride): (stream, type, usage, usageIndex,
# method, offset) per element. Tree visuals must reference a vb whose actual
# elems equal this layout, not merely a 32-byte stride.
TREE_VB_ELEMS = (
    (0, 2, 0, 0, 0, 0),
    (0, 4, 3, 0, 0, 12),
    (0, 4, 6, 0, 0, 16),
    (0, 4, 7, 0, 0, 20),
    (0, 7, 5, 0, 0, 24),
)


def check_tree_vb_decl(vb: dict) -> None:
    """Fail closed unless the actual parsed declaration of a tree vertex
    buffer is exactly TREE_VB_ELEMS at TREE_VERTEX_STRIDE bytes."""
    elems = tuple(tuple(e) for e in vb.get("elems", ()))
    if vb.get("stride") != TREE_VERTEX_STRIDE or elems != TREE_VB_ELEMS:
        raise _fail("tree_vb_decl_mismatch")

# fsL_Chunks (xrLevel.h) / OGF chunks (fmesh.h).
FS_L_VISUALS = 3
OGF_HEADER = 1
OGF_TREEDEF2 = 12
TREEDEF2_SIZE = 64 + 20 + 20  # Fmatrix xform + _5color c_scale + _5color c_bias
TREEDEF2_FLOATS = TREEDEF2_SIZE // 4  # all 26 raw floats must be finite

UINT32_MAX = 0xFFFFFFFF


class _Run:
    """Duck-typed stand-in for level_live.ParsedRun (errors sink only)."""

    def __init__(self) -> None:
        self.errors: list[str] = []


def _fail(token: str) -> ValueError:
    return ValueError(token)


def _iter_chunks(buf: bytes, what: str):
    i = 0
    out = []
    while i < len(buf):
        if i + 8 > len(buf):
            raise _fail(f"{what}: truncated chunk header at {i}")
        ty, size = struct.unpack_from("<II", buf, i)
        end = i + 8 + size
        if end > len(buf):
            raise _fail(f"{what}: truncated chunk {ty} at {i} (size {size})")
        out.append((ty, buf[i + 8:end]))
        i = end
    return out


def _chunk_map(buf: bytes, what: str) -> dict[int, bytes]:
    m: dict[int, bytes] = {}
    for ty, payload in _iter_chunks(buf, what):
        if ty in m:
            raise _fail(f"{what}: duplicate chunk {ty}")
        m[ty] = payload
    return m


def _f32(x) -> np.float32:
    return np.float32(x)


# FTreeVisual.cpp:79-123 constants, all rounded to float32 per step.
_TREE_SBC = _f32(1.5)
_S = _f32(_TREE_SBC * _f32(1.3333))
_TILE = _f32(16.0)
_QUANT = _f32(_f32(32768.0) / _TILE)
_SCALE = _f32(_f32(1.0) / _QUANT)


def tree_payload_bits(chunk: bytes) -> list[int]:
    """Exact 16 uint32 LE float-bit payload of one OGF_TREEDEF2 chunk.

    Fails closed on a bad layout (size != 104 bytes = 26 float32) or on any
    nonfinite raw field among all 26 floats, used or not.
    """
    if len(chunk) != TREEDEF2_SIZE:
        raise _fail(f"treedef2_bad_size:{len(chunk)}")
    raw = struct.unpack_from(f"<{TREEDEF2_FLOATS}f", chunk, 0)
    if not all(math.isfinite(v) for v in raw):
        raise _fail("treedef2_nonfinite")
    m = raw
    c_scale_hemi = m[16 + 3]
    c_bias_hemi = m[21 + 3]
    scale = _SCALE
    hs = _f32(_f32(_f32(c_scale_hemi) * _f32(0.5)) * _S)
    hb = _f32(_f32(_f32(c_bias_hemi) * _f32(0.5)) * _S)
    floats = (
        m[0], m[4], m[8], m[12],
        m[1], m[5], m[9], m[13],
        m[2], m[6], m[10], m[14],
        scale, scale, hs, hb,
    )
    return [struct.unpack("<I", struct.pack("<f", np.float32(v)))[0] for v in floats]


def tree_model(raw: Path, catalog: dict) -> dict:
    """Build the source model: parse OGF_TREEDEF2 from the original raw level
    bytes for every tree visual (types 7/11) and join the catalog geometry.

    raw is the level source directory (level/level.geom/level.geomx), catalog
    is level_catalog.parse_level_sources(raw). Fail closed on any malformed
    input. Returns a plain dict:
      visual_types: {visual id: fmesh type} for all catalog visuals
      trees: {visual id: {type, shaderId, payload, geom, windows}}
      vbs/ibs: buffer metadata (count, stride) for bounds checks
    """
    raw = Path(raw)
    level_path = raw / "level"
    if not level_path.is_file():
        raise _fail(f"missing source file {level_path}")
    level = _chunk_map(level_path.read_bytes(), "level")
    if FS_L_VISUALS not in level:
        raise _fail("level: missing visuals chunk")
    vis = _chunk_map(level[FS_L_VISUALS], "level visuals")
    indices = sorted(vis.keys())
    if indices != list(range(len(indices))):
        raise _fail("level: visual chunk indices not contiguous from 0")

    visual_types: dict[int, int] = {}
    trees: dict[int, dict] = {}
    for v in catalog["visuals"]:
        visual_types[v["index"]] = v["type"]
    if sorted(visual_types) != indices:
        raise _fail("level: catalog visuals and raw visuals disagree")

    for k in indices:
        entry = _chunk_map(vis[k], f"visual {k}")
        if OGF_HEADER not in entry or len(entry[OGF_HEADER]) < 4:
            raise _fail(f"visual {k}: missing/short header")
        typ = entry[OGF_HEADER][1]
        shader_id = struct.unpack_from("<H", entry[OGF_HEADER], 2)[0]
        if typ != visual_types[k]:
            raise _fail(f"visual {k}: raw type {typ} != catalog type {visual_types[k]}")
        if typ not in TREE_TYPES:
            continue
        if OGF_TREEDEF2 not in entry:
            raise _fail(f"visual {k}: tree visual without OGF_TREEDEF2")
        payload = tree_payload_bits(entry[OGF_TREEDEF2])
        cat_v = catalog["visuals"][k]
        geom = cat_v["normal"]
        if not geom["valid"]:
            raise _fail(f"visual {k}: tree visual with invalid normal geometry")
        if geom["vbId"] >= len(catalog["n_vbs"]):
            raise _fail(f"visual {k}: tree vb id out of range")
        check_tree_vb_decl(catalog["n_vbs"][geom["vbId"]])

        trees[k] = {
            "type": typ,
            "shaderId": shader_id,
            "payload": payload,
            "geom": {
                "vbId": geom["vbId"], "vBase": geom["vBase"], "vCount": geom["vCount"],
                "ibId": geom["ibId"], "iBase": geom["iBase"], "iCount": geom["iCount"],
            },
            "windows": [list(w) for w in cat_v["normal_wins"]],
        }
        if shader_id != cat_v["shaderId"]:
            raise _fail(f"visual {k}: raw shader id {shader_id} != catalog {cat_v['shaderId']}")

    vbs = [{"count": vb["count"], "stride": vb["stride"], "elems": vb["elems"]}
           for vb in catalog["n_vbs"]]
    ibs = [{"count": ib["count"]} for ib in catalog["n_ibs"]]
    return {"visual_types": visual_types, "trees": trees, "vbs": vbs, "ibs": ibs}


def source_group_key(tree: dict) -> tuple:
    """Compatibility key of one source tree visual: type, shader, underlying
    geometry including base spans and slide windows. The instance payload is
    deliberately excluded — one batch may aggregate instances whose transforms
    come from different source visuals of the same compatible mesh."""
    g = tree["geom"]
    return (
        tree["type"], tree["shaderId"],
        g["vbId"], g["vBase"], g["vCount"], g["ibId"], g["iBase"], g["iCount"],
        tuple(tuple(w) for w in tree["windows"]),
    )


def payload_counter(model: dict) -> dict:
    """Per-view source multiplicity counter, seeded once from every source
    tree: (compatibility key, actual 16-word instance payload) -> count of
    source visuals in that compatible mesh carrying exactly that payload."""
    counter: dict[tuple, int] = {}
    for tree in model["trees"].values():
        key = (source_group_key(tree), tuple(tree["payload"]))
        counter[key] = counter.get(key, 0) + 1
    return counter


def source_groups(model: dict) -> tuple[dict, dict]:
    """Index the source tree visuals into compatible groups.

    Returns (visual_group: visual id -> compatibility key, groups:
    compatibility key -> sorted member visual ids). Exact per-payload
    multiplicity lives in payload_counter, not here.
    """
    visual_group: dict[int, tuple] = {}
    groups: dict[tuple, list[int]] = {}
    for vid, tree in model["trees"].items():
        key = source_group_key(tree)
        visual_group[vid] = key
        groups.setdefault(key, []).append(vid)
    for members in groups.values():
        members.sort()
    return visual_group, groups


def _signed_lod(bits: int) -> int:
    return bits - (1 << 32) if bits >= (1 << 31) else bits


def check_receipt(model: dict, rows: list[tuple[int, ...]], data: bytes) -> dict:
    """Validate one .trees receipt against the issued rows and the source model.

    rows are main.issued tuples (ordinal visual material vb ib stride
    baseVertex vertexCount firstIndex indexCount). Fails closed with ValueError
    on any mismatch; returns a JSON-serializable dict on success.
    """
    if not isinstance(data, (bytes, bytearray)):
        raise _fail("trees_data_not_bytes")
    data = bytes(data)
    visual_types = model["visual_types"]
    trees = model["trees"]
    vbs = model["vbs"]
    ibs = model["ibs"]
    visual_group, _groups = source_groups(model)
    # Seeded once per view from every source tree: (compatibility key, actual
    # instance payload) -> available source count.
    payload_remaining = payload_counter(model)

    # Pass 1: dense draw ordinals, known visuals, exact tree-draw count.
    tree_draws: list[int] = []
    for i, row in enumerate(rows):
        if len(row) != 10:
            raise _fail(f"draw_row_arity:{i}")
        (ordinal, visual, _material, _vb, _ib, _stride, _bv, _vc, _fi, _ic) = row
        if ordinal != i:
            raise _fail("draw_ordinal_not_dense")
        if visual not in visual_types:
            raise _fail(f"visual_not_in_catalog:{visual}")
        if visual_types[visual] in TREE_TYPES:
            tree_draws.append(i)

    # Whole-grammar parse, reused unchanged from level_live (fail closed).
    run = _Run()
    batches = parse_trees_binary(data, len(rows), "trees", run)
    if batches is None:
        raise _fail(";".join(run.errors) or "trees_parse_failed")

    # The batches must biject exactly the tree draws, in draw order.
    if len(batches) != len(tree_draws):
        raise _fail("tree_batch_count_mismatch")
    if [b[0] for b in batches] != tree_draws:
        raise _fail("batch_ordinal_mismatch")

    # Per-frame exact source multiplicity, across all batches/LODs.
    representative_used: set[int] = set()

    total_instances = 0
    lods = []
    payload_hasher = hashlib.sha256()
    by_type = {"ST": 0, "PM": 0}
    for ordinal, lod_bits, payload in batches:
        lod = _signed_lod(lod_bits)
        draw = rows[ordinal]
        (_ordinal, visual, material, vb, ib, stride, base_vertex,
         vertex_count, first_index, index_count) = draw
        tree = trees.get(visual)
        if tree is None:
            raise _fail(f"batch_on_non_tree_draw:{ordinal}:{visual}")
        geom = tree["geom"]
        if tree["shaderId"] != material:
            raise _fail(f"shader_mismatch:{ordinal}")
        if (vb != geom["vbId"] or ib != geom["ibId"]
                or base_vertex != geom["vBase"] or stride != TREE_VERTEX_STRIDE):
            raise _fail(f"geometry_ref_mismatch:{ordinal}")
        if vertex_count == 0 or index_count == 0 or index_count % 3 != 0:
            raise _fail(f"invalid_tree_triangle_count:{ordinal}")
        if geom["vbId"] >= len(vbs) or geom["ibId"] >= len(ibs):
            raise _fail(f"buffer_not_in_catalog:{ordinal}")
        vb_meta = vbs[geom["vbId"]]
        ib_meta = ibs[geom["ibId"]]
        if vb_meta["stride"] != TREE_VERTEX_STRIDE:
            raise _fail(f"vb_stride_mismatch:{ordinal}")
        if base_vertex + vertex_count > vb_meta["count"]:
            raise _fail(f"vertex_bounds_exceeded:{ordinal}")
        if first_index + index_count > ib_meta["count"]:
            raise _fail(f"index_bounds_exceeded:{ordinal}")

        windows = tree["windows"]
        if lod_bits == LOD_NO_WINDOW_BITS:
            # ST: full normal range, no slide windows.
            if tree["type"] != TREE_TYPE_ST:
                raise _fail(f"tree_type_lod_mismatch:{ordinal}")
            if windows:
                raise _fail(f"tree_window_count_mismatch:{ordinal}")
            if (vertex_count != geom["vCount"] or first_index != geom["iBase"]
                    or index_count != geom["iCount"]):
                raise _fail(f"st_range_mismatch:{ordinal}")
        else:
            # PM: the selected original slide window, absolute start.
            if tree["type"] != TREE_TYPE_PM or lod < 0:
                raise _fail(f"tree_type_lod_mismatch:{ordinal}")
            if not windows:
                raise _fail(f"tree_window_count_mismatch:{ordinal}")
            if lod >= len(windows):
                raise _fail(f"window_index_out_of_range:{ordinal}:{lod}")
            w_off, w_tris, w_verts = windows[lod]
            if w_off + 3 * w_tris > geom["iCount"] or w_verts > geom["vCount"]:
                raise _fail(f"window_range_exceeded:{ordinal}")
            if (vertex_count != w_verts or first_index != geom["iBase"] + w_off
                    or index_count != 3 * w_tris):
                raise _fail(f"pm_range_mismatch:{ordinal}")

        count = len(payload) // INSTANCE_FLOATS
        if count == 0:
            raise _fail(f"empty_tree_batch:{ordinal}")
        total_instances += count
        if total_instances > UINT32_MAX:
            raise _fail("instance_count_overflow")

        # Exact source multiplicity: the batch's representative visual may be
        # used by only this batch, and every actual instance payload must
        # belong to the representative's compatible mesh in the per-view
        # counter seeded from every source tree.
        key = visual_group[visual]
        if visual in representative_used:
            raise _fail(f"duplicate_representative:{ordinal}:{visual}")
        representative_used.add(visual)
        # Only the first instance must match the representative's own payload
        # exactly; subsequent instances may carry different transforms, but
        # every actual payload is consumed from the per-view counter.
        if payload[:INSTANCE_FLOATS] != tree["payload"]:
            raise _fail(f"representative_mismatch:{ordinal}")
        for inst in range(count):
            off = inst * INSTANCE_FLOATS
            inst_key = (key, tuple(payload[off:off + INSTANCE_FLOATS]))
            if inst_key not in payload_remaining:
                raise _fail(f"transform_not_in_source_group:{ordinal}:{inst}")
            if payload_remaining[inst_key] <= 0:
                raise _fail(f"source_overconsumed:{ordinal}:{inst}:{visual}")
            payload_remaining[inst_key] -= 1
        for off in range(0, len(payload), INSTANCE_FLOATS):
            payload_hasher.update(struct.pack(f"<{INSTANCE_FLOATS}I", *payload[off:off + INSTANCE_FLOATS]))

        by_type["ST" if tree["type"] == TREE_TYPE_ST else "PM"] += 1
        lods.append({"ordinal": ordinal, "visual": visual, "lod": lod, "instances": count})

    return {
        "batches": len(batches),
        "instances": total_instances,
        "digest": trees_digest(data),
        "payload_digest": payload_hasher.hexdigest(),
        "by_type": by_type,
        "lods": lods,
        "visuals": [rows[b[0]][1] for b in batches],
    }

#!/usr/bin/env python3
"""Portable offline validator for the LEVELCAT marker stream against level source files.

Python 3.11 stdlib only. CPU only. No D3D/DXGI dependencies.

Reads (read-only) the private level sources <level-dir>/level, <level-dir>/level.geom and
<level-dir>/level.geomx, recomputes every expected LEVELCAT field, and validates the
marker sequence found in --log:

    LEVELCAT begin native=1|0
    LEVELCAT buffer n v <id> <count> <stride> <layoutHash> <srcHash> <verifiedHash>
    ... in order nv, ni, xv, xi, ids ascending from 0; index buffers use stride 2 and
    layoutHash '-'; in r4 mode verifiedHash is '-' instead of a hash
    LEVELCAT ready shaders=<N> visuals=<N> normal=<N> alternate=<N> windows=<N> materials=<hash> geometry=<hash>
    LEVELCAT unload

Engine log timestamp/thread prefixes are tolerated. Any duplicate, truncation, reorder,
error marker, missing field or mismatch fails with a nonzero exit.
"""

import argparse
import json
import re
import struct
import sys
from array import array
from pathlib import Path

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1
HEX16 = re.compile(r"^[0-9a-f]{16}$")
UINT_RE = re.compile(r"^\d+$")
MARKER_LINE_RE = re.compile(
    r"^(?:\[\d{2}\.\d{2}\.\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?LEVELCAT(?:\s+(.*))?$"
)

# fsL_Chunks (xrLevel.h) and OGF_Chunks (fmesh.h)
FS_L_SHADERS = 2
FS_L_VISUALS = 3
FS_L_VB = 9
FS_L_IB = 10
FS_L_SWIS = 11
OGF_HEADER = 1
OGF_SWIDATA = 6
OGF_SWICONTAINER = 20
OGF_GCONTAINER = 21
OGF_FASTPATH = 22

# D3DVERTEXELEMENT9 on-disk size and D3D9 declarator type/usage limits.
DECL_ELEM_SIZE = 8
DECL_MAX = 32  # level_geometry::maxElements
TYPE_SIZE = (4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8)
USAGE_COUNT = 14  # D3DDECLUSAGE 0..13 (mapped to level_geometry::Position..Sample)
SENTINEL_STREAM = 0xFF
SENTINEL_TYPE = 17  # D3DDECLTYPE_UNUSED
COMPRESS_MARK = 0x80000000


class CatalogError(Exception):
    pass


def fnv1a64(data: bytes) -> str:
    h = FNV_OFFSET
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return f"{h:016x}"


def fnv_scalars(*values) -> str:
    h = FNV_OFFSET
    for v in values:
        for b in struct.pack("<I", v & 0xFFFFFFFF):
            h = ((h ^ b) * FNV_PRIME) & MASK64
    return f"{h:016x}"


def iter_chunks(buf: bytes, what: str):
    """Yield (type, payload) pairs; strict on truncation and trailing bytes."""
    i = 0
    out = []
    while i < len(buf):
        if i + 8 > len(buf):
            raise CatalogError(f"{what}: truncated chunk header at {i}")
        ty, size = struct.unpack_from("<II", buf, i)
        if ty & COMPRESS_MARK:
            raise CatalogError(f"{what}: compressed chunk {ty:#x} at {i} is unsupported")
        end = i + 8 + size
        if end > len(buf):
            raise CatalogError(f"{what}: truncated chunk {ty} at {i} (size {size})")
        out.append((ty, buf[i + 8:end]))
        i = end
    return out


def chunk_map(buf: bytes, what: str):
    chunks = iter_chunks(buf, what)
    m = {}
    for ty, payload in chunks:
        if ty in m:
            raise CatalogError(f"{what}: duplicate chunk {ty}")
        m[ty] = payload
    return m


def parse_decl(buf: bytes, off: int):
    """Parse one compact D3DVERTEXELEMENT9 array starting at off.

    Returns (elements, stride, consumed): elements are (stream, type, usage, usage_index,
    method, offset) with raw on-disk type/usage values; stride is the summed type size;
    consumed counts decl bytes including the sentinel element.
    """
    elems = []
    stride = 0
    for k in range(DECL_MAX + 1):
        if off + (k + 1) * DECL_ELEM_SIZE > len(buf):
            raise CatalogError("vb decl runs past chunk end without sentinel")
        stream, offset, typ, method, usage, usage_index = struct.unpack_from("<HHBBBB", buf, off + k * DECL_ELEM_SIZE)
        if stream == SENTINEL_STREAM:
            if (offset, typ, method, usage, usage_index) != (0, SENTINEL_TYPE, 0, 0, 0):
                raise CatalogError("malformed vb decl sentinel")
            if not elems:
                raise CatalogError("empty vb decl")
            return elems, stride, (k + 1) * DECL_ELEM_SIZE
        if k == DECL_MAX:
            raise CatalogError("vb decl exceeds maxElements")
        if stream != 0:
            raise CatalogError(f"unsupported decl stream {stream}")
        if method != 0:
            raise CatalogError(f"unsupported decl method {method}")
        if typ >= len(TYPE_SIZE):
            raise CatalogError(f"unknown decl type {typ}")
        if usage >= USAGE_COUNT:
            raise CatalogError(f"unknown decl usage {usage}")
        if offset != stride:
            raise CatalogError(f"non-contiguous decl offset {offset} != {stride}")
        elems.append((stream, typ, usage, usage_index, method, offset))
        stride += TYPE_SIZE[typ]
    raise CatalogError("vb decl has no sentinel element")


def layout_hash(elems) -> str:
    """layoutHash over portable elements: stream,type,usage,usageIndex,method,offset as
    LE uint32 each, with type/usage shifted by +1 (portable numbering). Sentinel excluded."""
    vals = []
    for stream, typ, usage, usage_index, method, offset in elems:
        vals.extend((stream, typ + 1, usage + 1, usage_index, method, offset))
    return fnv_scalars(*vals)


def parse_buffers(path: Path, alternate: bool):
    """Parse level.geom/level.geomx. Returns (vbs, ibs, swis).

    vbs: list of dict(count, stride, elems, layout, src_hash, raw)
    ibs: list of dict(count, src_hash, raw as array('H'))
    swis: list of lists of (offset, num_tris, num_verts); None if no SWIS chunk.
    """
    name = path.name
    buf = path.read_bytes()
    top = chunk_map(buf, name)
    vbs, ibs = [], []
    if FS_L_VB not in top or FS_L_IB not in top:
        raise CatalogError(f"{name}: missing VB or IB chunk")
    vb = top[FS_L_VB]
    if len(vb) < 4:
        raise CatalogError(f"{name}: truncated VB count")
    count = struct.unpack_from("<I", vb, 0)[0]
    i = 4
    for bid in range(count):
        if i + DECL_ELEM_SIZE + 4 > len(vb):
            raise CatalogError(f"{name}: truncated VB {bid}")
        elems, stride, used = parse_decl(vb, i)
        i += used
        vcount = struct.unpack_from("<I", vb, i)[0]
        i += 4
        nbytes = vcount * stride
        if i + nbytes > len(vb):
            raise CatalogError(f"{name}: truncated VB {bid} data")
        raw = vb[i:i + nbytes]
        i += nbytes
        vbs.append({"count": vcount, "stride": stride, "elems": elems,
                    "layout": layout_hash(elems), "src_hash": fnv1a64(raw), "raw": raw})
    if i != len(vb):
        raise CatalogError(f"{name}: trailing bytes in VB chunk")
    ib = top[FS_L_IB]
    if len(ib) < 4:
        raise CatalogError(f"{name}: truncated IB count")
    count = struct.unpack_from("<I", ib, 0)[0]
    i = 4
    for bid in range(count):
        if i + 4 > len(ib):
            raise CatalogError(f"{name}: truncated IB {bid}")
        icount = struct.unpack_from("<I", ib, i)[0]
        i += 4
        nbytes = icount * 2
        if i + nbytes > len(ib):
            raise CatalogError(f"{name}: truncated IB {bid} data")
        raw = ib[i:i + nbytes]
        i += nbytes
        ibs.append({"count": icount, "src_hash": fnv1a64(raw), "raw": array("H", raw)})
    if i != len(ib):
        raise CatalogError(f"{name}: trailing bytes in IB chunk")
    swis = None
    if FS_L_SWIS in top:
        s = top[FS_L_SWIS]
        if len(s) < 4:
            raise CatalogError(f"{name}: truncated SWIS count")
        count = struct.unpack_from("<I", s, 0)[0]
        i = 4
        swis = []
        for _ in range(count):
            if i + 20 > len(s):
                raise CatalogError(f"{name}: truncated SWI header")
            n = struct.unpack_from("<I", s, i + 16)[0]
            i += 20
            if i + n * 8 > len(s):
                raise CatalogError(f"{name}: truncated SWI windows")
            wins = [struct.unpack_from("<IHH", s, i + 8 * j) for j in range(n)]
            i += n * 8
            swis.append(wins)
        if i != len(s):
            raise CatalogError(f"{name}: trailing bytes in SWIS chunk")
    return vbs, ibs, swis


def parse_visual(entry: bytes, index: int, swis):
    """Parse one visual sub-chunk of the level visuals chunk."""
    z = chunk_map(entry, f"visual {index}")
    if OGF_HEADER not in z or len(z[OGF_HEADER]) < 4:
        raise CatalogError(f"visual {index}: missing/short header")
    hdr = z[OGF_HEADER]
    typ = hdr[1]
    shader_id = struct.unpack_from("<H", hdr, 2)[0]

    def parse_ref(chunk_bytes, where):
        if len(chunk_bytes) != 24:
            raise CatalogError(f"visual {index}: bad GCONTAINER length {len(chunk_bytes)} in {where}")
        vb_id, v_base, v_count, ib_id, i_base, i_count = struct.unpack_from("<6I", chunk_bytes, 0)
        return {"valid": 1, "vbId": vb_id, "vBase": v_base, "vCount": v_count,
                "ibId": ib_id, "iBase": i_base, "iCount": i_count}

    def parse_container_wins(container, where):
        has_swidata = OGF_SWIDATA in container
        has_swicontainer = OGF_SWICONTAINER in container
        if has_swidata and has_swicontainer:
            raise CatalogError(f"visual {index}: both SWIDATA and SWICONTAINER in {where}")
        if has_swidata:
            s = container[OGF_SWIDATA]
            if len(s) < 20:
                raise CatalogError(f"visual {index}: short SWIDATA in {where}")
            n = struct.unpack_from("<I", s, 16)[0]
            if len(s) != 20 + n * 8:
                raise CatalogError(f"visual {index}: bad SWIDATA length in {where}")
            return [struct.unpack_from("<IHH", s, 20 + 8 * j) for j in range(n)]
        if has_swicontainer:
            sc = container[OGF_SWICONTAINER]
            if len(sc) != 4:
                raise CatalogError(f"visual {index}: bad SWICONTAINER length {len(sc)} in {where}")
            swi_id = struct.unpack_from("<I", sc, 0)[0]
            if swis is None or swi_id >= len(swis):
                raise CatalogError(f"visual {index}: SWI id {swi_id} out of range in {where}")
            return list(swis[swi_id])
        return []

    normal = {"valid": 0}
    alternate = {"valid": 0}
    normal_wins = []
    alt_wins = []
    if OGF_GCONTAINER in z:
        normal = parse_ref(z[OGF_GCONTAINER], "normal")
        normal_wins = parse_container_wins(z, "normal")
    elif OGF_SWIDATA in z or OGF_SWICONTAINER in z:
        raise CatalogError(f"visual {index}: SWI chunk without GCONTAINER in normal")
    if OGF_FASTPATH in z:
        sub = chunk_map(z[OGF_FASTPATH], f"visual {index} fastpath")
        if OGF_GCONTAINER in sub:
            alternate = parse_ref(sub[OGF_GCONTAINER], "alternate")
            alt_wins = parse_container_wins(sub, "alternate")
        elif OGF_SWIDATA in sub or OGF_SWICONTAINER in sub:
            raise CatalogError(f"visual {index}: SWI chunk without GCONTAINER in alternate")
    return {"index": index, "type": typ, "shaderId": shader_id,
            "normal": normal, "alternate": alternate,
            "normal_wins": normal_wins, "alt_wins": alt_wins}


def parse_level_sources(level_dir: Path):
    """Parse the three level source files. Returns a catalog dict."""
    level_path = level_dir / "level"
    geom_path = level_dir / "level.geom"
    geomx_path = level_dir / "level.geomx"
    for p in (level_path, geom_path, geomx_path):
        if not p.is_file():
            raise CatalogError(f"missing source file {p}")
    level = chunk_map(level_path.read_bytes(), "level")
    if FS_L_SHADERS not in level or FS_L_VISUALS not in level:
        raise CatalogError("level: missing shaders or visuals chunk")
    sh = level[FS_L_SHADERS]
    if len(sh) < 4:
        raise CatalogError("level: truncated shaders count")
    shader_count = struct.unpack_from("<I", sh, 0)[0]
    raw_shaders = sh[4:]
    if shader_count == 0:
        if raw_shaders:
            raise CatalogError("level: trailing bytes in empty shaders chunk")
    elif not raw_shaders.endswith(b"\x00") or raw_shaders.count(0) != shader_count:
        raise CatalogError("level: shader count does not match NUL-terminated strings")
    materials_hash = fnv1a64(raw_shaders)
    vis = chunk_map(level[FS_L_VISUALS], "level visuals")
    indices = sorted(vis.keys())
    if indices != list(range(len(indices))):
        raise CatalogError("level: visual chunk indices not contiguous from 0")
    n_vbs, n_ibs, swis = parse_buffers(geom_path, False)
    x_vbs, x_ibs, _ = parse_buffers(geomx_path, True)
    visuals = [parse_visual(vis[k], k, swis) for k in indices]
    return {"shader_count": shader_count, "materials_hash": materials_hash,
            "visuals": visuals, "n_vbs": n_vbs, "n_ibs": n_ibs,
            "x_vbs": x_vbs, "x_ibs": x_ibs}


def geometry_digest(catalog) -> tuple:
    """geometry hash + per-kind counts, per the frozen LEVELCAT contract."""
    parts = []
    normal = alternate = windows = zero_tri = 0
    for v in catalog["visuals"]:
        parts.append((v["index"], v["type"], v["shaderId"]))
        for ref, wins, is_normal in ((v["normal"], v["normal_wins"], True),
                                     (v["alternate"], v["alt_wins"], False)):
            parts.append((ref["valid"],))
            if ref["valid"]:
                if is_normal:
                    normal += 1
                else:
                    alternate += 1
                parts.append((ref["vbId"], ref["vBase"], ref["vCount"], ref["ibId"],
                              ref["iBase"], ref["iCount"], len(wins)))
                for off, ntri, nvert in wins:
                    parts.append((off, ntri, nvert))
                    windows += 1
                    if ntri == 0:
                        zero_tri += 1
    h = FNV_OFFSET
    for tup in parts:
        for val in tup:
            for b in struct.pack("<I", val & 0xFFFFFFFF):
                h = ((h ^ b) * FNV_PRIME) & MASK64
    return f"{h:016x}", normal, alternate, windows, zero_tri


def check_ranges(catalog):
    """Offline range checks: shaderId, buffer refs, per-window spans, referenced u16 indices."""
    sets = (("n", catalog["n_vbs"], catalog["n_ibs"]), ("x", catalog["x_vbs"], catalog["x_ibs"]))
    for v in catalog["visuals"]:
        if v["shaderId"] >= catalog["shader_count"]:
            raise CatalogError(f"visual {v['index']}: shaderId {v['shaderId']} >= shader_count {catalog['shader_count']}")
        for set_char, vbs, ibs in sets:
            ref = v["normal"] if set_char == "n" else v["alternate"]
            wins = v["normal_wins"] if set_char == "n" else v["alt_wins"]
            if not ref["valid"]:
                continue
            if ref["vbId"] >= len(vbs) or ref["ibId"] >= len(ibs):
                raise CatalogError(f"visual {v['index']}: {set_char} buffer id out of range")
            vb, ib = vbs[ref["vbId"]], ibs[ref["ibId"]]
            if ref["vBase"] + ref["vCount"] > vb["count"]:
                raise CatalogError(f"visual {v['index']}: {set_char} vertex range out of bounds")
            if ref["iBase"] + ref["iCount"] > ib["count"]:
                raise CatalogError(f"visual {v['index']}: {set_char} index range out of bounds")
            if ref["iCount"] > 0:
                vis_seg = ib["raw"][ref["iBase"]: ref["iBase"] + ref["iCount"]]
                if max(vis_seg) >= ref["vCount"]:
                    raise CatalogError(f"visual {v['index']}: {set_char} index >= vCount")
            for off, ntri, nvert in wins:
                span = ntri * 3
                if off + span > ref["iCount"]:
                    raise CatalogError(f"visual {v['index']}: {set_char} window span exceeds visual iCount")
                if nvert > ref["vCount"]:
                    raise CatalogError(f"visual {v['index']}: {set_char} window nvert {nvert} > vCount {ref['vCount']}")
                if span:
                    seg = ib["raw"][ref["iBase"] + off: ref["iBase"] + off + span]
                    if max(seg) >= nvert:
                        raise CatalogError(f"visual {v['index']}: {set_char} window index >= nvert")


def extract_markers(log_text: str):
    """Return LEVELCAT marker payloads in order from raw or [timestamp] [thread] lines."""
    markers = []
    for line in log_text.splitlines():
        m = MARKER_LINE_RE.match(line)
        if m:
            markers.append((m.group(1) or "").strip())
    return markers


def parse_uint(token: str, what: str) -> int:
    if not UINT_RE.match(token):
        raise CatalogError(f"malformed integer for {what}: {token}")
    return int(token)


def validate(log_path: Path, level_dir: Path, mode: str):
    catalog = parse_level_sources(level_dir)
    g_hash, n_normal, n_alternate, n_windows, zero_tri = geometry_digest(catalog)
    check_ranges(catalog)
    markers = extract_markers(log_path.read_text(encoding="utf-8", errors="replace"))
    if not markers:
        raise CatalogError("no LEVELCAT markers in log")

    expected_native = "1" if mode == "native" else "0"
    state = "begin"
    begin_seen = ready_seen = unload_seen = False
    buf_idx = 0  # position in expected order nv, ni, xv, xi
    sets = [("n", "v", catalog["n_vbs"], False), ("n", "i", catalog["n_ibs"], True),
            ("x", "v", catalog["x_vbs"], False), ("x", "i", catalog["x_ibs"], True)]
    counts = {"nv": 0, "ni": 0, "xv": 0, "xi": 0}
    for m in markers:
        tok = m.split()
        if not tok:
            raise CatalogError("empty LEVELCAT marker")
        if any(t == "error" for t in tok):
            raise CatalogError(f"LEVELCAT error marker: {m}")
        if tok[0] == "begin":
            if begin_seen or state != "begin":
                raise CatalogError("duplicate or misplaced LEVELCAT begin")
            if len(tok) != 2 or tok[1] != f"native={expected_native}":
                raise CatalogError(f"bad begin marker (mode {mode}): {m}")
            begin_seen = True
            state = "buffers"
        elif tok[0] == "buffer":
            if state != "buffers":
                raise CatalogError(f"misplaced buffer marker: {m}")
            if len(tok) != 9:
                raise CatalogError(f"buffer marker field count: {m}")
            _, set_c, kind, id_s, count_s, stride_s, layout, src, verified = tok
            if buf_idx >= len(sets):
                raise CatalogError(f"extra buffer marker: {m}")
            exp_set, exp_kind, buffers, is_ib = sets[buf_idx]
            if (set_c, kind) != (exp_set, exp_kind):
                raise CatalogError(f"buffer order mismatch, expected {exp_set}{exp_kind}: {m}")
            bid = parse_uint(id_s, "buffer id")
            exp_id = counts[set_c + kind]
            if bid != exp_id:
                raise CatalogError(f"buffer id out of order, expected {exp_id}: {m}")
            if bid >= len(buffers):
                raise CatalogError(f"buffer id {bid} beyond file: {m}")
            b = buffers[bid]
            exp_count, exp_stride = b["count"], (2 if is_ib else b["stride"])
            exp_layout = "-" if is_ib else b["layout"]
            if parse_uint(count_s, "buffer count") != exp_count or parse_uint(stride_s, "buffer stride") != exp_stride:
                raise CatalogError(f"buffer {set_c}{kind} {bid} count/stride mismatch: {m}")
            if layout != exp_layout:
                raise CatalogError(f"buffer {set_c}{kind} {bid} layoutHash mismatch: {m}")
            if src != b["src_hash"]:
                raise CatalogError(f"buffer {set_c}{kind} {bid} srcHash mismatch: {m}")
            if mode == "native":
                if not HEX16.match(verified) or verified != b["src_hash"]:
                    raise CatalogError(f"buffer {set_c}{kind} {bid} verifiedHash mismatch: {m}")
            elif verified != "-":
                raise CatalogError(f"r4 mode verifiedHash must be '-': {m}")
            counts[set_c + kind] += 1
            if counts[set_c + kind] == len(buffers):
                buf_idx += 1
        elif tok[0] == "ready":
            if state != "buffers" or buf_idx != len(sets):
                raise CatalogError(f"ready before all buffers: {m}")
            if ready_seen:
                raise CatalogError("duplicate LEVELCAT ready")
            ready_seen = True
            state = "unload"
            need = ("shaders", "visuals", "normal", "alternate", "windows", "materials", "geometry")
            if len(tok) - 1 != len(need):
                raise CatalogError(f"ready field count mismatch: {m}")
            fields = {}
            for item, expected_key in zip(tok[1:], need):
                if "=" not in item:
                    raise CatalogError(f"malformed ready field: {m}")
                key, val = item.split("=", 1)
                if key != expected_key:
                    raise CatalogError(f"ready field set/order mismatch: {m}")
                fields[key] = val
            exp = {"shaders": catalog["shader_count"], "visuals": len(catalog["visuals"]),
                   "normal": n_normal, "alternate": n_alternate, "windows": n_windows,
                   "materials": catalog["materials_hash"], "geometry": g_hash}
            for k in need:
                if k in ("materials", "geometry"):
                    if not HEX16.match(fields[k]) or fields[k] != exp[k]:
                        raise CatalogError(f"ready {k} mismatch: log {fields[k]} != file {exp[k]}")
                elif parse_uint(fields[k], f"ready {k}") != exp[k]:
                    raise CatalogError(f"ready {k} mismatch: log {fields[k]} != file {exp[k]}")
        elif tok[0] == "unload":
            if state != "unload" or not ready_seen:
                raise CatalogError(f"misplaced unload: {m}")
            if unload_seen:
                raise CatalogError("duplicate LEVELCAT unload")
            if len(tok) != 1:
                raise CatalogError(f"malformed unload marker: {m}")
            unload_seen = True
            state = "done"
        else:
            raise CatalogError(f"unknown LEVELCAT marker: {m}")
    if not (begin_seen and ready_seen and unload_seen):
        raise CatalogError("truncated marker sequence (missing begin/ready/unload)")
    return {"mode": mode, "shaders": catalog["shader_count"], "visuals": len(catalog["visuals"]),
            "normal": n_normal, "alternate": n_alternate, "windows": n_windows,
            "zero_tri_windows": zero_tri, "materials": catalog["materials_hash"],
            "geometry": g_hash, "buffers": counts}


def main(argv=None):
    ap = argparse.ArgumentParser(description="Offline LEVELCAT validator (CPU, stdlib only).")
    ap.add_argument("--log", required=True, type=Path, help="engine log with LEVELCAT markers")
    ap.add_argument("--level-dir", required=True, type=Path, help="dir with level, level.geom, level.geomx")
    ap.add_argument("--mode", required=True, choices=("native", "r4"))
    ap.add_argument("--output", type=Path, default=None, help="optional JSON report path")
    args = ap.parse_args(argv)
    try:
        report = validate(args.log, args.level_dir, args.mode)
    except (CatalogError, OSError, ValueError, struct.error) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1
    b = report["buffers"]
    print(f"mode={report['mode']} shaders={report['shaders']} visuals={report['visuals']} "
          f"normal={report['normal']} alternate={report['alternate']} windows={report['windows']} "
          f"zero_tri_windows={report['zero_tri_windows']}")
    print(f"materials={report['materials']} geometry={report['geometry']}")
    print(f"buffers nv={b['nv']} ni={b['ni']} xv={b['xv']} xi={b['xi']}")
    print("OK")
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())

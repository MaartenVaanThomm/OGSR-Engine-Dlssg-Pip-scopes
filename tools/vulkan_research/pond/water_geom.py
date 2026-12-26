"""Water geometry of level.geom and a small rasteriser, shared by the pond tools.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import re, struct
import numpy as np

W, H = 2560, 1440
SIZE_OF = {0: 4, 1: 8, 2: 12, 3: 16, 4: 4, 5: 4, 6: 4, 7: 8, 8: 4, 9: 4, 10: 8, 11: 4, 12: 4, 13: 4, 14: 4, 15: 4, 16: 8}


def load_geom(path):
    """(geom bytes, vertex buffers as (offset, count, stride), index buffers as (offset, count))"""
    geom = open(path, 'rb').read()
    chunks, at = {}, 0
    while at + 8 <= len(geom):
        cid, size = struct.unpack_from('<II', geom, at); chunks[cid] = (at + 8, size); at += 8 + size
    p, _ = chunks[9]; count = struct.unpack_from('<I', geom, p)[0]; p += 4; vbs = []
    for _i in range(count):
        n = 0
        while struct.unpack_from('<H', geom, p + 8*n)[0] != 0xFF: n += 1
        dcl = [struct.unpack_from('<HHBBBB', geom, p + 8*i) for i in range(n)]; p += 8*(n + 1)
        stride = max(e[1] + SIZE_OF[e[2]] for e in dcl); v = struct.unpack_from('<I', geom, p)[0]; p += 4
        vbs.append((p, v, stride)); p += v*stride
    p, _ = chunks[10]; count = struct.unpack_from('<I', geom, p)[0]; p += 4; ibs = []
    for _i in range(count):
        c = struct.unpack_from('<I', geom, p)[0]; p += 4; ibs.append((p, c)); p += 2*c
    return geom, vbs, ibs


def mesh(level, vb, ib, base, count, first, indices):
    """triangles (n, 3, 3) of one draw"""
    geom, vbs, ibs = level
    off, total, stride = vbs[vb]
    assert base + count <= total
    pos = np.frombuffer(geom, np.uint8, count*stride, off + base*stride).reshape(count, stride)[:, :12].copy().view('<f4')
    idx = np.frombuffer(geom, '<u2', indices, ibs[ib][0] + 2*first).astype(int).reshape(-1, 3)
    return pos.astype(np.float64)[idx]


def water_draws(log_text, frame=r'\d+'):
    """{ordinal: (vb, ib, base, vertex count, first index, index count)} of LEVELFORWARDDRAW water rows"""
    draws = {}
    for m in re.finditer(r'LEVELFORWARDDRAW \d+ %s main ([\d -]+)' % frame, log_text):
        v = [int(t) for t in m.group(1).split()]
        if v[1] == 2: draws[v[2]] = (v[4], v[5], v[7], v[8], v[9], v[10])
    return draws


def project(tris, vp):
    return np.concatenate([tris, np.ones(tris.shape[:2] + (1,))], 2) @ vp


def clip_near(tri):                       # keep z >= 0 (D3D near plane)
    out = []
    for i in range(3):
        a, b = tri[i], tri[(i + 1) % 3]
        if a[2] >= 0: out.append(a)
        if (a[2] >= 0) != (b[2] >= 0): out.append(a + (b - a) * (a[2] / (a[2] - b[2])))
    return out

def raster(tris, depth):
    H, W = depth.shape
    covered = np.zeros((H, W), bool); passed = np.zeros((H, W), bool)
    for tri in tris:
        poly = clip_near(tri)
        for k in range(1, len(poly) - 1):
            c = np.array([poly[0], poly[k], poly[k + 1]])
            x = (c[:, 0]/c[:, 3] + 1) * W/2; y = (1 - c[:, 1]/c[:, 3]) * H/2; z = c[:, 2]/c[:, 3]
            area = (x[1]-x[0])*(y[2]-y[0]) - (y[1]-y[0])*(x[2]-x[0])
            if area <= 0: continue        # clockwise on screen (y down) is the front face
            x0, x1 = max(int(np.floor(x.min())), 0), min(int(np.ceil(x.max())), W)
            y0, y1 = max(int(np.floor(y.min())), 0), min(int(np.ceil(y.max())), H)
            if x0 >= x1 or y0 >= y1: continue
            px, py = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
            e = [(x[(i+2)%3]-x[(i+1)%3])*(py-y[(i+1)%3]) - (y[(i+2)%3]-y[(i+1)%3])*(px-x[(i+1)%3]) for i in range(3)]
            inside = (e[0] >= 0) & (e[1] >= 0) & (e[2] >= 0)
            d = (e[0]*z[0] + e[1]*z[1] + e[2]*z[2]) / area
            covered[y0:y1, x0:x1] |= inside
            passed[y0:y1, x0:x1] |= inside & (d >= 0) & (d <= depth[y0:y1, x0:x1])
    return covered, passed

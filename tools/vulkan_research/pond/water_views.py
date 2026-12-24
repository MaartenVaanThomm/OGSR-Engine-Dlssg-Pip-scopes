"""Search for a viewpoint that shows water: uncovered parts of Cordon's water, candidate eyes around
them, visible water pixels against the collision mesh (640x360 raster, counted as 2560x1440).
usage: water_views.py <level.geom> <level.cform> <game.log with LEVELFORWARDDRAW rows> [...]
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import struct, sys
import numpy as np
from water_geom import load_geom, mesh, water_draws, project, clip_near

level = load_geom(sys.argv[1])
draws = {}
for path in sys.argv[3:]:
    draws.update(water_draws(open(path, errors='replace').read()))
allw = np.concatenate([mesh(level, *v) for v in draws.values()])
cf = open(sys.argv[2], 'rb').read()
ver, nv, nf = struct.unpack_from('<III', cf, 0); assert 36 + nv*12 + nf*16 == len(cf) or 32 + 4 + nv*12 + nf*16 == len(cf), (ver, nv, nf, len(cf))
at = len(cf) - nf*16 - nv*12
V = np.frombuffer(cf, '<f4', nv*3, at).reshape(-1, 3).astype(float)
F = np.frombuffer(cf, '<u4', nf*4, at + nv*12).reshape(-1, 4)[:, :3].astype(int)
T = V[F]; C = T.mean(1)
W, H = 640, 360
def draw(clips, depth, mark=None):
    for tri in clips:
        if (tri[:, 2] < 0).all() or (tri[:, 0] > tri[:, 3]).all() or (tri[:, 0] < -tri[:, 3]).all() or (tri[:, 1] > tri[:, 3]).all() or (tri[:, 1] < -tri[:, 3]).all(): continue
        poly = clip_near(tri)
        for k in range(1, len(poly) - 1):
            c = np.array([poly[0], poly[k], poly[k + 1]])
            x = (c[:, 0]/c[:, 3] + 1) * W/2; y = (1 - c[:, 1]/c[:, 3]) * H/2; z = c[:, 2]/c[:, 3]
            area = (x[1]-x[0])*(y[2]-y[0]) - (y[1]-y[0])*(x[2]-x[0])
            if area == 0 or (mark is not None and area < 0): continue
            x0, x1 = max(int(x.min()), 0), min(int(x.max()) + 1, W)
            y0, y1 = max(int(y.min()), 0), min(int(y.max()) + 1, H)
            if x0 >= x1 or y0 >= y1: continue
            px = np.arange(x0, x1) + .5; py = (np.arange(y0, y1) + .5)[:, None]
            e = [((x[(i+2)%3]-x[(i+1)%3])*(py-y[(i+1)%3]) - (y[(i+2)%3]-y[(i+1)%3])*(px-x[(i+1)%3])) / area for i in range(3)]
            inside = (e[0] >= 0) & (e[1] >= 0) & (e[2] >= 0)
            d = e[0]*z[0] + e[1]*z[1] + e[2]*z[2]
            box = depth[y0:y1, x0:x1]
            if mark is None:
                np.minimum(box, np.where(inside & (d >= 0), d, np.inf), out=box)
            else:
                mark[y0:y1, x0:x1] |= inside & (d >= 0) & (d <= box)
def visible(vp, eye, reach=160):
    depth = np.ones((H, W))
    near = (np.linalg.norm(C - eye, axis=1) < reach)
    clips = project(T[near], vp)
    out = ((clips[..., 2] < 0).all(1) | (clips[..., 0] > clips[..., 3]).all(1) | (clips[..., 0] < -clips[..., 3]).all(1)
           | (clips[..., 1] > clips[..., 3]).all(1) | (clips[..., 1] < -clips[..., 3]).all(1))
    draw(clips[~out], depth)
    mark = np.zeros((H, W), bool)
    draw(project(allw, vp), depth + 2e-5, mark)
    return int(mark.sum()) * 16, depth
A, B, Cc = T[:, 0], T[:, 1], T[:, 2]
mn, mx = T.min(1), T.max(1)
def hits(x, z):
    """heights where the vertical line at (x, z) crosses the collision mesh"""
    s = (mn[:, 0] <= x) & (mx[:, 0] >= x) & (mn[:, 2] <= z) & (mx[:, 2] >= z)
    a, b, c = A[s], B[s], Cc[s]
    d = (b[:, 2]-c[:, 2])*(a[:, 0]-c[:, 0]) + (c[:, 0]-b[:, 0])*(a[:, 2]-c[:, 2])
    ok = np.abs(d) > 1e-9
    a, b, c, d = a[ok], b[ok], c[ok], d[ok]
    u = ((b[:, 2]-c[:, 2])*(x-c[:, 0]) + (c[:, 0]-b[:, 0])*(z-c[:, 2]))/d
    v = ((c[:, 2]-a[:, 2])*(x-c[:, 0]) + (a[:, 0]-c[:, 0])*(z-c[:, 2]))/d
    k = (u >= 0) & (v >= 0) & (u + v <= 1)
    return u[k]*a[k, 1] + v[k]*b[k, 1] + (1-u[k]-v[k])*c[k, 1]
uncovered = {}
for name, x0, x1, z0, z1, y in (('2409', -271, -231, -45, -5, -13.8), ('low', -236, -161, -313, -213, -36.6)):
    step = 2 if name == '2409' else 4
    pts = [(x, z) for x in np.arange(x0+1, x1, step) for z in np.arange(z0+1, z1, step)]
    opened = []
    for x, z in pts:
        h = hits(x, z)
        if not (h > y + .05).any(): opened.append((x, z))
    o = np.array(opened) if opened else np.zeros((0, 2))
    print(name, 'water y', y, 'grid points', len(pts), 'uncovered', len(o), '~m2', len(o)*step*step, 'centre', o.mean(0).round(1).tolist() if len(o) else None, 'min', o.min(0).tolist() if len(o) else None, 'max', o.max(0).tolist() if len(o) else None)
    uncovered[name] = o
XS, YS = 0.842, 1.497
def look(eye, target, near=0.2, far=600.0):
    f = target - eye; f /= np.linalg.norm(f); r = np.cross([0, 1, 0], f); r /= np.linalg.norm(r); u = np.cross(f, r)
    view = np.eye(4); view[:3, 0], view[:3, 1], view[:3, 2] = r, u, f; view[3, :3] = -eye @ np.c_[r, u, f]
    q = far/(far-near)
    return view @ np.array([[XS, 0, 0, 0], [0, YS, 0, 0], [0, 0, q, 1], [0, 0, -q*near, 0]])
for name, y in (('2409', -13.8), ('low', -36.6)):
    c = uncovered[name].mean(0); target = np.array([c[0], y, c[1]])
    cand = []
    for r in ((8, 14, 22) if name == '2409' else (10, 25)):
        for a in range(0, 360, 45):
            x, z = c[0] + r*np.cos(np.radians(a)), c[1] + r*np.sin(np.radians(a))
            h = hits(x, z); h = h[h < y + 8]
            if len(h) == 0 or h.max() < y - .4: continue      # no ground, or under water
            eye = np.array([x, h.max() + 1.7, z])
            if (hits(x, z) > h.max() + .2).any() and hits(x, z)[hits(x, z) > h.max() + .2].min() < eye[1] + .3: continue
            n, _ = visible(look(eye, target), eye, 90)
            cand.append((n, eye.round(1).tolist(), target.round(1).tolist(), r, a))
    cand.sort(reverse=True)
    print(name, 'candidates', len(cand))
    for row in cand[:5]: print('  pixels %d eye %s look_at %s radius %d azimuth %d' % row)

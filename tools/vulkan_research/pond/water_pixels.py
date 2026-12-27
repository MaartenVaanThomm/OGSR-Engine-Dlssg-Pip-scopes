"""Water pixels per captured Vulkan frame: the logged water draws of level.geom, rasterised with the
captured view-projection against the captured opaque depth.
usage: water_pixels.py <level.geom> <capture folder> [...]
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import pathlib, re, sys
import numpy as np
from water_geom import W, H, load_geom, mesh, water_draws, project, raster

level = load_geom(sys.argv[1])
for folder in map(pathlib.Path, sys.argv[2:]):
    log = (folder/'game.log').read_text(errors='replace')
    for f in sorted(int(d.name[1:]) for d in (folder/'m').iterdir() if d.name.startswith('f')):
        rows = water_draws(log, f)
        head = re.findall(r'LEVELWATER \d+ %d main (\d+) (\d+)' % f, log)
        vp = np.fromfile(folder/'l'/f'f{f}'/'main.vp', '<f4').reshape(4, 4).astype(np.float64)
        depth = np.fromfile(folder/'m'/f'f{f}'/'main.depth.raw', '<f4').reshape(H, W)
        tris = [t for v in rows.values() for t in project(mesh(level, *v), vp)]
        covered, passed = raster(tris, depth)
        print(f'{folder.name} f{f}: water_draws={len(rows)} logged={head[0][1] if head else None} '
              f'triangles={len(tris)} on_screen={covered.sum()} visible={passed.sum()}')

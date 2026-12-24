"""Scores the V5 pond check: the player stands at the viewpoint and water is visible there.
The camera comes from the R4 dump's view_projection; the logged water draws of level.geom are
rasterised against the dump's opaque G-buffer depth.
usage: pond_check.py <run folder> <level.geom> <game.log with LEVELFORWARDDRAW rows> [...]
Exit code 0 and a last line "POND PASS", or 1 and "POND FAIL".
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import json, pathlib, sys
import numpy as np
from water_geom import W, H, load_geom, mesh, water_draws, project, raster

EYE_XZ, EYE_Y = np.array([-240.3, -15.3]), (-13.1, -12.0)  # floor -14.18, standing eye about 1.6 above it
LOOK = np.array([-245.9, -21.0]) - EYE_XZ
MIN_PIXELS = 1000

run = pathlib.Path(sys.argv[1])
level = load_geom(sys.argv[2])
draws = {}
for path in sys.argv[3:]:
    draws.update(water_draws(open(path, errors='replace').read()))
tris = np.concatenate([mesh(level, *v) for v in draws.values()])

records = [json.loads(line) for line in (run/'dump'/'manifest.jsonl').read_text().splitlines()]
depths = [r for r in records if r.get('stage') == 'gbuffer' and r.get('role') == 'depth' and r.get('view') == 'main']
failures, eyes = [], []
for r in depths:
    f = r['play_frame']
    vp = np.array(r['view_projection']).reshape(4, 4)
    eye = np.linalg.solve(vp[:3][:, [0, 1, 3]].T, -vp[3, [0, 1, 3]])  # the point with clip x = y = w = 0
    forward = vp[[0, 2], 3] / np.linalg.norm(vp[[0, 2], 3])
    depth = (np.fromfile(run/'dump'/r['file'], '<u4') & 0xFFFFFF).reshape(H, W) / 0xFFFFFF
    _, passed = raster(project(tris, vp), depth)
    pixels = int(passed.sum())
    heading = float(forward @ LOOK / np.linalg.norm(LOOK))
    print(f'play {f}: eye=({eye[0]:.2f}, {eye[1]:.2f}, {eye[2]:.2f}) heading_cos={heading:.3f} water_visible={pixels}')
    eyes.append(eye)
    if pixels < MIN_PIXELS: failures.append(f'play {f}: {pixels} water pixels < {MIN_PIXELS}')
    if np.linalg.norm(eye[[0, 2]] - EYE_XZ) > 0.5: failures.append(f'play {f}: not at the viewpoint')
    if not EYE_Y[0] <= eye[1] <= EYE_Y[1]: failures.append(f'play {f}: eye height {eye[1]:.2f} outside {EYE_Y}')
    if heading < 0.98: failures.append(f'play {f}: looks the wrong way')
if len(eyes) != 2: failures.append(f'{len(eyes)} depth dumps, want 2')
elif np.linalg.norm(eyes[1] - eyes[0]) > 0.1: failures.append('the player is still moving')
log = (run/'game.log').read_text(errors='replace')
at = [line[line.index('N7POND'):] for line in log.splitlines() if 'N7POND' in line]
print(*at, sep='\n')
if len(at) < 3: failures.append('the pond script did not report all three lines')
for failure in failures: print('FAIL:', failure)
print('POND FAIL' if failures else 'POND PASS')
sys.exit(1 if failures else 0)

"""Offline inspection of tagged desktop captures. No GPU decode or display."""

import argparse
import csv
import io
import json
import math
import sys
from functools import lru_cache
from pathlib import Path

import cv2 as cv
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scope_inventory as inventory
import scope_route

cv.ocl.setUseOpenCL(False)
cv.setNumThreads(1)


def decode_id(frame):
    cells = frame[2:6, :256, 1].reshape(4, 32, 8)[:, :, 2:6].mean(axis=(0, 2))
    if ((cells > 65) & (cells < 190)).any():
        return None
    low, high = np.packbits(cells > 128, bitorder='little').view('<u2')
    return int(low) if low ^ high == 65535 else None


def decode(video, last, size):
    cap = cv.VideoCapture(str(video), cv.CAP_FFMPEG)
    images, times = {}, {}
    duplicates = unreadable = 0
    previous = -1
    try:
        if not cap.isOpened() or (cap.get(3), cap.get(4)) != size:
            raise ValueError(f'Bad video or client dimensions: {video}')
        while True:
            ok, frame = cap.read()
            if not ok:
                break
            tick = decode_id(frame)
            if tick is None:
                unreadable += int(0 <= previous < last)
                continue
            if tick < previous or tick > last:
                raise ValueError(f'Invalid presentation order: {previous} -> {tick}')
            if tick == previous:
                duplicates += 1
                continue
            previous = tick
            times[tick] = cap.get(cv.CAP_PROP_POS_MSEC)
            frame[:8, :256] = 0
            images[tick] = cv.cvtColor(
                cv.resize(frame, (640, 360), interpolation=cv.INTER_AREA), cv.COLOR_BGR2GRAY
            )
        if cap.get(1) != cap.get(7) or len(images) < 2:
            raise ValueError(f'Incomplete decode or missing frame IDs: {video}')
    finally:
        cap.release()
    gaps = np.diff(list(times.values()))
    if gaps.min() <= 0:
        raise ValueError('Non-monotonic timestamps')
    return images, {
        'pts_ms': times,
        'repeats': duplicates,
        'unreadable': unreadable,
        'missing': sorted(set(range(last + 1)) - images.keys()),
        'longest_gap_ms': float(gaps.max()),
    }


def telemetry(folder):
    meta = json.loads((folder / 'meta.json').read_text(encoding='utf-8-sig'))
    if meta['timing_only'] or meta['install_warnings']:
        raise ValueError('Expected a clean capture')
    script = (folder / 'scenario.imr').read_text(encoding='ascii')
    if script != scope_route.route(
        script, 'marker seg:forward' in script, 'marker seg:increase' in script, 'action crouch down' in script
    ):
        raise ValueError('Unknown route')
    ticks = scope_route.schedule(script)
    raw = (folder / 'resolved.inventory').read_bytes()
    try:
        text = raw.decode('utf-8-sig')
    except UnicodeDecodeError:
        text = raw.decode('cp1251')
    fixture = inventory.requested_fixture(folder, inventory.manifest(csv.DictReader(io.StringIO(text))), meta)
    (bench,) = folder.glob('*.bench.csv')
    motion = bench.with_name(bench.name.removesuffix('.bench.csv') + '.csv')
    mask = {'Off': '0000000', 'On': '1111111'}[meta['optimization_mode']]
    rows = []
    control = fixture['render'] == 'control'
    with motion.open(encoding='utf-8-sig') as m, bench.open(encoding='utf-8-sig') as b:
        for i, (r, s) in enumerate(zip(csv.DictReader(m), csv.DictReader(b), strict=True)):
            if (
                r['frame'] != str(i)
                or s['replay_frame'] != str(i)
                or r['opt_mask'] != mask
                or s['snap_ok'] != '1'
                or s['pip_ran'] != r['pip']
                or (s['aimed'] == '1' and s['pip_ran'] != '1')
                or (control and (s['pip_ran'] != '0' or r['pip'] != '0'))
            ):
                raise ValueError(f'Bad snapshot or unexpected render state at {i}')
            if s['flash'] == '1' and not rows and r['marker'] == 'flash' and s['counted'] == '0':
                continue
            t = len(rows)
            if t >= len(ticks) or s['flash'] != '0' or not math.isclose(float(r['dt']), 0.01, abs_tol=1e-6):
                raise ValueError(f'Bad replay clock at {t}')
            seg, marker, _ = ticks[t]
            if (
                (s['seg_name'], s['marker'], r['actions']) != ticks[t]
                or r['marker'] != marker
                or s['play_frame'] != str(t)
                or s['counted'] != str(int(bool(seg)))
                or s['last_sample'] != str(int(t == len(ticks) - 1))
            ):
                raise ValueError(
                    f'Route mismatch at {t}: {ticks[t]} vs {s["seg_name"], s["marker"], r["actions"]}'
                )
            pose = [float(r[k]) for k in ('actor_x', 'actor_y', 'actor_z', 'cam_yaw', 'cam_pitch')]
            if not all(map(math.isfinite, pose + [float(r[k]) for k in ('zoom', 'pip_fov', 't_ms')])):
                raise ValueError(f'Non-finite telemetry at {t}')
            if rows and float(r['t_ms']) <= rows[-1]['time']:
                raise ValueError(f'Non-monotonic present timestamp at {t}')
            if seg:
                inventory.verify_frame(r, s, pose, fixture, moving=seg != 'still')
                if not control and float(r['pip_fov']) <= 0:
                    raise ValueError(f'Missing FOV at {t}')
            if (t < 50 or t >= len(ticks) - 30) and (float(r['zoom']) or int(r['pip']) or int(s['pip_ran'])):
                raise ValueError(f'Unexpected activation at {t}')
            rows.append(
                {
                    'seg': seg,
                    'pose': pose,
                    'time': float(r['t_ms']),
                    'zoom': float(r['zoom']),
                    'fov': float(r['pip_fov']),
                    'pip': int(r['pip']),
                    'inputs': (r['in_dx'], r['in_dy']),
                }
            )
    if len(rows) != len(ticks):
        raise ValueError('Incomplete route')
    still = [r for r in rows if r['seg'] == 'still']
    if any(math.dist(r['pose'], still[0]['pose']) > 0.001 or r['fov'] != still[0]['fov'] for r in still):
        raise ValueError('Unstable stationary preflight')
    if 'marker seg:increase' in script:
        for name, sign in [('increase', -1), ('decrease', 1)]:
            start = next(i for i, r in enumerate(rows) if r['seg'] == name)
            fov = [rows[start - 1]['fov']] + [r['fov'] for r in rows if r['seg'] == name]
            if sign * (fov[-1] - fov[0]) <= 0 or np.min(sign * np.diff(fov)) < -0.001:
                raise ValueError(f'No monotone FOV response in {name}')
            if max(fov[-21:]) - min(fov[-21:]) > 0.001:
                raise ValueError(f'No FOV plateau in {name}')
    if 'action crouch down' in script:
        for start in [len(rows) - 511, len(rows) - 256]:
            if rows[start + 130]['zoom'] != 1 or rows[start + 220]['zoom'] != 0:
                raise ValueError(f'Incomplete zoom cycle at {start}')
    for name, _ in scope_route.SWEEP + scope_route.WALK:
        poses = [r['pose'] for r in rows if r['seg'] == name]
        if not poses:
            continue
        if (
            name in ('pan', 'reverse', 'vertical', 'flick')
            and max(math.dist(poses[0][3:], p[3:]) for p in poses) < 0.01
        ):
            raise ValueError(f'No camera movement in {name}')
        if name in ('forward', 'strafe', 'return', 'back') and math.dist(poses[0][:3], poses[-1][:3]) < 0.1:
            raise ValueError(f'Blocked movement in {name}')
    return meta, fixture, rows


def capture(folder, meta, rows):
    size = tuple(meta['window_rect'][k] for k in ('width', 'height'))
    if size[0] * 9 != size[1] * 16:
        raise ValueError('This analysis profile requires 16:9')
    frames, info = decode(folder / 'video.mp4', len(rows) - 1, size)
    info.update(
        source=(folder / 'video.mp4').resolve().as_uri(),
        mode=meta['optimization_mode'],
        transition_ticks=changes(rows),
        present_ms=[r['time'] for r in rows],
        longest_present_gap_ms=float(np.diff([r['time'] for r in rows]).max()),
    )
    return frames, info


def pose_matches(a, b):
    return (
        a['seg'] == b['seg']
        and a['pip'] == b['pip']
        and abs(a['zoom'] - b['zoom']) <= 0.05
        and abs(a['fov'] - b['fov']) <= 0.01
        and math.dist(a['pose'][:3], b['pose'][:3]) <= 0.03
        and math.dist(a['pose'][3:], b['pose'][3:]) <= 0.0005
    )


def landmark(a, b):
    # Background patch outside the lens and HUD. No image warping to conceal view offsets.
    shift, confidence = cv.phaseCorrelate(a[50:300, 90:240].astype('f'), b[50:300, 90:240].astype('f'))
    return math.hypot(*shift) <= 3 and confidence >= 0.25


def track(image, radius):
    # Fit the dark housing between the known inner and outer radii by template correlation.
    n = radius + 16
    y, x = np.ogrid[-n : n + 1, -n : n + 1]
    d = np.hypot(y, x)
    template = np.zeros(d.shape, np.float32)
    template[(d >= radius) & (d < radius + 12)] = -1
    template[(d >= radius - 6) & (d < radius)] = 1
    template[(d >= radius + 12) & (d < radius + 18)] = 1
    patch = image[180 - n - 15 : 180 + n + 16, 320 - n - 15 : 320 + n + 16]
    _, score, _, (dx, dy) = cv.minMaxLoc(cv.matchTemplate(patch.astype('f'), template, cv.TM_CCOEFF_NORMED))
    return 305 + dx, 165 + dy, score


def regions(center, radius):
    return region_masks(*center[:2], radius)


@lru_cache(maxsize=32)
def region_masks(x, y, radius):
    iy, ix = np.ogrid[:360, :640]
    d = np.hypot(iy - y, ix - x)
    return {
        'reticle': d < radius * 0.32,
        'lens': (d >= radius * 0.32) & (d < radius - 4),
        'edge': abs(d - radius) <= 4,
        'housing': (d > radius + 4) & (d <= radius + 14),
        'outside': (d > radius + 14) & (iy > 8),
    }


def independent(frame, previous, masks, moving):
    findings = []
    if frame.std() < 2:
        findings.append('flat_frame')
    if masks and frame[masks['lens']].std() < 2:
        findings.append('flat_lens')
    if previous is not None and moving:
        delta = cv.absdiff(previous, frame)
        if delta.mean() < 0.5:
            findings.append('freeze')
        elif masks and delta[masks['lens']].mean() < 0.5:
            findings.append('lens_freeze')
    return findings


# Triage levels only. Phase 7 must calibrate these on held-out repeats.
LIMIT = {'reticle': 32, 'lens': 32, 'edge': 36, 'housing': 30, 'outside': 30}


def spatial(a, b, masks):
    diff = cv.absdiff(a, b)
    # A compact missing patch can disappear in a whole-region average.
    local = cv.blur(diff, (11, 11))
    metrics = {}
    flags = []
    for key, mask in masks.items():
        values = diff[mask]
        peak = int(local[mask].max())
        metrics[key] = [round(float(values.mean()), 3), peak, int((values > 50).sum())]
        if metrics[key][0] > LIMIT[key] or peak > 110:
            flags.append(key)
    return flags, metrics


def changes(rows):
    return [t for t in range(1, len(rows)) if rows[t]['pip'] != rows[t - 1]['pip']]


def compare(rows, images, radius):
    a, b = rows
    left, right = images
    events, invalid, metrics, matched = {}, {}, {}, []
    centers = [{t: track(f, radius) for t, f in side.items() if radius and a[t]['seg']} for side in images]

    def flag(t, reason):
        events.setdefault(t, []).append(reason)

    for t in sorted(set(changes(a)) ^ set(changes(b))):
        flag(t, 'transition')
    for t, (x, y) in enumerate(zip(a, b, strict=True)):
        if x['inputs'] != y['inputs']:
            raise ValueError(f'Input mismatch at {t}')
        moving = t > 0 and (
            math.dist(x['pose'][3:], a[t - 1]['pose'][3:]) > 0.0005
            or math.dist(x['pose'][:3], a[t - 1]['pose'][:3]) > 0.01
        )
        for i, side in enumerate(images):
            if t in side:
                own = regions(centers[i][t], radius) if t in centers[i] else None
                for reason in independent(side[t], side.get(t - 1), own, moving):
                    flag(t, ('reference_' if i == 0 else '') + reason)
        if t not in left or t not in right:
            invalid[t] = 'capture'
        elif not pose_matches(x, y):
            invalid[t] = 'pose_or_state'
        elif not landmark(left[t], right[t]):
            invalid[t] = 'landmark'
        else:
            masks = {'outside': np.ones_like(left[t], bool)}
            if t in centers[0]:
                ref, current = [side[t] for side in centers]
                if ref[2] < 0.1:
                    invalid[t] = 'reference_mask'
                    continue
                if current[2] < 0.1 or math.dist(ref[:2], current[:2]) > 4:
                    flag(t, 'bounds')
                masks = regions(ref, radius)
            flags, metrics[t] = spatial(left[t], right[t], masks)
            for reason in flags:
                flag(t, reason)
            matched.append(t)
    return {
        'events': events,
        'invalid': invalid,
        'matched': matched,
        'metrics': metrics,
        'centers': centers,
        'segments': [x['seg'] for x in a],
        'position_delta': [math.dist(x['pose'][:3], y['pose'][:3]) for x, y in zip(a, b)],
        'transitions': [changes(a), changes(b)],
    }


def intervals(ticks):
    groups = []
    for t in sorted(ticks):
        if not groups or t > groups[-1][1] + 1:
            groups.append([t, t])
        else:
            groups[-1][1] = t
    return groups


def evidence(out, result, images, radius):
    # Context clips and stills are derived from the exact decoded samples used for scoring.
    examples = sorted(set(result['matched']) - result['events'].keys())
    groups = intervals(result['events'])
    if examples:
        import random

        groups.extend([[t, t] for t in random.Random(42).sample(examples, min(2, len(examples)))])
    for first, last in groups:
        stem = f'{first:05d}-{last:05d}'

        def score(t):
            return max((v[1] for v in result['metrics'].get(t, {}).values()), default=0)

        worst = max(range(first, last + 1), key=score)
        video = cv.VideoWriter(str(out / (stem + '.avi')), cv.VideoWriter_fourcc(*'MJPG'), 30, (1920, 360))
        if not video.isOpened():
            raise ValueError('MJPG writer unavailable')
        try:
            for t in range(max(0, first - 15), min(result['ticks'], last + 16)):
                a, b = (side.get(t) for side in images)
                if a is None or b is None:
                    strip = np.zeros((360, 1920, 3), np.uint8)
                    label = 'missing capture'
                else:
                    heat = cv.applyColorMap(cv.absdiff(a, b), cv.COLORMAP_INFERNO)
                    strip = np.hstack([cv.cvtColor(f, cv.COLOR_GRAY2BGR) for f in (a, b)] + [heat])
                    label = ', '.join(result['events'].get(t, [])) or result['invalid'].get(t, 'matched')
                    if t in result['centers'][0]:
                        x, y, _ = result['centers'][0][t]
                        for r in (int(radius * 0.32), radius - 4, radius + 4, radius + 14):
                            cv.circle(strip, (1280 + x, y), r, (0, 255, 255), 1)
                cv.putText(strip, f'{t}: {label}', (10, 25), cv.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 255), 1)
                video.write(strip)
                if t in (first, worst, last) and not cv.imwrite(str(out / f'{stem}-{t}.png'), strip):
                    raise OSError('Cannot write evidence')
        finally:
            video.release()
        result.setdefault('clips', []).append(
            {
                'file': stem + '.avi',
                'first': first,
                'last': last,
                'worst': worst,
                'sample': first not in result['events'],
            }
        )


def analyze(left, right, out, radius):
    if out.exists():
        raise FileExistsError(out)
    if left.resolve() == right.resolve():
        raise ValueError('Independent recordings required')
    runs = [telemetry(d) for d in (left, right)]
    ma, mb = [run[0] for run in runs]
    if ma['optimization_mode'] != 'Off' or any(
        ma[k] != mb[k] for k in ('scenario_sha256', 'save_sha256', 'exe_sha256')
    ):
        raise ValueError('Mismatched baseline, scenario, save or build')
    if (left / 'resolved.inventory').read_bytes() != (right / 'resolved.inventory').read_bytes():
        raise ValueError('Inventory changed')

    def profile(folder):
        return [
            line
            for line in (folder / 'staged.ltx').read_bytes().splitlines()
            if not line.startswith(b'r_3dss_pip_opt_')
        ]

    if profile(left) != profile(right):
        raise ValueError('Profiles differ outside optimization switches')
    fixture = runs[0][1]
    if fixture['render'] == 'control':
        radius = None
    elif radius is None:
        if fixture['scope'] != 'wpn_addon_scope_pso':
            raise ValueError('Supply a visually verified --radius at 640x360 for this optic')
        radius = 57
    rows = [run[2] for run in runs]
    images, info = [], []
    for folder, (meta, _, data) in zip((left, right), runs):
        size = tuple(meta['window_rect'][k] for k in ('width', 'height'))
        if size != (ma['window_rect']['width'], ma['window_rect']['height']):
            raise ValueError('Expected identical 16:9 captures')
        frames, details = capture(folder, meta, data)
        images.append(frames)
        info.append(details)
    result = compare(rows, images, radius)
    result.update(
        ticks=len(rows[0]),
        capture=info,
        fixture=fixture,
        radius=radius,
        executable=ma['exe_sha256'],
        invalid_intervals=intervals(result['invalid']),
    )
    result['status'] = 'review' if result['events'] else 'incomplete' if result['invalid'] else 'screened'
    out.mkdir(parents=True, exist_ok=False)
    evidence(out, result, images, radius)
    (out / 'report.json').write_text(json.dumps(result, indent=2, allow_nan=False), encoding='utf-8')
    print(
        result['status'],
        len(result['matched']),
        'matched,',
        len(result['invalid']),
        'invalid,',
        len(result['events']),
        'flagged',
    )
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('left', type=Path)
    parser.add_argument('right', type=Path, nargs='?')
    parser.add_argument('out', type=Path)
    parser.add_argument('--radius', type=int, choices=range(20, 141), metavar='PIXELS')
    args = parser.parse_args()
    if args.right is None:
        meta, fixture, rows = telemetry(args.left)
        _, info = capture(args.left, meta, rows)
        with args.out.open('x', encoding='utf-8') as output:
            json.dump(info, output, indent=2, allow_nan=False)
        print(fixture['scene'], len(info['missing']), 'missing ticks')
        sys.exit(3 if info['missing'] else 0)
    report = analyze(args.left, args.right, args.out, args.radius)
    sys.exit({'review': 2, 'incomplete': 3, 'screened': 0}[report['status']])

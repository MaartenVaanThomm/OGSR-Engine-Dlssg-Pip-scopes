"""Build a candidate ledger from the engine's merged configuration and check a replay."""
import argparse
import csv
import hashlib
import io
import json
import math
import re
from pathlib import Path


def manifest(rows):
    sections = {}
    issues = []
    for row in rows:
        key = row['section']
        if not key or key in sections:
            raise ValueError(f'Empty or duplicate section {key!r}')
        sections[key] = row
    detachable = {k for k, v in sections.items() if v['class'].strip() in ('W_SCOPE', 'WP_SCOPE')}
    referenced = set()
    pairs = []
    for host, row in sorted(sections.items()):
        status = row['scope_status']
        if status not in ('1', '2'):
            if status not in ('', '0') or row['scope_name'] or row['scope_names']:
                issues.append(['unexpected_status', host, status])
            continue
        if not row['class']:
            issues.append(['unclassified_host', host])
        mappings = dict(item.split('=', 1) for item in row['respawns'].split(',') if item)
        names = [host] if status == '1' else [row['scope_name'], *row['scope_names'].split(',')]
        if status == '2' and not row['scope_name']:
            issues.append(['missing_default', host])
        seen = set()
        for name in names:
            name = name.strip()
            if not name:
                continue
            if name in seen:
                issues.append(['duplicate_reference', host, name])
                continue
            seen.add(name)
            if status == '2':
                referenced.add(name)
                if name not in detachable:
                    issues.append(['missing_section' if name not in sections else 'unexpected_class', host, name])
            target = mappings.get(name, host)
            effective = sections.get(target, {})
            if not effective:
                issues.append(['missing_replacement', host, target])
            rendered = target if effective.get('scope_status') == '1' else effective.get('scope_name')
            if rendered != name:
                issues.append(['verify_identity', host, name, target, rendered])
            pairs.append(dict(host=host, scope=name, built_in=status == '1', runtime_host=target,
                              has_respawn=name in mappings,
                              runtime_scope=rendered, enabled_hint=sections.get(rendered, {}).get('3dss_enabled'),
                              zoom_hint=sections.get(rendered, {}).get('scope_dynamic_zoom')))
        for name in sorted(mappings.keys() - seen):
            issues.append(['unlisted_replacement', host, name])
    for name in sorted(detachable - referenced):
        issues.append(['unreferenced', name])
    if not pairs:
        raise ValueError('No scope candidates found')
    return dict(detachable=sorted(detachable), pairs=pairs, issues=issues)


def requested_fixture(folder, data, meta):
    path = folder / 'scenario.imr'
    if not path.exists():
        return None
    raw = path.read_bytes()
    lines = raw.decode('utf-8-sig').splitlines()
    directives = [line.split()[2:] for line in lines if line.strip().startswith('cmd scope_fixture ')]
    if not directives:
        return None
    if hashlib.sha256(raw).hexdigest() != meta['scenario_sha256'].lower() or meta['exit_reason'] != 'done':
        raise ValueError('Scenario changed or incomplete replay')
    (source, scope, host, level, x, y, z, yaw, pitch, weather, seconds), = directives
    tag, kind, scene, condition, render = lines[0].split()
    if (tag, kind) != ('#', 'fixture') or condition not in ('dry', 'rain') or render not in ('pip', 'control'):
        raise ValueError('Invalid fixture expectations')
    pair, = [p for p in data['pairs'] if (p['host'], p['scope']) == (source, scope)]
    if (pair['runtime_host'], pair['runtime_scope']) != (host, scope):
        raise ValueError('Unexpected replacement mapping')
    log = (folder/'game.log').read_text(encoding='utf-8', errors='replace')
    spawned, = re.findall(r'scope_fixture: spawned (\S+) (\d+) (\S+) (\d+)', log)
    equipped, = re.findall(r'scope_fixture: equipped (\S+) (\d+)', log)
    if ((spawned[0], spawned[2], equipped[0]) != (source, scope, host)
            or (source == scope) != (spawned[1] == spawned[3])
            or (source != host and spawned[1] == equipped[1])
            or (not pair.get('has_respawn', source != host) and spawned[1] != equipped[1])
            or (source != scope and spawned[3] == equipped[1])):
        raise ValueError('Spawn or equip identity mismatch')
    return dict(source=source, scope=scope, host=host, level=level, pose=list(map(float, (x,y,z,yaw,pitch))),
                scene=scene, weather=weather, seconds=float(seconds), condition=condition, render=render,
                active_id=equipped[1], respawned=spawned[1] != equipped[1])


def verify_frame(m, b, pose, expected, moving=False):
    for key, value in [('host_id', expected['host']), ('scope_id', expected['scope']), ('level', expected['level']),
                       ('weather', expected['weather']), ('active_id', expected['active_id']), ('god_mode', '1'),
                       ('zoomed', '1')]:
        if m[key] != value:
            raise ValueError(f'Incorrect {key}: {m[key]} vs {value}')
    target = expected['pose']
    if not moving and not (math.dist(target[:3], pose[:3]) <= 0.15 and math.dist(target[3:], pose[3:]) <= 0.0001):
        raise ValueError(f'Teleport mismatch: {pose} vs {target}')
    rain = float(m['rain_density'])
    if (float(m['env_seconds']) != expected['seconds'] or not 0 <= rain <= 1
            or (rain < 0.5 if expected['condition'] == 'rain' else rain > 0.001)):
        raise ValueError(f"Incorrect environment: {m['env_seconds']}s rain={rain}")
    pip = '1' if expected['render'] == 'pip' else '0'
    if ((not moving and b['seg_name'] != 'still') or b['snap_ok'] != '1' or b['pip'] != '1'
            or (m['pip'], b['pip_ran'], b['aimed']) != (pip, pip, pip) or float(m['zoom']) != 1):
        raise ValueError(f"Unexpected render path at {m['frame']}, expected {expected['render']}")


def observe(motion, bench, mode, candidates, expected=None):
    mask = {'Off': '0000000', 'On': '1111111', 'Keep': None}[mode]
    observed = set()
    first = last = None
    still_fov = None
    max_drift = 0.0
    passes = counted = 0
    control = expected and expected['render'] == 'control'
    rain = []
    last_sample = False
    play = 0
    for i, (m, b) in enumerate(zip(motion, bench, strict=True)):
        if expected:
            if last_sample:
                raise ValueError('Rows after last sample')
            last_sample = b['last_sample'] == '1'
            if b['flash'] == '1':
                if play or b['counted'] != '0' or last_sample:
                    raise ValueError('Unexpected fixture flash')
            else:
                marker = {250: 'seg:still', 350: 'seg_end'}.get(play, '')
                if (b['play_frame'] != str(play) or b['marker'] != marker
                        or b['counted'] != str(int(250 <= play < 350)) or last_sample != (play == 450)):
                    raise ValueError(f'Unexpected fixture window at {i}')
                play += 1
        if m['frame'] != str(i) or b['replay_frame'] != str(i):
            raise ValueError(f'Frame alignment failed at {i}')
        if len(m['opt_mask']) != 7 or set(m['opt_mask']) - {'0','1'} or (mask and m['opt_mask'] != mask):
            raise ValueError(f'Optimization settings changed at frame {i}')
        if b['counted'] != '1':
            continue
        pose = [float(m[k]) for k in ('actor_x','actor_y','actor_z','cam_yaw','cam_pitch')]
        if not all(map(math.isfinite, pose)) or not m['level'] or not m['host_id'] or not m['scope_id']:
            raise ValueError(f'Missing fixture state at frame {i}')
        counted += 1
        if expected:
            verify_frame(m, b, pose, expected)
            rain.append(float(m['rain_density']))
        first = first or pose
        last = pose
        if b.get('seg_name') == 'still':
            fov = 0.0 if control else float(m['pip_fov'])
            if not math.isfinite(fov) or (not control and fov <= 0) or (still_fov is not None and fov != still_fov):
                raise ValueError(f'Invalid stationary FOV at frame {i}')
            still_fov = fov
            max_drift = max(max_drift, math.dist(first[:3], pose[:3]))
            if max_drift > 0.001 or pose[3:] != first[3:]:
                raise ValueError(f'Stationary pose changed at frame {i}')
            if not control and (b['aimed'] != '1' or b['pip'] != '1'):
                raise ValueError(f'Missing stationary PiP at frame {i}')
        observed.add(tuple(m[k] for k in ('host_id','scope_id','level','weather','god_mode','dynamic_zoom','opt_mask')))
        if b['aimed'] == '1' and b['pip'] == '1':
            if b['pip_ran'] != '1' or b['snap_ok'] != '1':
                raise ValueError(f'Invalid PiP pass at frame {i}')
            passes += 1
    if expected and (not last_sample or counted != 100):
        raise ValueError(f'Incomplete fixture: {counted} counted frames')
    if len(observed) != 1 or (not control and not passes):
        raise ValueError(f'Expected one stable PiP fixture, got {observed} and {passes} passes')
    host, scope, level, weather, god, dynamic, actual = observed.pop()
    matching = [p for p in candidates if (p['runtime_host'], p['runtime_scope']) == (host, scope)]
    if not matching:
        raise ValueError(f'Unlisted runtime identity {host}/{scope}')
    return dict(host=host, scope=scope, level=level, weather=weather, god_mode=god, dynamic_zoom=dynamic,
                requested=expected, counted=counted, rain_range=[min(rain), max(rain)] if rain else None,
                opt_mask=actual, first_pose=first, last_pose=last, aimed_passes=passes,
                still_fov=still_fov, max_position_drift=max_drift if still_fov is not None else None,
                possible_sources=[[p['host'], p['scope']] for p in matching])


def generate(folder):
    inventory = folder/'resolved.inventory'
    raw = inventory.read_bytes()
    try:
        text = raw.decode('utf-8-sig')
    except UnicodeDecodeError:
        text = raw.decode('cp1251')
    data = manifest(csv.DictReader(io.StringIO(text, newline='')))
    data['inventory_sha256'] = hashlib.sha256(raw).hexdigest()
    (folder/'inventory.json').write_text(json.dumps(data, indent=2), encoding='utf-8')
    meta = json.loads((folder/'meta.json').read_text(encoding='utf-8-sig'))
    bench, = folder.glob('*.bench.csv')
    motion = bench.with_name(bench.name.removesuffix('.bench.csv') + '.csv')
    with motion.open(encoding='utf-8-sig', newline='') as m, bench.open(encoding='utf-8-sig', newline='') as b:
        result = observe(csv.DictReader(m), csv.DictReader(b), meta['optimization_mode'], data['pairs'],
                         requested_fixture(folder, data, meta))
    (folder/'fixture.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(f"{len(data['pairs'])} candidate pairs, {len(data['issues'])} inventory findings, "
          f"observed {result['host']}/{result['scope']} on {result['level']}")
    return result


def check_pair(left, right):
    def read(folder, file):
        return json.loads((folder/file).read_text(encoding='utf-8'))
    if read(left, 'inventory.json') != read(right, 'inventory.json'):
        raise ValueError('Different resolved inventory exports')
    a, b = [read(folder, 'fixture.json') for folder in (left, right)]
    if a.get('still_fov') is not None or b.get('still_fov') is not None:
        x, y = a['first_pose'], b['first_pose']
        if math.dist(x[:3], y[:3]) > 0.001 or x[3:] != y[3:] or a['still_fov'] != b['still_fov']:
            raise ValueError('Stationary pose or FOV mismatch')
    def setup(result):
        return {k:v for k,v in (result.get('requested') or {}).items() if k != 'active_id'}
    if setup(a) != setup(b):
        raise ValueError('Different requested fixtures')
    for key in ('host', 'scope', 'level', 'weather', 'god_mode', 'dynamic_zoom'):
        if a[key] != b[key]:
            raise ValueError(f'Fixture mismatch for {key}: {a[key]} vs {b[key]}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--compare', type=Path)
    args = parser.parse_args()
    if args.compare:
        check_pair(args.folder, args.compare)
    else:
        generate(args.folder)

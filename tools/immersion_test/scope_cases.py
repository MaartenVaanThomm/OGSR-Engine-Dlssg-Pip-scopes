"""Generate one isolated GA setup per case from a live resolved inventory."""
import argparse
import json
from pathlib import Path
import re

CALIBRATION = (-148.38588, -16.8867054, -145.801117, -1.73599553, 0.228997067)
SCENES = {
    'calibration': (CALIBRATION, 'default_swtc_etalon', 43200, 'dry'),
    # l01_escape survey vertices 32538, 32560 and 167222. See GA_SCOPE_CANDIDATES.md.
    'interior': ((-221.2, -20.0281, -158.2, 0, 0), 'default_swtc_etalon', 43200, 'dry'),
    'village': ((-221.2, -19.8499, -140, -1.57079633, 0), 'default_swtc_etalon', 43200, 'dry'),
    'shade': ((-221.2, -19.8499, -140, -1.57079633, 0), 'default_swtc_etalon', 32400, 'dry'),
    'vista': ((-93.8, -3.9243, -105.7, 0, 0), 'default_swtc_etalon', 43200, 'dry'),
    'rain': (CALIBRATION, 'default_swtc_etalon', 54450, 'rain'),
    'night': (CALIBRATION, 'default_swtc_etalon', 3600, 'dry'),
}


def representatives(data):
    groups = {}
    for pair in data['pairs']:
        if pair['scope'] == pair['runtime_scope']:
            groups.setdefault(pair['scope'], []).append(pair)
    def rank(p):
        host = p['host']
        return (host != 'wpn_ak74', not host.startswith('wpn_'), host != p['runtime_host'], len(host), host)
    return [min(group, key=rank) for _, group in sorted(groups.items())]


def scenario(pair, scene, *, location=None):
    pose, weather, seconds, condition = SCENES[scene] if location is None else location
    host, scope, target = (pair[key] for key in ('host', 'scope', 'runtime_host'))
    if not all(re.fullmatch(r'[A-Za-z0-9_]+', name) for name in (host, scope, target)):
        raise ValueError('Unsafe section name')
    path = 'pip' if pair['enabled_hint'] in ('true', '1', 'on') else 'control'
    return f"""# fixture {scene} {condition} {path}
fixed_dt 0.01
settle 3500
cmd pip_bench replay
cmd scope_fixture {host} {scope} {target} l01_escape {' '.join(map(str, pose))} {weather} {seconds}
action wpn_zoom down
wait 2500
marker seg:still
wait 1000
marker seg_end
action wpn_zoom up
wait 1000
quit
"""


def generate(data, output, exhaustive=False):
    selected = data['pairs'] if exhaustive else representatives(data)
    cases = {}
    for pair in selected:
        key = pair['scope'] + '__' + pair['host']
        cases[key] = scenario(pair, 'calibration')
    control = next(p for p in data['pairs'] if p['host'] == 'wpn_ak74' and p['scope'] == 'wpn_addon_scope_pso')
    for scene in SCENES.keys() - {'calibration'}:
        cases['scene_' + scene] = scenario(control, scene)
    missing = sorted(set(data['detachable']) - {p['scope'] for p in selected})
    output.mkdir(parents=True, exist_ok=False)
    for name, script in sorted(cases.items()):
        (output / (name + '.imr')).write_text(script, encoding='ascii')
    ledger = dict(inventory_sha256=data['inventory_sha256'], cases=sorted(cases), unpaired=missing)
    (output/'plan.json').write_text(json.dumps(ledger, indent=2), encoding='utf-8')
    print(f'{len(cases)} cases, no configured host for {missing}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--all-pairs', action='store_true')
    args = parser.parse_args()
    generate(json.loads(args.inventory.read_text(encoding='utf-8')), args.output, args.all_pairs)

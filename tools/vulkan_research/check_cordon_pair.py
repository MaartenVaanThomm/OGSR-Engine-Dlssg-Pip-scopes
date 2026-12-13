"""Check one R4 Cordon control pair in private run-<tag> directories.

Author: GPT-6.3 Astra (Codex). CPU only. See docs/renderer/vulkan/N0.md.
Image validation is a separate step. Keep the output directory private.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'tools/renderer_research'
EVIDENCE = ROOT / 'docs/renderer/vulkan'


def unique(directory, pattern):
    (path,) = directory.glob(pattern)
    return path


def digest(data):
    canonical = json.dumps(data, sort_keys=True, separators=(',', ':'))
    return hashlib.sha256(canonical.encode()).hexdigest()


def restrict_exceptions(logs, dynamic, contract):
    """The added bounds may only affect known attached visuals at measured slots."""
    inherited = json.loads((EVIDENCE / 'n0-matrix.json').read_bytes())
    extra = set(contract['limits']) - set(inherited)
    for path in logs:
        observed = {}
        for line in path.read_text(encoding='utf-8').splitlines():
            if 'DYNINV ' not in line:
                continue
            row = line.split('DYNINV ', 1)[1].split()
            if row[0] not in ('draw', 'cast'):
                continue
            if row[0] == 'draw':
                row.insert(2, '0')  # canonical cascade for a non-shadow record
            key = '/'.join(row[:4])
            if key in contract['exceptions']:
                observed[key] = [int(row[13]), row[11]]  # object, model fingerprint
        if observed != contract['exceptions']:
            raise ValueError('animated model or slot changed')
    for kind in ('draw', 'cast'):
        a, b = [dynamic[side]['matrices'][kind] for side in ('first', 'second')]
        for x, y in zip(a, b, strict=True):
            if str(x['object']) not in extra or x == y:
                continue
            key = f"{kind}/{x['view']}/{x['cascade']}/{x['ordinal']}"
            if key not in contract['exceptions'] or contract['exceptions'][key][0] != x['object']:
                raise ValueError(f'non-exempt transform or LOD changed at {key}')


def validate(left, right, preview, output):
    output.mkdir(parents=True, exist_ok=False)
    flags = ['--main-only'] if preview else []
    frames = ['--frames', '80,250,251,800,1775']
    logs = [unique(d, 'xray*.log') for d in (left, right)]
    routes = [unique(d, '*.route.csv') for d in (left, right)]
    if left.samefile(right) or logs[0].samefile(logs[1]) or routes[0].samefile(routes[1]):
        raise ValueError('two independent launches required')

    def check(name, tool, *args):
        path = output / (name + '.json')
        with path.open('wb') as stream:
            subprocess.run([sys.executable, '-B', BASE / (tool + '.py'), *args],
                           stdout=stream, check=True)
        return json.loads(path.read_bytes())

    route = BASE / 'route'
    profile = 'cordon-vulkan-n0-preview.json' if preview else 'cordon.json'
    report = output / 'route.json'
    subprocess.run([sys.executable, '-B', route / 'route_validator.py', *routes,
                    '--profile', route / 'profiles' / profile,
                    '--portal', route / 'portals/l01_escape_portal39.json',
                    '--tolerances', route / 'profiles/cordon-zero.json', '--out', report],
                   check=True)
    data = routes[0].read_bytes()
    if data != routes[1].read_bytes():
        raise ValueError('different route bytes')
    print('Route SHA-256', hashlib.sha256(data).hexdigest())
    identities = {}
    for name, options in [('issue', ['--mode', 'ordered']), ('snapshot', [])]:
        a, b = [check(f'{i}-{name}', 'overlap/' + name, log, *options, *flags)
                for i, log in enumerate(logs)]
        if a != b:
            raise ValueError(f'{name} records differ')
        identities['ordered_issue_sha256' if name == 'issue' else 'snapshot_sha256'] = digest(a)
    level = check('level', 'level_inventory/level_inventory', logs[0], '--pair', logs[1], *flags)
    passes = check('passes', 'pass_inventory/pass_inventory', *logs, *frames)
    batches = check('batches', 'batch_inventory/batch_inventory', *logs, *frames,
          '--sorted-tolerances', EVIDENCE / 'n0-sorted.json')
    filename = 'n0-p-animated.json' if preview else 'n0-f-animated.json'
    contract = json.loads((EVIDENCE / filename).read_bytes())
    limits = output / 'owner-limits.json'
    limits.write_text(json.dumps(contract['limits']), encoding='utf-8')
    dynamic = check('dynamic', 'dynamic_inventory/dynamic_inventory', *logs, *flags,
                    '--require-matrices', '--object-tolerances', limits)
    restrict_exceptions(logs, dynamic, contract)
    identities.update(
        level_sha256=digest(level['first']),
        dynamic_draw=dynamic['first']['draw']['identity_sha256'],
        dynamic_cast=dynamic['first']['cast']['identity_sha256'],
        pass_layout_sha256=digest([
            [f['play'], f['layout_digest'], {k: v['digest'] for k, v in f['contexts'].items()}]
            for f in passes['first']['frames']]),
        batch_sha256=digest([[f['play'], f['tree_sequences'], f['sort_sequences']]
                             for f in batches['first']['frames']]))
    pairs = json.loads((EVIDENCE / 'n0-routes.json').read_bytes())['pairs']
    names = ('pa-pb', 'pi-pj') if preview else ('fa-fb', 'fc-fd')
    if not any(identities == pairs[k]['identities'] and
               hashlib.sha256(data).hexdigest() == pairs[k]['runs'][0]['route_sha256']
               for k in names):
        raise ValueError('pair does not reproduce the frozen route and ordered identities')
    print('Matched frozen route, geometry, recording order and layouts')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('left', type=Path)
    parser.add_argument('right', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--preview', action='store_true')
    args = parser.parse_args()
    try:
        validate(args.left, args.right, args.preview, args.output)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f'pair rejected: {error}')

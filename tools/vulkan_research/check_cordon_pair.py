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
    for name, options in [('issue', ['--mode', 'ordered']), ('snapshot', [])]:
        a, b = [check(f'{i}-{name}', 'overlap/' + name, log, *options, *flags)
                for i, log in enumerate(logs)]
        if a != b:
            raise ValueError(f'{name} records differ')
    check('level', 'level_inventory/level_inventory', logs[0], '--pair', logs[1], *flags)
    check('passes', 'pass_inventory/pass_inventory', *logs, *frames)
    check('batches', 'batch_inventory/batch_inventory', *logs, *frames,
          '--sorted-tolerances', EVIDENCE / 'n0-sorted.json')
    check('dynamic', 'dynamic_inventory/dynamic_inventory', *logs, *flags,
          '--require-matrices', '--object-tolerances', EVIDENCE / 'n0-matrix.json')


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

"""Revalidate a Phase 5 fixture plan from one or more archived batches."""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scope_inventory


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def audit(plan_dir, batches):
    plan = read(plan_dir/'plan.json')
    results = {}
    failures = {}
    fingerprint = None
    for name in plan['cases']:
        if not name or Path(name).name != name or name in ('.', '..'):
            raise ValueError(f'Invalid case ID {name!r}')
        matches = [root/name for root in batches if (root/name).is_dir()]
        if len(matches) != 1:
            failures[name] = 'missing' if not matches else 'ambiguous archives'
            continue
        folder, = matches
        try:
            meta = read(folder/'meta.json')
            key = (meta['exe_sha256'], meta['save_sha256'], meta['profile_sha256'], meta['optimization_mode'])
            if fingerprint and key != fingerprint:
                raise ValueError('Different build, save, profile or mode')
            if meta['install_warnings'] or meta['exit_reason'] != 'done' or not meta['timing_only']:
                raise ValueError('Unclean launch')
            if (folder/'scenario.imr').read_bytes() != (plan_dir/(name+'.imr')).read_bytes():
                raise ValueError('Different scenario')
            digest = hashlib.sha256((folder/'resolved.inventory').read_bytes()).hexdigest()
            if digest != plan['inventory_sha256']:
                raise ValueError('Different inventory')
            result = scope_inventory.generate(folder)
            if not result['requested']:
                raise ValueError('No setup evidence')
            fingerprint = key
            results[name] = result
        except (OSError, KeyError, ValueError) as error:
            failures[name] = str(error)
    return dict(fingerprint=fingerprint, inventory_sha256=plan['inventory_sha256'], unpaired=plan['unpaired'],
                verified=results, failures=failures)


def compare_scenes(batches, repeat, report):
    """Check each environment with the same GA continuity fixture on the other install."""
    paired = {}
    for name, result in report['verified'].items():
        setup = result['requested']
        if (setup['source'], setup['scope']) != ('wpn_ak74', 'wpn_addon_scope_pso'):
            continue
        left, = [root/name for root in batches if (root/name).is_dir()]
        right = repeat/name
        try:
            a = read(left/'meta.json')
            b = read(right/'meta.json')
            if (a['optimization_mode'], b['optimization_mode']) != ('Off', 'On'):
                raise ValueError('Expected Off then On')
            if any(a[k] != b[k] for k in ('exe_sha256', 'save_sha256', 'scenario_sha256')):
                raise ValueError('Build, save or replay mismatch')
            if b['install_warnings'] or not b['timing_only']:
                raise ValueError('Unclean repeat')
            off = (left/'staged.ltx').read_bytes()
            on = (right/'staged.ltx').read_bytes()
            normalized, switches = re.subn(rb'(?m)^(r_3dss_pip_opt_\w+ )1(?=\r?$)', rb'\g<1>0', on)
            if switches != 7 or normalized != off:
                raise ValueError('Staged profiles differ outside the seven settings')
            other = scope_inventory.generate(right)
            scope_inventory.check_pair(left, right)
            if result['rain_range'] != other['rain_range']:
                raise ValueError('Different measured rain')
            paired[setup['scene']] = dict(position_delta=math.dist(result['first_pose'][:3], other['first_pose'][:3]),
                                          repeat=other)
        except (OSError, KeyError, ValueError) as error:
            report['failures']['repeat/' + name] = str(error)
    report['scene_pairs'] = paired


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan_dir', type=Path)
    parser.add_argument('batches', type=Path, nargs='+')
    parser.add_argument('--repeat', type=Path, help='On-mode scene batch to pair with Off-mode plan')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    report = audit(args.plan_dir, args.batches)
    if args.repeat:
        compare_scenes(args.batches, args.repeat, report)
    args.out.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(f"{len(report['verified'])} verified, unpaired {report['unpaired']}, failures {report['failures']}")
    sys.exit(int(bool(report['failures'])))

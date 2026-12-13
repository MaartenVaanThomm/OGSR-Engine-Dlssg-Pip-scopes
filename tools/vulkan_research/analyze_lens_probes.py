"""Compare diagnostic RGBA16F outputs to one another, never to blended game colour."""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np
from analyze_linked import load, WIDTH, HEIGHT, compare_pair
from opaque_ledger import digest
from verify_proof import require, HERE
from terrain_ledger import DEVICE


def report(path, name, cache, manifest):
    profile = json.loads((HERE / 'linked_proof.json').read_text())[cache]
    issue = profile['issue']
    lens = json.loads((HERE / 'linked_bindings.json').read_text())['lens']
    common = [issue['archive_sha256'], issue['source_sha256'], *(lens[k]['sha256'] for k in ('vs', 'gs', 'ps'))]
    row = [cache, name]
    for api, ext in [('d3d', 'dxbc'), ('vk', 'spv')]:
        inputs = json.loads((path / f'{api}.json').read_text())
        hashes = [i['Hash'].lower() for i in inputs]
        expected = common.copy()
        if name != 'original':
            probe = manifest['probes'][name]
            require(not probe['issues'], 'probe interface mismatch')
            expected.append(probe['ps_' + ext])
        require(sorted(hashes[:-1]) == sorted(expected), f'{path} {api} inputs')
        log = (path / f'{api}.log').read_text()
        require('diagnostic only' in log.lower() and 'validation:' not in log and
                (api != 'vk' or DEVICE in log), f'{path} {api} log')
        row += [hashes[-1], digest(path / f'lens.{api}')]
    require(digest(path / 'lens.initial') == profile['lens']['hashes'][-2].split()[-1], 'wrong initial')
    initial, left, right = [load(path / ('lens.' + k), WIDTH, HEIGHT) for k in ('initial', 'd3d', 'vk')]
    pair = compare_pair('d3d', left, 'vk', right, initial)
    changes = [(x != initial).any(axis=2) for x in (left, right)]
    require(all(x.any() for x in changes), 'empty output')
    if name == 'white':
        for output, changed in zip((left, right), changes):
            require(np.all(output[changed] == 0x3c00), 'coverage shader returned a nonwhite pixel')
    both = changes[0] & changes[1]
    error = np.abs(left[both].view('<f2').astype('f4') - right[both].view('<f2').astype('f4'))
    return row + [*(int(c.sum()) for c in changes), pair['coverage']['a_only'], pair['coverage']['b_only'],
                  pair['mismatched_pixels'], pair['mismatched_bytes'], float(error.max(initial=0))]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('names', nargs='+')
    parser.add_argument('--cache', choices=['cold','warm'], default='cold')
    parser.add_argument('--suffix', default='a')
    args = parser.parse_args()
    manifest = json.loads((args.root / 'lens-probes/manifest.json').read_text())
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow('cache probe d3d_exe d3d_image vk_exe vk_image d3d_changed vk_changed d3d_only vk_only pixels bytes max_abs_shared'.split())
    for name in args.names:
        writer.writerow(report(args.root / f'lens-{name}-{args.suffix}', name, args.cache, manifest))

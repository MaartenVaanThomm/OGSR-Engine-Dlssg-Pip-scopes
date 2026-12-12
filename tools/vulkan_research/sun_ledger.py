"""Audit stationary sun0 replays. Preserve the failing unmodified DXC control."""
import csv
import json
from pathlib import Path
import re
import sys

import numpy as np
from opaque_ledger import digest
from terrain_ledger import DEVICE
from verify_proof import require

FUSED = '1a29754cd85c3392bc3f4f77c0ffe626bbf2c76eebc846cce873afa8acc7736c'


def rows(root):
    pin = json.loads(Path(__file__).with_name('sun_proof.json').read_text())
    builds = {}
    for cache in ('cold', 'warm'):
        for view in ('pip', 'main'):
            record = pin[cache][view]
            before, after = [line.split()[-1] for line in record['hashes'][-2:]]
            for engine, folder in [('d3d', 'sun11-b'), ('vk', 'sun-vk-a'), ('fused', 'sun-fused-a')]:
                for mode in ('normal', 'skip'):
                    case = f'{cache}-{view}-{mode}'
                    path = root / folder / case
                    log = (path / 'log').read_text().splitlines()
                    hashes = [i['Hash'].lower() for i in json.loads((path / 'inputs.json').read_text())]
                    exe = hashes.pop(0)
                    api = '11' if engine == 'd3d' else 'vk'
                    require(builds.setdefault(api, exe) == exe, 'binary drift')
                    expected = [record['archive']]
                    if engine == 'd3d':
                        match = re.fullmatch(r'depth: changed pixels (\d+), mismatched bytes (\d+)', log[0])
                        changed, mismatch = map(int, match.groups())
                        require(log[1:] == (['replay failed: no output pixels changed'] if mode == 'skip' else []), case)
                        require(bool(changed) == (mode == 'normal') and bool(mismatch) == (mode == 'skip'), case)
                        actual = ''
                    else:
                        expected += [FUSED if engine == 'fused' else pin['modules']['vs']['sha256'], pin['modules']['ps']['sha256']]
                        require(DEVICE in log and len(log) == 3, case)
                        files = [path / f'4.{suffix}' for suffix in ('initial', 'ref', 'vk')]
                        first, last, actual = map(digest, files)
                        require((first, last) == (before, after) and first != last, case)
                        init, ref, out = [np.fromfile(f, dtype='<u4').reshape(2048, 2048) for f in files]
                        changed = int((out != init).sum())
                        mismatch = int((out.view('u1') != ref.view('u1')).sum())
                        different = int((out != ref).sum())
                        outside = int(((out != ref) & (ref == init)).sum())
                        require(f'output 4 changed {changed} differing pixels {different} mismatched bytes {mismatch} on unchanged pixels {outside}' in log, case)
                        require((actual == first) == (mode == 'skip'), case)
                        exact = engine == 'fused' and mode == 'normal'
                        require((actual == last) == exact, case)
                        require(('PASS: exact sun replay' if exact else 'FAIL: pixel comparison failed') in log, case)
                    require(hashes == expected, case)
                    yield [cache, view, engine, mode, changed, mismatch, actual, digest(path / 'log'), exe]


if __name__ == '__main__':
    data = list(rows(Path(sys.argv[1])))
    with Path(sys.argv[2]).open('w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow('cache view engine mode changed mismatched_bytes actual_sha256 log_sha256 exe_sha256'.split())
        writer.writerows(data)

"""Audit the Phase 3.2 linked experiments. Reports differences, never grants parity."""
import csv
import json
from pathlib import Path
import sys

import numpy as np
from analyze_linked import STAGES, WIDTH, HEIGHT, load
from opaque_ledger import digest
from terrain_ledger import DEVICE

HERE = Path(__file__).parent
FUSED = 'c9037749a0b19c5344add6b6a1998ce8e34223d62f31e41ad8f078659bb07054'


def rows(root):
    pins = json.loads((HERE / 'linked_proof.json').read_text())
    bindings = json.loads((HERE / 'linked_bindings.json').read_text())
    builds = {}
    for cache in ('cold', 'warm'):
        pin = pins[cache]
        issue = pin['issue']
        baseline = {}
        for case in ('normal', 'skip', 'poison', 'unclip', 'fma', 'archived', 'bias'):
            version = 3 if case in ('archived', 'bias') else 2
            folder = root / f'vk-linked-{cache}-{case}-{version}'
            inputs = json.loads((folder / 'inputs.json').read_text())
            hashes = [item['Hash'].lower() for item in inputs]
            exe = hashes.pop()
            expected = [issue['archive_sha256'], issue['source_sha256']]
            for stage in STAGES:
                for key, record in bindings[stage].items():
                    expected.append(FUSED if (case, stage, key) == ('fma', 'lens', 'vs') else record['sha256'])
            if sorted(hashes) != sorted(expected) or builds.setdefault(version, exe) != exe:
                raise ValueError(f'input drift {folder}')
            log = folder / 'log'
            text = log.read_text()
            if DEVICE not in text.splitlines() or 'validation:' in text or 'FAIL: linked comparison failed' not in text:
                raise ValueError(f'inspect run {folder}')
            for stage in STAGES:
                paths = [folder / f'{stage}.{suffix}' for suffix in ('initial', 'ref', 'vk')]
                initial, ref, actual = [load(p, WIDTH, HEIGHT) for p in paths]
                before, after, result = map(digest, paths)
                if [before, after] != [s.split()[-1] for s in pin[stage]['hashes'][-2:]]:
                    raise ValueError(f'wrong attachments {folder}')
                changed = np.any(initial != actual, axis=2)
                outside = 0
                if stage == 'producer':
                    outside = int(changed.sum() - changed[388:1055, 896:1658].sum())
                count = int(np.count_nonzero(actual.view('u1') != ref.view('u1')))
                line = f'{stage} changed {changed.sum()} mismatched bytes {count} outside scissor {outside}'
                if text.splitlines().count(line) != 1 or bool(outside) != (case == 'unclip' and stage == 'producer'):
                    raise ValueError(f'bad transcript {folder} {line}')
                base = baseline.setdefault(stage, result)
                if stage == 'producer' and (result == base) == (case == 'unclip'):
                    raise ValueError(f'producer control {folder}')
                if stage == 'lens':
                    if case == 'skip' and result != before:
                        raise ValueError('skip wrote lens')
                    if case == 'poison' and result in (before, base):
                        raise ValueError('poison failed to affect a rendered lens')
                yield [cache, case, stage, int(changed.sum()), outside, int(np.any(actual != ref, axis=2).sum()),
                       count, result, digest(log), exe]


if __name__ == '__main__':
    data = list(rows(Path(sys.argv[1])))
    with Path(sys.argv[2]).open('w', newline='', encoding='utf-8') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow('capture case stage changed outside_scissor differing_pixels differing_bytes actual_sha256 log_sha256 exe_sha256'.split())
        writer.writerows(data)

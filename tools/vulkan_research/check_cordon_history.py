"""Validate R4 control history continuity in an accepted full attachment report.

Author: GPT-6.3 Astra (Codex). This checks main history only.
"""
import json
from pathlib import Path
import re
import sys


def verify(report):
    if (report['mode'] != 'full_gate_by_caller_tolerances' or
            report['status'] != 'gate_passed' or report['failures'] or
            report['warnings'] or report['jitter_phase_differs']):
        raise ValueError('need a clean full gate at the same jitter phase')
    targets = {row['target']: row['sha256'] for row in report['targets']}
    if len(targets) != 78 or len(report['targets']) != 78:
        raise ValueError('expected 78 unique full-profile targets')
    absent = report['not_applicable']
    expected = {f'f{frame}/pip/gbuffer/velocity' for frame in (250, 251)}
    if (len(absent) != 2 or {row['target'] for row in absent} != expected or
            any(row['reason'] != 'velocity_unbound_pip' or not row['confirmed_in_both']
                for row in absent)):
        raise ValueError('unexpected PiP exclusions')
    for key, values in targets.items():
        if set(values) != {'a', 'b'} or not all(
                re.fullmatch('[0-9a-f]{64}', word) for word in values.values()):
            raise ValueError(f'invalid SHA-256 pair at {key}')
    for frame in (80, 250, 251, 800, 1775):
        base = f'f{frame}/main/post_aa/'
        if targets[base + 'aa_output'] != targets[base + 'taa_history_out']:
            raise ValueError(f'main AA and saved history disagree at {frame}')
    if targets['f250/main/post_aa/taa_history_out'] != targets['f251/main/pre_aa/taa_history_in']:
        raise ValueError('main history discontinuity from 250 to 251')


if __name__ == '__main__':
    try:
        verify(json.loads(Path(sys.argv[1]).read_bytes()))
    except (OSError, KeyError, TypeError, IndexError, ValueError) as error:
        sys.exit(f'history rejected: {error}')
    print('Main history matched both runs at five frames and across 250 to 251')

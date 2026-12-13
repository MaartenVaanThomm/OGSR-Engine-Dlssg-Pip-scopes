"""Verify GPU-generated argument diagnostics in addition to the depth controls."""
import json
from pathlib import Path
import sys
import coverage_range


def verify_commands(text, draws, skip):
    if not draws:
        raise ValueError('empty draw sequence')
    expected = [f"indirect draws={len(draws)} frame={draws[0]['frame']}"]
    for row, draw in enumerate(draws):
        args = draw['issue_args']
        visible = int(not skip or row != len(draws)-1)
        expected.append(f"indirect row={row} ordinal={draw['ordinal']} leaf={draw['object']} "
                        f"visible={visible} index_count={visible*args['count']} "
                        f"start={args['start']} base={args['base']}")
    if [line for line in text.splitlines() if line.startswith('indirect ')] != expected:
        raise ValueError('indirect arguments or counts do not match the issue ledger')


def verify(prefix):
    report = coverage_range.verify(prefix)
    draws = json.loads(Path(f'{prefix}.json').read_text())['draws']
    verify_commands(Path(f'{prefix}.det12.txt').read_text(), draws, False)
    for count in range(1, len(draws)+1):
        verify_commands(Path(f'{prefix}.skip{count}.12.txt').read_text(), draws[:count], True)
    return report


if __name__ == '__main__':
    print(json.dumps(verify(sys.argv[1])))

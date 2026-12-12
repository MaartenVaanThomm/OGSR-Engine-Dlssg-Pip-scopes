"""Check the inherited D3D11 cascade twin images and deliberate fault."""
import csv
from pathlib import Path
import sys

from audit_stationary import ROOT
from opaque_ledger import digest
import twin


def audit(archive):
    with (ROOT / 'docs/renderer/evidence/2026-12-12-twin.csv').open(encoding='utf-8-sig') as file:
        rows = list(csv.DictReader(file))
    if sorted(row['run'] for row in rows) != sorted('F64 R64 R192 R319 S64 S192 S319'.split()):
        raise ValueError('unexpected launch set')
    for row in rows:
        directory = archive / row['run']
        log = directory / 'game.log'
        bench, = directory.glob('*.bench.csv')
        if digest(log) != row['log'] or digest(bench) != row['csv']:
            raise ValueError(f'archive drift {directory}')
        lines = log.read_text(encoding='utf-8').splitlines()
        try:
            result = twin.analyze(lines)
        except ValueError as exc:
            if row['run'] != 'F64' or 'different pixels; first at' not in str(exc):
                raise
            # The shared parser stops at the first colour failure. Check depth too.
            faults = [line.split('R4TWIN diff ')[1].split() for line in lines
                      if 'R4TWIN diff ' in line and ' sun' in line]
            for i, fields in enumerate(faults):
                size = (2048, 2048, 1024)[i % 3]
                if (fields[:6] != [row['frame'], 'pip' if i < 3 else 'main', f'sun{i % 3}',
                                   str(size), str(size), '44'] or int(fields[6]) <= 0 or
                        fields[7:] != [str(size * size), '0', '0']):
                    raise ValueError(fields)
            if len(faults) != 6:
                raise ValueError('missing shadow fault')
            print('F64 detected all six shadow faults and', exc)
            continue
        if row['run'] == 'F64' or result['frame'] != int(row['frame']):
            raise ValueError('fault escaped or frame drift')
        cascades = [r for r in result['twins'] if r['role'].startswith('sun')]
        sizes = [2048, 2048, 1024] * 2
        for image, size in zip(cascades, sizes, strict=True):
            if (image['width'], image['height'], image['format']) != (size, size, 44) or not image['draws']:
                raise ValueError(image)
        print(row['run'], result['frame'], *(r['draws'] for r in cascades))


if __name__ == '__main__':
    audit(Path(sys.argv[1]))

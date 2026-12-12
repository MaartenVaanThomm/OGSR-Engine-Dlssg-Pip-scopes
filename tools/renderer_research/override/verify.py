"""Validate marker counts alongside the ordered twin capture."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'overlap'))
import r4_draw
import snapshot
import twin


def analyze(lines, absent=False):
    lines = list(lines)
    ledger = twin.analyze(lines)
    rows = []
    for number, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if not match or match.group(1) != 'R4MARK':
            continue
        try:
            fields = line[match.start():].split()
            if len(fields) != 5 or len(rows) >= 2:
                raise ValueError('expected exactly two marker records')
            frame, original, clone = (r4_draw.number(fields[i]) for i in (1, 3, 4))
            view = ('pip', 'main')[len(rows)]
            if fields[2] != view or frame != ledger['frame']:
                raise ValueError(f'expected frame {ledger["frame"]} {view}')
            attachment = next(a for a in ledger['attachments'] if a['view'] == view and a['role'] == 'rt1')
            if attachment['format'] != 28 or original > attachment['width'] * attachment['height'] or clone > attachment['width'] * attachment['height']:
                raise ValueError('invalid RT1 format or marker count')
            if original != clone or (original != 0 if absent else original == 0):
                raise ValueError('marker counts do not satisfy requested mode')
            rows.append({'view': view, 'original': original, 'twin': clone})
        except ValueError as error:
            raise ValueError(f'line {number}: {error}') from error
    if len(rows) != 2:
        raise ValueError('missing marker records')
    return {**ledger, 'markers': rows}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--absent', action='store_true')
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.absent)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

"""Convert one diagnostic R4DRAW log block into offline research inputs."""
import argparse
import json
from pathlib import Path
import re
import sys

MAX = 2**32 - 1
NUMBER = re.compile(r'[0-9]+\Z', re.ASCII)
REASON = re.compile(r'[a-z_]+\Z', re.ASCII)
MARKER = re.compile(r'(?<!\S)R4DRAW(?=\s|$)')
SCOPES = [('pip', 'static'), ('pip', 'dynamic'),
          ('main', 'static'), ('main', 'dynamic')]


def number(token, positive=False):
    if not NUMBER.fullmatch(token):
        raise ValueError('expected unsigned decimal integer')
    value = int(token)
    if value > MAX or (positive and value == 0):
        raise ValueError('integer outside permitted uint32 range')
    return value


def convert(lines, main_only=False):
    expected = SCOPES[2:] if main_only else SCOPES
    frame = None
    scopes = {}
    scope_index = -1
    ended = False
    grouping = ['draw-export 1']
    pipeline_keys = {}
    segment = 0
    last_pass = None
    ordinal = 0
    for line_no, line in enumerate(lines, 1):
        match = MARKER.search(line)
        if not match:
            continue
        tokens = line[match.start():].split()
        try:
            if ended:
                raise ValueError('record after end')
            if len(tokens) == 3 and tokens[1] == 'begin' and frame is None:
                frame = number(tokens[2])
                continue
            if frame is None:
                raise ValueError('expected begin')
            if len(tokens) == 5 and tokens[1] == 'scope':
                if scope_index >= 0 and len(scopes[expected[scope_index]]['records']) != scopes[expected[scope_index]]['expected_submitted']:
                    raise ValueError('scope count mismatch')
                scope_index += 1
                if scope_index >= len(expected) or tuple(tokens[2:4]) != expected[scope_index]:
                    raise ValueError('unexpected scope order')
                view, family = expected[scope_index]
                scopes[(view, family)] = {'view_id': 0 if view == 'pip' else 1,
                    'expected_submitted': number(tokens[4]), 'records': []}
                segment += 1
                last_pass = None
                continue
            if tokens[1:2] == ['end'] and len(tokens) == 4:
                if scope_index + 1 != len(expected) or number(tokens[2]) != frame:
                    raise ValueError('unexpected end frame or missing scopes')
                if any(len(s['records']) != s['expected_submitted'] for s in scopes.values()):
                    raise ValueError('scope count mismatch')
                if number(tokens[3]) != ordinal:
                    raise ValueError('total count mismatch')
                ended = True
                continue
            if scope_index < 0:
                raise ValueError('expected scope')
            view, family = expected[scope_index]
            scope = scopes[(view, family)]
            if len(scope['records']) >= scope['expected_submitted']:
                raise ValueError('too many records in scope')
            if len(tokens) == 8 and tokens[1] == 'draw':
                if family == 'dynamic':
                    raise ValueError('dynamic eligible draw')
                obj, mesh, material, pool, pipeline = (number(t, True) for t in tokens[2:7])
                selected_pass = number(tokens[7])
                if last_pass is not None and selected_pass != last_pass:
                    segment += 1
                last_pass = selected_pass
                key = (pipeline, selected_pass)
                if key not in pipeline_keys:
                    pipeline_keys[key] = len(pipeline_keys) + 1
                scope['records'].append({'object_id': obj, 'mesh_id': mesh,
                    'material_id': material, 'fallback_reason': None})
                grouping.append(f'draw {ordinal} {frame} {scope["view_id"]} {segment} {obj} {pool} {pipeline_keys[key]} {pipeline} {material} 0')
            elif len(tokens) == 3 and tokens[1] == 'fallback' and REASON.fullmatch(tokens[2]):
                reason = tokens[2]
                scope['records'].append({'object_id': 0, 'mesh_id': 0,
                    'material_id': 0, 'fallback_reason': reason})
                grouping.append(f'fallback {ordinal} {frame} {scope["view_id"]} {segment} {reason}')
            else:
                raise ValueError('unexpected or malformed record')
            ordinal += 1
            if ordinal > MAX or segment > MAX:
                raise ValueError('export exceeds uint32 range')
        except ValueError as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if not ended:
        raise ValueError('incomplete R4DRAW block')
    pairs = [{'frame_id': frame, 'pair_id': i, 'pass_family': family,
              **{v: scopes[(v, family)] for v in (('main',) if main_only else ('pip', 'main'))}}
             for i, family in enumerate(('static', 'dynamic'))]
    return '\n'.join(grouping) + '\n', {'pairs': pairs}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('output_dir', type=Path)
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            grouping, overlap = convert(stream)
        args.output_dir.mkdir()
        (args.output_dir / 'grouping.txt').write_text(grouping, encoding='utf-8', newline='\n')
        (args.output_dir / 'overlap.json').write_text(json.dumps(overlap, indent=2) + '\n', encoding='utf-8', newline='\n')
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

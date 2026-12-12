"""Validate a frozen draw archive against its legacy renderer capture."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

import r4_draw
import selection

MARKER = re.compile(r'(?<!\S)R4FREEZE(?=\s|$)')
LIGHT = re.compile(r'(?<!\S)R4LIGHT(?=\s|$)')
LENS = re.compile(r'(?<!\S)R4LENSISSUE(?=\s|$)')
LINK = re.compile(r'(?<!\S)R4LINK(?=\s|$)')
HEADER = struct.Struct('<8sIQI')
DRAW = struct.Struct('<IIIIIi')
LIMIT = 1 << 30


def analyze(lines, archive, light=False, pip=False, lens=None, source=None):
    if (light and pip) or (lens is not None and (light or pip)):
        raise ValueError('capture modes are incompatible')
    if lens is not None and (not isinstance(lens, int) or isinstance(lens, bool) or not 0 <= lens <= 0xffffffff):
        raise ValueError('invalid lens ordinal')
    lines = list(lines)
    links = [(i, line[m.start():].split()) for i, line in enumerate(lines)
             if (m := LINK.search(line))]
    if sum(len(LINK.findall(line)) for line in lines) != len(links):
        raise ValueError('multiple capture records on one line')
    if any(sum(len(pattern.findall(line)) for pattern in (MARKER, LIGHT, LENS, LINK)) > 1
           for line in lines):
        raise ValueError('multiple capture records on one line')
    if source is not None:
        if lens is None or light or pip:
            raise ValueError('source requires lens mode')
        return analyze_linked(lines, archive, source, lens, links)
    if links:
        raise ValueError('unexpected R4LINK record')
    model = selection.reconstruct(lines, 'legacy')
    records = [line[m.start():].split() for line in lines if (m := MARKER.search(line))]
    lights = [(i, line[m.start():].split()) for i, line in enumerate(lines)
              if (m := LIGHT.search(line))]
    lenses = [(i, line[m.start():].split()) for i, line in enumerate(lines)
              if (m := LENS.search(line))]
    if sum(len(LENS.findall(line)) for line in lines) != len(lenses):
        raise ValueError('multiple capture records on one line')
    if sum(len(MARKER.findall(line)) for line in lines) != len(records) or sum(
            len(LIGHT.findall(line)) for line in lines) != len(lights):
        raise ValueError('multiple capture records on one line')
    if len(records) != 1 or len(records[0]) != 8 or records[0][1] != 'ok':
        raise ValueError('expected exactly one R4FREEZE ok record')
    t = records[0]
    frame, view, ordinal = map(r4_draw.number, t[2:5])
    if not re.fullmatch(r'-?[0-9]+', t[5]):
        raise ValueError('invalid signed base')
    base = int(t[5])
    if not -(1 << 31) <= base < (1 << 31):
        raise ValueError('signed base out of range')
    start, count = map(r4_draw.number, t[6:8])
    if frame != model['frame'] or view != (0 if pip else 1):
        raise ValueError('freeze frame or view mismatch')
    if lens is not None:
        freeze_index = next(i for i, line in enumerate(lines) if MARKER.search(line))
        if (lights or len(lenses) != 2 or len(lenses[0][1]) != 5
                or len(lenses[1][1]) != 3 or lenses[0][1][1] != 'begin'
                or lenses[1][1][1] != 'end'
                or not lenses[0][0] < freeze_index < lenses[1][0]
                or r4_draw.number(lenses[0][1][2]) != frame
                or r4_draw.number(lenses[0][1][3]) != lens
                or r4_draw.number(lenses[1][1][2]) != frame
                or ordinal != 0xfffffffe):
            raise ValueError('invalid lens capture records')
        gs_bytes = r4_draw.number(lenses[0][1][4], positive=True)
    elif lenses:
        raise ValueError('unexpected R4LENSISSUE record')
    elif light:
        freeze_index = next(i for i, line in enumerate(lines) if MARKER.search(line))
        if (len(lights) != 2 or len(lights[0][1]) != 3 or len(lights[1][1]) != 3
                or lights[0][1][1] != 'begin' or lights[1][1][1] != 'end'
                or not lights[0][0] < freeze_index < lights[1][0]
                or r4_draw.number(lights[0][1][2]) != frame
                or r4_draw.number(lights[1][1][2]) != frame
                or (ordinal, base, start, count) != (4294967295, 0, 0, 3)):
            raise ValueError('invalid lighting capture records')
    else:
        if lights:
            raise ValueError('unexpected R4LIGHT record')
        row = next(r for r in model['original'] if r['scope'] == ['opaque', 'pip' if pip else 'main', 'static'])
        if ordinal >= len(row['slots']) or 'fallback' in row['slots'][ordinal]:
            raise ValueError('freeze ordinal is missing or selects a fallback')
        args = row['slots'][ordinal]['issue']
        if [base, start, count] != args[3:6]:
            raise ValueError('freeze arguments differ from issue')
    if len(archive) < HEADER.size + DRAW.size or len(archive) > LIMIT:
        raise ValueError('invalid archive length')
    magic, version, size, _checksum = HEADER.unpack_from(archive)
    if magic != b'FROZEN11' or version != 1 or size != len(archive) - HEADER.size:
        raise ValueError('invalid archive header or length')
    if DRAW.unpack_from(archive, HEADER.size) != (frame, view, ordinal, count, start, base):
        raise ValueError('archive draw identity differs from freeze record')
    result = {'archive_sha256': hashlib.sha256(archive).hexdigest(), 'frame': frame,
              'view': view, 'ordinal': ordinal}
    if lens is not None:
        result.update({'capture': 'lens', 'lens_ordinal': lens, 'gs_bytes': gs_bytes})
    elif light:
        result['capture'] = 'light'
    else:
        result.update({'object': args[0], 'material': args[1],
                       'issue_args': {'pass_index': args[2], 'base': args[3], 'start': args[4],
                                      'count': args[5], 'shadow': args[6]}})
    return result


def analyze_linked(lines, archive, source, lens, links):
    freezes = [(i, line[m.start():].split()) for i, line in enumerate(lines)
               if (m := MARKER.search(line))]
    lenses = [(i, line[m.start():].split()) for i, line in enumerate(lines)
              if (m := LENS.search(line))]
    if (len(freezes) != 2 or sum(len(MARKER.findall(line)) for line in lines) != 2
            or len(lenses) != 2 or len(links) != 1 or len(links[0][1]) != 4
            or links[0][1][1] != 'ok'
            or not freezes[0][0] < lenses[0][0] < freezes[1][0] < lenses[1][0] < links[0][0]):
        raise ValueError('invalid linked capture records')
    record = freezes[0][1]
    if len(record) != 8 or record[1] != 'ok' or not re.fullmatch(r'-?[0-9]+', record[5]):
        raise ValueError('invalid source freeze record')
    frame, view, ordinal = map(r4_draw.number, record[2:5])
    base = int(record[5])
    start, count = map(r4_draw.number, record[6:8])
    slot = r4_draw.number(links[0][1][3])
    if (view != 0 or ordinal != 0xfffffffd or not -(1 << 31) <= base < (1 << 31)
            or r4_draw.number(links[0][1][2]) != frame or slot >= 128):
        raise ValueError('invalid source identity or link')
    if len(source) < HEADER.size + DRAW.size or len(source) > LIMIT:
        raise ValueError('invalid source archive length')
    magic, version, size, _checksum = HEADER.unpack_from(source)
    if (magic != b'FROZEN11' or version != 1 or size != len(source) - HEADER.size
            or DRAW.unpack_from(source, HEADER.size) != (frame, view, ordinal, count, start, base)):
        raise ValueError('invalid source archive header or identity')
    selected = [line for i, line in enumerate(lines) if i not in (freezes[0][0], links[0][0])]
    result = analyze(selected, archive, lens=lens)
    if result['frame'] != frame:
        raise ValueError('source and lens frame mismatch')
    result.update({'source_sha256': hashlib.sha256(source).hexdigest(), 'slot': slot})
    return result


def analyze_range(lines, archives, pip=False):
    """Validate every explicit archive against the complete ordered capture log."""
    lines = list(lines)
    archives = list(archives)
    if not 1 <= len(archives) <= 8:
        raise ValueError('expected one to eight archives')
    indices = [i for i, line in enumerate(lines) if MARKER.search(line)]
    if (len(indices) != len(archives) or
            sum(len(MARKER.findall(line)) for line in lines) != len(indices)):
        raise ValueError('freeze record count differs from archive count')
    draws = []
    for index, archive in zip(indices, archives):
        selected = [line for i, line in enumerate(lines) if i == index or i not in indices]
        draw = analyze(selected, archive, pip=pip)
        if draws and (draw['frame'] != draws[-1]['frame'] or
                      draw['view'] != draws[-1]['view'] or
                      draw['ordinal'] != draws[-1]['ordinal'] + 1):
            raise ValueError('freeze range is not consecutive')
        draws.append(draw)
    return {'draws': draws}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('archive', type=Path)
    parser.add_argument('--light', action='store_true', help='validate a main lighting capture')
    parser.add_argument('--lens', type=lambda value: r4_draw.number(value), metavar='N',
                        help='validate selected lens GS draw ordinal')
    parser.add_argument('--source', type=Path, help='validate linked source archive')
    parser.add_argument('--pip', action='store_true', help='validate a PIP static capture')
    parser.add_argument('--next', action='append', type=Path, default=[], metavar='PATH',
                        help='next archive in the ordered capture range (up to seven)')
    args = parser.parse_args(argv)
    if args.source is not None and args.lens is None:
        parser.error('--source requires --lens')
    if len(args.next) > 7:
        parser.error('at most seven --next paths are allowed')
    if args.lens is not None and (args.light or args.pip or args.next):
        parser.error('--lens cannot be combined with --light, --pip or --next')
    if args.light and (args.pip or args.next):
        parser.error('--light cannot be combined with --pip or --next')
    try:
        with args.log.open(encoding='utf-8') as stream:
            if args.next:
                result = analyze_range(stream, [p.read_bytes() for p in [args.archive, *args.next]], pip=args.pip)
            else:
                result = analyze(stream, args.archive.read_bytes(), light=args.light, pip=args.pip, lens=args.lens,
                                 source=args.source.read_bytes() if args.source is not None else None)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

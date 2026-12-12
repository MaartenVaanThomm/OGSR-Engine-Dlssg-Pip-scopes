"""Validate the entire GPU mask before classifying original R4 slots."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct

import candidates
import frustum

VIEWS = ('pip', 'main')
EVIDENCE = Path(__file__).resolve().parents[3] / 'docs/renderer/evidence/2026-12-12-visibility.csv'


def digest(blob):
    return hashlib.sha256(blob).hexdigest()


def controls():
    """Each camera gets a separate set of six plane tests in its own world region."""
    identity = [float(i % 5 == 0) for i in range(16)]
    data = dict(version=1, frame=1, candidates=[], views={})
    for name, shift in zip(VIEWS, (0, 4)):
        view = identity.copy()
        view[12] = -shift
        data['views'][name] = dict(view=view, projection=identity)
        for axis in range(3):
            for direction in (-1, 1):
                edge = 0 if axis == 2 and direction == -1 else direction
                # Outside, on plane, within tolerance, beyond tolerance, straddling.
                for distance, radius in [(1, 0), (0, 0), (5e-5, 0), (2e-4, 0), (.1, .2)]:
                    point = [0, 0, .5]
                    point[axis] = edge + direction * distance
                    point[0] += shift
                    raw = [v + delta for delta in (-radius, radius) for v in point]
                    bounds = struct.unpack('<6f', struct.pack('<6f', *raw))
                    data['candidates'].append(dict(leaf=9001 - len(data['candidates']), bounds=bounds))
    # Finish the first group, then exercise fully occupied and empty
    # bins, followed by one active lane in the final group.
    for x, count in [(9, 4), (0, 64), (4, 64), (9, 64), (4, 1)]:
        for _ in range(count):
            data['candidates'].append(dict(leaf=9001 - len(data['candidates']),
                                           bounds=[x, 0, .5, x, 0, .5]))
    return data


def pinned(directory):
    raw = {key: (directory / file).read_bytes() for key, file in
           [('input', 'input.json'), ('geometry', 'geometry.bin'), ('reference', 'reference.json')]}
    data = json.loads(raw['input'])
    with EVIDENCE.open(encoding='utf-8-sig') as file:
        rows = [r for r in csv.DictReader(file) if int(r['frame']) == data['frame']]
    if sorted(r['view'] for r in rows) != sorted(VIEWS) or any(
            row[key + '_sha256'] != digest(blob) for row in rows for key, blob in raw.items()):
        raise ValueError('unrecognized Phase 4 inputs')
    if candidates.geometry(data) != raw['geometry']:
        raise ValueError('packed input mismatch')
    return data, json.loads(raw['reference'])


def classify(data, reference, text):
    rows = data['candidates']
    lines = text.splitlines()
    groups = (len(rows) + 63) // 64
    if len(lines) != len(rows) + 1 + 2 * groups or lines[0] != f"R5MASK 1 {data['frame']} {len(rows)}":
        raise ValueError('wrong frame, header or mask length')
    visible = {view: [] for view in VIEWS}
    for row, line in zip(rows, lines[1:1+len(rows)]):
        fields = line.split()
        if (len(fields) != 3 or fields[0] != str(row['leaf'])
                or any(bit not in ('0', '1') for bit in fields[1:])):
            raise ValueError('invalid ID, order or bit')
        for name, bit in zip(VIEWS, fields[1:]):
            if bit == '1':
                visible[name].append(row['leaf'])
    result = dict(frame=data['frame'], leaves=len(rows), geometry_sha256=digest(candidates.geometry(data)))
    for name, camera in data['views'].items():
        expected = [r['leaf'] for r in rows if frustum.visible(
            r['bounds'], camera['view'], camera['projection'])]
        if visible[name] != expected or (reference and expected != reference[name]['visible']):
            raise ValueError(f'{name} visibility mismatch at IDs {sorted(set(expected) ^ set(visible[name]))[:8]}')
        result[name] = dict(visible=len(expected))
        # Counts and IDs come from an independent GPU output buffer.
        # Compare each complete bin, including zero-count and tail bins.
        mask = set(visible[name])
        for group in range(groups):
            ids = [r['leaf'] for r in rows[group*64:(group+1)*64] if r['leaf'] in mask]
            record = ['BIN', str(group), name, str(len(ids)), *map(str, ids)]
            if lines[1 + len(rows) + 2*group + VIEWS.index(name)].split() != record:
                raise ValueError(f'{name} bin {group} mismatch')
        if reference is None:
            continue
        # Apply the mask only to submitted slots. Preserve every slot and the
        # original packet (including its camera history) even on the control path.
        submitted = set()
        routes = []
        exceptions = []
        for scope in camera['scopes']:
            for index, slot in enumerate(scope['slots']):
                route = 'fallback'
                if 'fallback' not in slot:
                    leaf = slot['snapshot']['object']
                    submitted.add(leaf)
                    route = 'selected' if leaf in mask else 'control'
                    if route == 'control':
                        exceptions.append([scope['scope'][-1], index, leaf])
                routes.append([scope['scope'], index, route, slot])
        actual = dict(submitted=sorted(submitted), extra=sorted(mask - submitted),
                      rejected_submissions=sorted(submitted - mask))
        if any(value != reference[name][key] for key, value in actual.items()):
            raise ValueError('submission reconciliation failed')
        result[name].update(slots=len(routes), extra=len(actual['extra']), exceptions=exceptions,
                            fallback=sum(r[2] == 'fallback' for r in routes),
                            selected=sum(r[2] == 'selected' for r in routes),
                            routes_sha256=digest(json.dumps(routes, sort_keys=True).encode()))
    return result


def pixels(text, count):
    """Match the independent indexed raster output to every ordered bin."""
    lines = text.splitlines()
    bins = 2 * ((count + 63) // 64)
    if len(lines) != 1 + count + 2 * bins:
        raise ValueError('missing or extra indirect records')
    for command, pixel in zip(lines[1 + count:-bins], lines[-bins:]):
        if pixel.split() != ['PIX', *command.split()[1:]]:
            raise ValueError('indexed pixels differ from bin')
    # classify() separately checks masks and bins against the CPU oracle.
    return '\n'.join(lines[:-bins])


def swapped(text):
    """Require a normal-profile failure and exact inverted-camera agreement."""
    data = controls()
    try:
        classify(data, None, text)
    except ValueError as error:
        if 'visibility mismatch' not in str(error):
            raise
    else:
        raise ValueError('camera exchange was not detected')
    views = data['views']
    views['pip'], views['main'] = views['main'], views['pip']
    return classify(data, None, text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mask', type=Path, nargs='?')
    parser.add_argument('--indirect', action='store_true')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--capture', type=Path)
    mode.add_argument('--swapped', action='store_true')
    mode.add_argument('--synthetic', action='store_true')
    mode.add_argument('--generate', type=Path)
    args = parser.parse_args()
    if args.generate and not args.mask:
        with args.generate.open('xb') as file:
            file.write(candidates.geometry(controls()))
        return
    if not args.mask or args.generate:
        parser.error('provide one mask for verification or --generate PATH alone')
    data, reference = pinned(args.capture) if args.capture else (controls(), None)
    raw = args.mask.read_bytes()
    text = raw.decode('ascii')
    if args.indirect:
        text = pixels(text, len(data['candidates']))
    report = swapped(text) if args.swapped else classify(data, reference, text)
    print(json.dumps(dict(mask_sha256=digest(raw), **report), indent=2))


if __name__ == '__main__':
    main()

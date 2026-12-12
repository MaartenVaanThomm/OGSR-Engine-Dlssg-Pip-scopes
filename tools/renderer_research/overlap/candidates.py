"""Freeze two-view static candidates and a separate geometric oracle."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import frustum
import selection
import snapshot


def floats(words):
    if any(not snapshot.HEX.fullmatch(w) for w in words):
        raise ValueError('malformed binary32 word')
    return [struct.unpack('>f', bytes.fromhex(w))[0] for w in words]


def boxes(lines):
    result = {}
    pending = None
    for line in lines:
        match = snapshot.RENDERER.search(line)
        if not match:
            continue
        t = line[match.start():].split()
        if t[:2] == ['R4DRAW', 'draw']:
            if pending is None or t[2] != pending[1]:
                raise ValueError('missing or mismatched box')
            leaf = int(t[2])
            box = floats(pending[2:])
            if result.setdefault(leaf, box) != box:
                raise ValueError('inconsistent leaf bounds')
            pending = None
        elif pending is not None:
            raise ValueError('box must immediately precede an opaque draw')
        elif t[0] == 'R4BOX':
            if len(t) != 8:
                raise ValueError('invalid box record')
            pending = t
    if pending or not result:
        raise ValueError('incomplete bounds')
    return result


def freeze(lines):
    lines = list(lines)
    model = selection.reconstruct(lines, 'legacy')
    ledger = selection.verify(model)
    bounds = boxes(lines)
    views = {}
    reference = {}
    for view in ('pip', 'main'):
        scopes = [row for row in ledger if row['scope'][:2] == ['opaque', view]]
        camera = None
        submitted = set()
        for row in scopes:
            for draw in row['slots']:
                if 'fallback' in draw:
                    continue
                matrices = draw['matrices']
                if floats(matrices['W']) != [float(i % 5 == 0) for i in range(16)]:
                    raise ValueError('nonidentity static world')
                current = [floats(matrices[key]) for key in ('V', 'P')]
                if camera is not None and camera != current:
                    raise ValueError('inconsistent camera')
                camera = current
                submitted.add(draw['snapshot']['object'])
        if camera is None:
            raise ValueError('no eligible draws for ' + view)
        # Test the entire union, including leaves never issued in this view.
        visible = [leaf for leaf, box in bounds.items() if frustum.visible(box, *camera)]
        views[view] = dict(view=camera[0], projection=camera[1], scopes=scopes)
        reference[view] = dict(visible=visible, submitted=sorted(submitted),
                               extra=sorted(set(visible) - submitted),
                               rejected_submissions=sorted(submitted - set(visible)))
    return dict(version=1, frame=model['frame'],
                candidates=[dict(leaf=k, bounds=v) for k, v in bounds.items()],
                views=views), reference


def geometry(data):
    """Fixed little-endian GPU input. No submitted or expected visibility bits."""
    rows = data['candidates']
    result = bytearray(struct.pack('<4sIII', b'R5VS', data['version'], data['frame'], len(rows)))
    for view in ('pip', 'main'):
        v = data['views'][view]
        result.extend(struct.pack('<32f', *v['view'], *v['projection']))
    for row in rows:
        result.extend(struct.pack('<I6f', row['leaf'], *row['bounds']))
    return bytes(result)


def verify_geometry(blob, frame, reference):
    """Check packed input via view-projection planes and box support points."""
    magic, version, captured, count = struct.unpack_from('<4sIII', blob)
    if (magic, version, captured) != (b'R5VS', 1, frame) or not count or len(blob) != 272 + 28 * count:
        raise ValueError('invalid geometry header or length')
    for index, name in enumerate(('pip', 'main')):
        view = struct.unpack_from('<16f', blob, 16 + index * 128)
        proj = struct.unpack_from('<16f', blob, 80 + index * 128)
        columns = [[sum(view[4*i+k] * proj[4*k+j] for k in range(4))
                    for i in range(4)] for j in range(4)]
        planes = [columns[2]]  # z >= 0
        for axis, sign in ((0, 1), (0, -1), (1, 1), (1, -1), (2, -1)):
            planes.append([w + sign*x for w, x in zip(columns[3], columns[axis])])

        def support(plane, box):
            # One corner maximizes the plane equation over this whole box.
            return plane[3] + sum(plane[i] * box[i + (3 if plane[i] > 0 else 0)]
                                  for i in range(3))

        ids = [leaf for leaf, *box in struct.iter_unpack('<I6f', blob[272:])
               if all(support(plane, box) >= -frustum.TOLERANCE for plane in planes)]
        if ids != reference[name]['visible']:
            raise ValueError('packed geometry disagrees with corner test for ' + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    raw = args.log.read_bytes()
    data, reference = freeze(raw.decode().splitlines())
    summary = dict(frame=data['frame'], leaves=len(data['candidates']),
                   log_sha256=hashlib.sha256(raw).hexdigest())
    blob = geometry(data)
    verify_geometry(blob, data['frame'], reference)
    args.destination.mkdir()
    (args.destination / 'geometry.bin').write_bytes(blob)
    summary['geometry_sha256'] = hashlib.sha256(blob).hexdigest()
    for name, result in [('input', data), ('reference', reference)]:
        payload = json.dumps(result, allow_nan=False, separators=(',', ':')).encode()
        (args.destination / (name + '.json')).write_bytes(payload)
        summary[name + '_sha256'] = hashlib.sha256(payload).hexdigest()
    for view, stats in reference.items():
        slots = [slot for row in data['views'][view]['scopes'] for slot in row['slots']]
        summary[view] = dict(draws=len(slots), fallbacks=sum('fallback' in s for s in slots),
                             **{k: len(v) for k, v in stats.items()})
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()

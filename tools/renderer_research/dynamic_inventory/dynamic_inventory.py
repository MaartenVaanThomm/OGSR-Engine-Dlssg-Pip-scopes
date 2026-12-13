"""Validate DYNINV dynamic records in one frame of R4DRAW/R4CAST/LEVELINV logs.

DYNINV draw rows must cover, in submitted order, every ``dynamic`` fallback
in the R4DRAW dynamic scopes.  DYNINV cast rows must cover, in per-view
cascade/ordinal order, every ``missing`` R4CAST fallback whose R4CASTMISS
cause has bit 1 (outside any leaf).  Geometry is cross-checked against
R4CASTMISS and the LEVELINV cast tail.  No graphics API is involved.
"""
import argparse
import hashlib
import json
import math
import re
import struct
import sys
from pathlib import Path

MAX_U32 = 0xFFFFFFFF
UNKNOWN_U32 = 0xFFFFFFFF
REASONS = {'dynamic', 'instanced', 'missing', 'unsupported', 'nonindexed',
           'bounds', 'accumulation'}
DRAW_SCOPES = [('pip', 'static'), ('pip', 'dynamic'),
               ('main', 'static'), ('main', 'dynamic')]
CAST_LISTS = [('pip', 0), ('pip', 1), ('pip', 2),
              ('main', 0), ('main', 1), ('main', 2)]
TAGS = ('R4DRAW', 'R4CAST', 'LEVELINV', 'R4CASTMISS', 'DYNINV')
HEX8 = re.compile(r'^[0-9a-f]{8}$')
MODEL_MAX = 63  # r4dyninv::kModelChars (64) minus the terminating NUL


def digest(entries):
    data = json.dumps(entries, separators=(',', ':'), ensure_ascii=True).encode('ascii')
    return hashlib.sha256(data).hexdigest()


def fnv1a(text):
    """FNV-1a 32-bit over the model bytes, as in r4_dynamic_inventory.h."""
    value = 2166136261
    for byte in text.encode('utf-8'):
        value = ((value ^ byte) * 16777619) & MAX_U32
    return value


def num(token, line_no):
    if not token.isdigit() or int(token) > MAX_U32:
        raise ValueError(f'line {line_no}: invalid uint32 {token!r}')
    return int(token)


def finite_float(token, line_no):
    try:
        value = float(token)
    except ValueError:
        raise ValueError(f'line {line_no}: invalid float {token!r}') from None
    if not math.isfinite(value):
        raise ValueError(f'line {line_no}: nonfinite float {token!r}')
    return value


def hex_or_unknown(token, line_no):
    """Preserve the literal token: 'unknown' or a lowercase %08x value."""
    if token == 'unknown':
        return token
    if not HEX8.match(token):
        raise ValueError(f'line {line_no}: invalid hex8/unknown field {token!r}')
    return token


def uint_or_unknown(token, line_no):
    if token == 'unknown':
        return token
    return num(token, line_no)


def records(lines):
    """Yield (line_no, tokens) for the five tags; reject error markers."""
    for line_no, line in enumerate(lines, 1):
        match = re.search(r'\b(' + '|'.join(TAGS) + r')\b', line)
        if not match:
            continue
        tokens = line[match.start():].split()
        if len(tokens) > 1 and tokens[1] == 'error':
            raise ValueError(f'line {line_no}: {tokens[0]} error record')
        yield line_no, tokens


class Cursor:
    def __init__(self, rows):
        self.rows = rows
        self.pos = 0

    def peek(self):
        return self.rows[self.pos] if self.pos < len(self.rows) else (None, None)

    def take(self, where):
        line_no, tokens = self.peek()
        if tokens is None:
            raise ValueError(f'truncated log: expected {where}, reached end of stream')
        self.pos += 1
        return line_no, tokens

    def expect(self, where, ok):
        line_no, tokens = self.take(where)
        if not ok(tokens):
            raise ValueError(f'line {line_no}: expected {where}, got {" ".join(tokens)}')
        return line_no, tokens

    def at_end(self):
        return self.pos >= len(self.rows)


def stream(rows, tag):
    return Cursor([row for row in rows if row[1][0] == tag])


def parse_r4draw(cur):
    line_no, t = cur.expect('R4DRAW begin',
                            lambda t: t[:2] == ['R4DRAW', 'begin'] and len(t) == 3)
    frame = num(t[2], line_no)
    scopes = []
    for view, kind in DRAW_SCOPES:
        line_no, t = cur.expect(f'R4DRAW scope {view} {kind}',
                                lambda t: t[:4] == ['R4DRAW', 'scope', view, kind]
                                and len(t) == 5)
        submitted = num(t[4], line_no)
        entries = []
        while True:
            row_no, row = cur.peek()
            if row is None or row[:2] in (['R4DRAW', 'scope'], ['R4DRAW', 'end']):
                break
            cur.take('R4DRAW record')
            if row[:2] == ['R4DRAW', 'draw'] and len(row) == 8:
                values = [num(x, row_no) for x in row[2:]]
                if any(v == 0 for v in values[:5]):
                    raise ValueError(f'line {row_no}: R4DRAW draw ids must be nonzero')
                entries.append(('draw', values))
            elif row[:2] == ['R4DRAW', 'fallback'] and len(row) == 3 and row[2] in REASONS:
                entries.append(('fallback', row[2]))
            else:
                raise ValueError(f'line {row_no}: malformed R4DRAW record')
        if len(entries) != submitted:
            raise ValueError(f'line {line_no}: scope {view} {kind} submitted {submitted}, '
                             f'records {len(entries)}')
        scopes.append({'view': view, 'kind': kind, 'submitted': submitted,
                       'entries': entries})
    line_no, t = cur.expect('R4DRAW end',
                            lambda t: t[:2] == ['R4DRAW', 'end'] and len(t) == 4)
    if num(t[2], line_no) != frame or num(t[3], line_no) != sum(s['submitted'] for s in scopes):
        raise ValueError(f'line {line_no}: R4DRAW end frame/total mismatch')
    if not cur.at_end():
        raise ValueError('extra R4DRAW records (duplicate block?)')
    return frame, scopes


def parse_levelinv_draw(cur, frame, draw_scopes):
    """Check LEVELINV draw rows align with the static R4DRAW scopes.

    Buffer/shader interiors are owned by level_inventory.py; here they are
    consumed up to the end marker without interpretation.
    """
    line_no, t = cur.expect('LEVELINV begin draw',
                            lambda t: t[:3] == ['LEVELINV', 'begin', 'draw'] and len(t) == 5)
    if num(t[3], line_no) != frame or not num(t[4], line_no):
        raise ValueError(f'line {line_no}: LEVELINV draw frame/visual-count mismatch')
    static = [draw_scopes[0], draw_scopes[2]]
    for scope in static:
        for ordinal, (kind, value) in enumerate(scope['entries']):
            row_no, row = cur.take('LEVELINV draw row')
            if row[:2] != ['LEVELINV', 'draw'] or len(row) != 22 or row[2] != scope['view']:
                raise ValueError(f'line {row_no}: malformed LEVELINV draw row')
            if num(row[3], row_no) != ordinal:
                raise ValueError(f'line {row_no}: LEVELINV draw ordinal mismatch')
            reason = row[5]
            if kind == 'draw':
                if reason != 'ok' or num(row[4], row_no) != value[0] \
                        or num(row[6], row_no) != value[5]:
                    raise ValueError(f'line {row_no}: LEVELINV draw does not align with R4DRAW')
            elif reason != value:
                raise ValueError(f'line {row_no}: LEVELINV draw fallback does not align with R4DRAW')
    while True:
        row_no, row = cur.peek()
        if row is None:
            raise ValueError('truncated LEVELINV draw block')
        if row[:2] == ['LEVELINV', 'end']:
            break
        cur.take('LEVELINV draw interior')
    line_no, t = cur.expect('LEVELINV end draw',
                            lambda t: t[:3] == ['LEVELINV', 'end', 'draw'] and len(t) == 5)
    total = sum(s['submitted'] for s in static)
    if num(t[3], line_no) != frame or num(t[4], line_no) != total:
        raise ValueError(f'line {line_no}: LEVELINV end draw frame/total mismatch')


def parse_r4cast(cur, frame):
    line_no, t = cur.expect('R4CAST begin',
                            lambda t: t[:2] == ['R4CAST', 'begin'] and len(t) == 3)
    if num(t[2], line_no) != frame:
        raise ValueError(f'line {line_no}: R4CAST frame mismatch')
    lists = []
    for view, cascade in CAST_LISTS:
        line_no, t = cur.expect(f'R4CAST list {view} {cascade}',
                                lambda t: t[:4] == ['R4CAST', 'list', view, str(cascade)]
                                and len(t) == 6)
        generation, submitted = num(t[4], line_no), num(t[5], line_no)
        entries = []
        while True:
            row_no, row = cur.peek()
            if row is None or row[:2] in (['R4CAST', 'list'], ['R4CAST', 'end']):
                break
            cur.take('R4CAST record')
            if row[:2] == ['R4CAST', 'draw'] and len(row) == 13:
                values = [num(x, row_no) for x in row[2:]]
                if any(v == 0 for v in values[:5]) or not (1 <= values[6] <= 5) \
                        or not values[8]:
                    raise ValueError(f'line {row_no}: invalid R4CAST draw fields')
                entries.append(('draw', values))
            elif row[:2] == ['R4CAST', 'fallback'] and len(row) == 3 and row[2] in REASONS:
                entries.append(('fallback', row[2]))
            else:
                raise ValueError(f'line {row_no}: malformed R4CAST record')
        if len(entries) != submitted:
            raise ValueError(f'line {line_no}: list {view} {cascade} submitted {submitted}, '
                             f'records {len(entries)}')
        lists.append({'view': view, 'cascade': cascade, 'generation': generation,
                      'submitted': submitted, 'entries': entries})
    line_no, t = cur.expect('R4CAST end',
                            lambda t: t[:2] == ['R4CAST', 'end'] and len(t) == 4)
    if num(t[2], line_no) != frame or num(t[3], line_no) != sum(x['submitted'] for x in lists):
        raise ValueError(f'line {line_no}: R4CAST end frame/total mismatch')
    if not cur.at_end():
        raise ValueError('extra R4CAST records (duplicate block?)')
    return lists


def parse_levelinv_cast(cur, frame, cast_lists):
    """Return {(view, cascade, ordinal): (baseV, startI, count, range)}."""
    line_no, t = cur.expect('LEVELINV begin cast',
                            lambda t: t[:3] == ['LEVELINV', 'begin', 'cast'] and len(t) == 5)
    if num(t[3], line_no) != frame or not num(t[4], line_no):
        raise ValueError(f'line {line_no}: LEVELINV cast frame/visual-count mismatch')
    geometry = {}
    for lst in cast_lists:
        for ordinal, (kind, value) in enumerate(lst['entries']):
            row_no, row = cur.take('LEVELINV cast row')
            if row[:2] != ['LEVELINV', 'cast'] or len(row) != 23 or row[2] != lst['view'] \
                    or num(row[3], row_no) != lst['cascade'] \
                    or num(row[4], row_no) != lst['generation'] \
                    or num(row[5], row_no) != ordinal:
                raise ValueError(f'line {row_no}: malformed LEVELINV cast row')
            reason = row[6]
            if kind == 'draw':
                if reason != 'ok' or num(row[7], row_no) != value[10]:
                    raise ValueError(f'line {row_no}: LEVELINV cast does not align with R4CAST')
            elif reason != value:
                raise ValueError(f'line {row_no}: LEVELINV cast fallback does not align with R4CAST')
            # Tail tokens 14..16 are baseV/startI/count even on unk rows.
            geometry[(lst['view'], lst['cascade'], ordinal)] = (
                num(row[14], row_no), num(row[15], row_no), num(row[16], row_no), row[22])
    while True:
        row_no, row = cur.peek()
        if row is None:
            raise ValueError('truncated LEVELINV cast block')
        if row[:2] == ['LEVELINV', 'end']:
            break
        if row[:2] != ['LEVELINV', 'shader']:
            raise ValueError(f'line {row_no}: unexpected LEVELINV cast interior record')
        cur.take('LEVELINV cast shader')
    line_no, t = cur.expect('LEVELINV end cast',
                            lambda t: t[:3] == ['LEVELINV', 'end', 'cast'] and len(t) == 5)
    if num(t[3], line_no) != frame \
            or num(t[4], line_no) != sum(x['submitted'] for x in cast_lists):
        raise ValueError(f'line {line_no}: LEVELINV end cast frame/total mismatch')
    if not cur.at_end():
        raise ValueError('extra LEVELINV records (duplicate block?)')
    return geometry


def parse_castmiss(cur, frame, cast_lists, level_geometry):
    """Rows in play order; each must be a 'missing' entry of its list."""
    line_no, t = cur.expect('R4CASTMISS begin',
                            lambda t: t[:2] == ['R4CASTMISS', 'begin'] and len(t) == 4)
    if num(t[2], line_no) != frame:
        raise ValueError(f'line {line_no}: R4CASTMISS frame mismatch')
    declared = num(t[3], line_no)
    expected = []  # (view, cascade, generation, ordinal) for missing entries
    for lst in cast_lists:
        for ordinal, (kind, value) in enumerate(lst['entries']):
            if kind == 'fallback' and value == 'missing':
                expected.append((lst['view'], lst['cascade'], lst['generation'], ordinal))
    rows = []
    seen = set()
    while True:
        row_no, row = cur.peek()
        if row is None or row[:2] == ['R4CASTMISS', 'end']:
            break
        cur.take('R4CASTMISS record')
        if len(row) != 11 or row[1] not in ('pip', 'main'):
            raise ValueError(f'line {row_no}: malformed R4CASTMISS record')
        key = (row[1], num(row[2], row_no), num(row[3], row_no), num(row[4], row_no))
        cause = num(row[5], row_no)
        topo, stride = num(row[6], row_no), num(row[7], row_no)
        geo = (num(row[8], row_no), num(row[9], row_no), num(row[10], row_no))
        if not cause or cause & ~63:
            raise ValueError(f'line {row_no}: R4CASTMISS cause {cause} outside defined bits')
        if not (1 <= topo <= 5) or not stride:
            raise ValueError(f'line {row_no}: R4CASTMISS topology/stride out of bounds')
        if key in seen:
            raise ValueError(f'line {row_no}: duplicate R4CASTMISS record {key}')
        seen.add(key)
        rows.append({'key': key, 'cause': cause, 'geo': geo, 'line': row_no})
    keys = [r['key'] for r in rows]
    if keys != [k for k in expected if k in seen]:
        raise ValueError('R4CASTMISS records are not the missing entries '
                         'in per-view cascade/ordinal order')
    for row in rows:
        lev = level_geometry.get((row['key'][0], row['key'][1], row['key'][3]))
        if lev is None or lev[:3] != row['geo']:
            raise ValueError(f"line {row['line']}: R4CASTMISS geometry differs from LEVELINV cast")
    line_no, t = cur.expect('R4CASTMISS end',
                            lambda t: t[:2] == ['R4CASTMISS', 'end'] and len(t) == 4)
    if num(t[2], line_no) != frame or num(t[3], line_no) != declared or declared != len(rows):
        raise ValueError(f'line {line_no}: R4CASTMISS end frame/count mismatch')
    if not cur.at_end():
        raise ValueError('extra R4CASTMISS records (duplicate block?)')
    return rows


def parse_dyn_row(row, row_no, kind):
    if kind == 'draw':
        if len(row) != 18 or row[2] not in ('pip', 'main'):
            raise ValueError(f'line {row_no}: malformed DYNINV draw record')
        view, cascade = row[2], 0
        ordinal = num(row[3], row_no)
        type_v, pass_v = num(row[4], row_no), num(row[5], row_no)
        count, base, start = num(row[6], row_no), num(row[7], row_no), num(row[8], row_no)
        lod_tok, xfp, dig, mat, obj, model = row[9], row[10], row[11], row[12], row[13], row[14]
        trans_toks = row[15:18]
    else:
        if len(row) != 19 or row[2] not in ('pip', 'main'):
            raise ValueError(f'line {row_no}: malformed DYNINV cast record')
        view = row[2]
        cascade = num(row[3], row_no)
        if cascade > 2:
            raise ValueError(f'line {row_no}: DYNINV cast cascade out of bounds')
        ordinal = num(row[4], row_no)
        type_v, pass_v = num(row[5], row_no), num(row[6], row_no)
        count, base, start = num(row[7], row_no), num(row[8], row_no), num(row[9], row_no)
        lod_tok, xfp, dig, mat, obj, model = \
            row[10], row[11], row[12], row[13], row[14], row[15]
        trans_toks = row[16:19]
    if not HEX8.match(lod_tok):
        raise ValueError(f'line {row_no}: invalid LOD bits {lod_tok!r}')
    lod_float = struct.unpack('<f', struct.pack('<I', int(lod_tok, 16)))[0]
    if not math.isfinite(lod_float):
        raise ValueError(f'line {row_no}: nonfinite LOD value from bits {lod_tok!r}')
    xfp = hex_or_unknown(xfp, row_no)
    dig = hex_or_unknown(dig, row_no)
    mat = uint_or_unknown(mat, row_no)
    obj = uint_or_unknown(obj, row_no)
    trans = [finite_float(tok, row_no) for tok in trans_toks]
    if model == 'unknown':
        if dig != 'unknown':
            raise ValueError(f'line {row_no}: unknown model with known digest')
    elif dig == 'unknown':
        raise ValueError(f'line {row_no}: known model with unknown digest')
    else:
        if len(model) > MODEL_MAX:
            raise ValueError(f'line {row_no}: model name exceeds stored length')
        # The printed digest is canonical: it covers the full original name.
        # Only a name that cannot be truncated is checked against it.
        if len(model) < MODEL_MAX and fnv1a(model) != int(dig, 16):
            raise ValueError(f'line {row_no}: model digest does not match model name')
    if not count:
        raise ValueError(f'line {row_no}: DYNINV index count must be nonzero')
    if start + count - 1 > MAX_U32:
        raise ValueError(f'line {row_no}: DYNINV index range overflows uint32')
    return {'kind': kind, 'view': view, 'cascade': cascade, 'ordinal': ordinal,
            'type': type_v, 'pass': pass_v, 'count': count, 'base': base,
            'start': start, 'lodBits': lod_tok, 'xfp': xfp, 'digest': dig,
            'model': model, 'material': mat, 'object': obj,
            'trans': trans, 'transToks': list(trans_toks), 'line': row_no}


def parse_dyninv(cur, frame, kind):
    line_no, t = cur.expect(f'DYNINV begin {kind}',
                            lambda t: t[:3] == ['DYNINV', 'begin', kind] and len(t) == 5)
    if num(t[3], line_no) != frame:
        raise ValueError(f'line {line_no}: DYNINV {kind} frame mismatch')
    declared = num(t[4], line_no)
    rows = []
    while True:
        row_no, row = cur.peek()
        if row is None or row[:2] == ['DYNINV', 'end']:
            break
        if len(row) < 2 or row[1] != kind:
            raise ValueError(f'line {row_no}: unexpected DYNINV record in {kind} block')
        cur.take(f'DYNINV {kind} record')
        rec = parse_dyn_row(row, row_no, kind)
        key = (rec['view'], rec['cascade'], rec['ordinal']) if kind == 'cast' \
            else (rec['view'], rec['ordinal'])
        if any(((r['view'], r['cascade'], r['ordinal']) if kind == 'cast'
                else (r['view'], r['ordinal'])) == key for r in rows):
            raise ValueError(f'line {row_no}: duplicate DYNINV {kind} record {key}')
        rows.append(rec)
    line_no, t = cur.expect(f'DYNINV end {kind}',
                            lambda t: t[:2] == ['DYNINV', 'end'] and len(t) == 5
                            and t[2] == kind)
    if num(t[3], line_no) != frame or num(t[4], line_no) != declared or declared != len(rows):
        raise ValueError(f'line {line_no}: DYNINV end {kind} frame/count mismatch')
    return rows


def identity_entry(rec):
    # Literal unknowns stay literal; the model digest token is the canonical
    # model identity (the printed name may be truncated at 63 chars).
    return [rec['kind'], rec['view'], rec['cascade'], rec['ordinal'], rec['type'],
            rec['pass'], rec['count'], rec['base'], rec['start'], rec['digest'],
            rec['material'], rec['object']]


def transform_entry(rec):
    return [rec['kind'], rec['view'], rec['cascade'], rec['ordinal'],
            rec['lodBits'], rec['xfp'], rec['transToks']]


def unknown_counts(rows):
    return {
        'type': sum(1 for r in rows if r['type'] == UNKNOWN_U32),
        'xfp': sum(1 for r in rows if r['xfp'] == 'unknown'),
        'model': sum(1 for r in rows if r['model'] == 'unknown'),
        'material': sum(1 for r in rows if r['material'] == 'unknown'),
        'object': sum(1 for r in rows if r['object'] == 'unknown'),
    }


def section(records_list):
    rows = [r for part in records_list for r in part]
    return {
        'count': len(rows),
        'identity_sha256': digest([identity_entry(r) for r in rows]),
        'transform_sha256': digest([transform_entry(r) for r in rows]),
        'unknowns': unknown_counts(rows),
    }


def analyze(lines):
    rows_all = list(records(lines))
    if not rows_all:
        raise ValueError('no R4DRAW/R4CAST/LEVELINV/DYNINV records found')
    frame, draw_scopes = parse_r4draw(stream(rows_all, 'R4DRAW'))
    level_cur = stream(rows_all, 'LEVELINV')
    parse_levelinv_draw(level_cur, frame, draw_scopes)
    cast_lists = parse_r4cast(stream(rows_all, 'R4CAST'), frame)
    level_geometry = parse_levelinv_cast(level_cur, frame, cast_lists)
    miss_rows = parse_castmiss(stream(rows_all, 'R4CASTMISS'), frame,
                               cast_lists, level_geometry)
    dyn_cur = stream(rows_all, 'DYNINV')
    dyn_draw = parse_dyninv(dyn_cur, frame, 'draw')
    dyn_cast = parse_dyninv(dyn_cur, frame, 'cast')
    if not dyn_cur.at_end():
        raise ValueError('extra DYNINV records (duplicate block?)')

    # Draw: exact cover of 'dynamic' fallbacks in dynamic scopes, pip then main.
    expected_draw = []
    for scope in draw_scopes:
        if scope['kind'] != 'dynamic':
            continue
        for ordinal, (kind, value) in enumerate(scope['entries']):
            if kind == 'fallback' and value == 'dynamic':
                expected_draw.append((scope['view'], ordinal))
    got_draw = [(r['view'], r['ordinal']) for r in dyn_draw]
    if got_draw != expected_draw:
        raise ValueError('DYNINV draw records do not cover each R4DRAW dynamic '
                         'fallback in submitted order')

    # Cast: exact cover of bit-1 R4CASTMISS rows, with matching geometry.
    bit1 = [r for r in miss_rows if r['cause'] & 1]
    expected_cast = [(r['key'][0], r['key'][1], r['key'][3]) for r in bit1]
    got_cast = [(r['view'], r['cascade'], r['ordinal']) for r in dyn_cast]
    if got_cast != expected_cast:
        raise ValueError('DYNINV cast records do not cover every R4CASTMISS '
                         'bit-1 missing fallback in per-view cascade/ordinal order')
    for rec, miss in zip(dyn_cast, bit1):
        if (rec['base'], rec['start'], rec['count']) != miss['geo']:
            raise ValueError(f"line {rec['line']}: DYNINV cast geometry differs "
                             'from R4CASTMISS/LEVELINV cast')
        lev = level_geometry[(rec['view'], rec['cascade'], rec['ordinal'])]
        if lev[3] != 'unk':
            raise ValueError(f"line {rec['line']}: LEVELINV cast range for a "
                             'R4CASTMISS bit-1 row must be unk')

    draw_sections = {}
    for view in ('pip', 'main'):
        draw_sections[view] = section([[r for r in dyn_draw if r['view'] == view]])
    cast_sections = []
    for view, cascade in CAST_LISTS:
        part = section([[r for r in dyn_cast
                         if r['view'] == view and r['cascade'] == cascade]])
        part['view'], part['cascade'] = view, cascade
        cast_sections.append(part)
    return {
        'frame': frame,
        'draw': section([dyn_draw]),
        'cast': section([dyn_cast]),
        'draw_views': draw_sections,
        'cast_cascades': cast_sections,
        'castmiss': {'count': len(miss_rows),
                     'bit1': len(bit1),
                     'without_bit1': len(miss_rows) - len(bit1)},
    }


def compare(left, right):
    diffs = []
    if left.get('frame') != right.get('frame'):
        diffs.append('frame differs')
    for name in ('draw', 'cast'):
        for key in ('count', 'identity_sha256', 'transform_sha256'):
            if left[name][key] != right[name][key]:
                diffs.append(f'{name} {key} differs')
        if left[name]['unknowns'] != right[name]['unknowns']:
            diffs.append(f'{name} unknown identity counts differ')
    for view in ('pip', 'main'):
        for key in ('count', 'identity_sha256', 'transform_sha256'):
            if left['draw_views'][view][key] != right['draw_views'][view][key]:
                diffs.append(f'draw {view} {key} differs')
    for a, b in zip(left['cast_cascades'], right['cast_cascades']):
        for key in ('count', 'identity_sha256', 'transform_sha256'):
            if a[key] != b[key]:
                diffs.append(f"cast {a['view']} {a['cascade']} {key} differs")
    if left.get('castmiss') != right.get('castmiss'):
        diffs.append('castmiss counts differ')
    return diffs


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('pair', type=Path, nargs='?', default=None,
                        help='optional second log; fail on any difference')
    parser.add_argument('--output', type=Path, default=None,
                        help='also write the JSON report to this file')
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream_file:
            result = analyze(stream_file)
        report = result
        if args.pair is not None:
            with args.pair.open(encoding='utf-8') as stream_file:
                other = analyze(stream_file)
            diffs = compare(result, other)
            report = {'match': not diffs, 'differences': diffs,
                      'first': result, 'second': other}
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    text = json.dumps(report, indent=2)
    if args.output is not None:
        try:
            args.output.write_text(text + '\n', encoding='utf-8')
        except OSError as error:
            print(f'error: {error}', file=sys.stderr)
            return 1
    print(text)
    return 0 if args.pair is None or report['match'] else 1


if __name__ == '__main__':
    sys.exit(main())

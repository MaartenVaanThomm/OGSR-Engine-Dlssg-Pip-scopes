"""Validate LEVELINV draw/caster inventories against the R4DRAW/R4CAST streams."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import sys

MAX_U32 = 0xFFFFFFFF
REASONS = {'dynamic', 'instanced', 'missing', 'unsupported', 'nonindexed', 'bounds', 'accumulation'}
TYPE_SIZES = {'f1': 4, 'f2': 8, 'f3': 12, 'f4': 16, 'c4u8': 4, 'u4': 4, 's2': 4, 's4': 8,
              'u4n': 4, 's2n': 4, 's4n': 8, 'us2n': 4, 'us4n': 8, 'udec3': 4, 'dec3n': 4,
              'h2': 4, 'h4': 8}
USAGES = {'unk', 'pos', 'bw', 'bi', 'nrm', 'psz', 'tex', 'tan', 'bin', 'tess', 'post',
          'col', 'fog', 'dep', 'smp'}
ELEMENT = re.compile(r'^s(\d+):o(\d+):([a-z0-9]+):([a-z]+)(\d+)$')
DRAW_SCOPES = [('pip', 'static'), ('pip', 'dynamic'), ('main', 'static'), ('main', 'dynamic')]
CAST_LISTS = [('pip', 0), ('pip', 1), ('pip', 2), ('main', 0), ('main', 1), ('main', 2)]


def digest(entries):
    data = json.dumps(entries, separators=(',', ':'), ensure_ascii=True).encode('ascii')
    return hashlib.sha256(data).hexdigest()


def num(token, line_no, allow_dash=False):
    if allow_dash and token == '-':
        return None
    if not token.isdigit() or int(token) > MAX_U32:
        raise ValueError(f'line {line_no}: invalid uint32 {token!r}')
    return int(token)


def records(lines):
    """Yield (line_no, tokens) for the four tags; reject error markers outright."""
    for line_no, line in enumerate(lines, 1):
        match = re.search(r'\b(LEVELINV|R4DRAW|R4CAST)\b', line)
        if not match:
            continue
        tokens = line[match.start():].split()
        if len(tokens) > 1 and tokens[1] == 'error':
            raise ValueError(f'line {line_no}: {tokens[0]} error record')
        yield line_no, tokens


def parse_tail(tokens, line_no):
    """Parse the 15 describe() tail tokens after the LEVELINV prefix fields."""
    if len(tokens) != 15:
        raise ValueError(f'line {line_no}: inventory tail needs 15 fields, got {len(tokens)}')
    (level, typ, shader, gset, vb, ib, base_v, start_i, count,
     lod, lod_count, win_off, win_verts, win_tris, rng) = tokens
    if rng not in ('ok', 'bad', 'unk'):
        raise ValueError(f'line {line_no}: invalid range token {rng!r}')
    tail = {'level': num(level, line_no, True), 'type': num(typ, line_no, True),
            'shader': num(shader, line_no, True), 'set': gset,
            'vb': num(vb, line_no, True), 'ib': num(ib, line_no, True),
            'baseV': num(base_v, line_no), 'startI': num(start_i, line_no),
            'count': num(count, line_no), 'lod': num(lod, line_no, True),
            'lodCount': num(lod_count, line_no, True),
            'winOff': num(win_off, line_no, True), 'winVerts': num(win_verts, line_no, True),
            'winTris': num(win_tris, line_no, True), 'range': rng}
    lod_fields = [tail[k] is not None for k in ('lod', 'lodCount')]
    win_fields = [tail[k] is not None for k in ('winOff', 'winVerts', 'winTris')]
    if any(lod_fields) != all(lod_fields) or any(win_fields) != all(win_fields):
        raise ValueError(f'line {line_no}: partial LOD/window fields')
    if any(lod_fields) != any(win_fields):
        raise ValueError(f'line {line_no}: LOD fields without window fields (or vice versa)')
    return tail


def parse_layout(token, line_no):
    if token.endswith(';truncated'):
        # A truncated description cannot be compared exactly; refuse it rather
        # than silently hashing/comparing a partial layout.
        raise ValueError(f'line {line_no}: truncated vertex layout')
    elements = []
    for part in token.split(';'):
        match = ELEMENT.match(part)
        if not match:
            raise ValueError(f'line {line_no}: malformed vertex element {part!r}')
        stream, offset, typ, usage, index = match.groups()
        if typ not in TYPE_SIZES:
            raise ValueError(f'line {line_no}: unknown element type {typ!r}')
        if usage not in USAGES:
            raise ValueError(f'line {line_no}: unknown element usage {usage!r}')
        # Keep type and usage verbatim: a same-size substitution (e.g. c4u8/nrm
        # vs u4/pos) must change the buffer digest, not collapse to byte size.
        elements.append((int(stream), int(offset), typ, usage, int(index), TYPE_SIZES[typ]))
    if not elements or len(elements) > 32:
        raise ValueError(f'line {line_no}: vertex layout element count out of range')
    return elements


def buffer_entries(buffers):
    """Stable exact buffer description: sizes, strides and full layouts."""
    entries = []
    for gset in ('n', 'x'):
        book = buffers.get(gset, {'vb': {}, 'ib': {}})
        vbs = [[vb_id, book['vb'][vb_id]['vertexCount'], book['vb'][vb_id]['stride'],
                [list(el[:5]) for el in book['vb'][vb_id]['layout']]]
               for vb_id in sorted(book['vb'])]
        ibs = [[ib_id, book['ib'][ib_id]] for ib_id in sorted(book['ib'])]
        entries.append([gset, vbs, ibs])
    return entries


def shader_entries(shaders):
    """Stable shader id -> name (material metadata) description."""
    return [[shader_id, shaders[shader_id]] for shader_id in sorted(shaders)]


class Cursor:
    def __init__(self, stream):
        self.rows = list(stream)
        self.pos = 0

    def peek(self):
        return self.rows[self.pos] if self.pos < len(self.rows) else (None, None)

    def take(self, where):
        line_no, tokens = self.peek()
        if tokens is None:
            raise ValueError(f'truncated inventory: expected {where}, reached end of log')
        self.pos += 1
        return line_no, tokens

    def expect(self, where, ok):
        line_no, tokens = self.take(where)
        if not ok(tokens):
            raise ValueError(f'line {line_no}: expected {where}, got {" ".join(tokens)}')
        return line_no, tokens

    def at_end(self):
        return self.pos >= len(self.rows)


# GPT-6.3 Astra (Codex) — preview logs contain only main scopes and cascades.
# Require explicit opt-in so missing PiP records still fail a full capture.
def parse_r4draw(cur, main_only=False):
    line_no, t = cur.expect('R4DRAW begin', lambda t: t[:2] == ['R4DRAW', 'begin'] and len(t) == 3)
    frame = num(t[2], line_no)
    scopes = []
    for view, kind in (DRAW_SCOPES[2:] if main_only else DRAW_SCOPES):
        line_no, t = cur.expect(f'R4DRAW scope {view} {kind}',
                                lambda t: t[:4] == ['R4DRAW', 'scope', view, kind] and len(t) == 5)
        submitted = num(t[4], line_no)
        entries = []
        while True:
            row_no, row = cur.peek()
            if row is None or row[:2] == ['R4DRAW', 'scope'] or row[:2] == ['R4DRAW', 'end']:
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
        scopes.append({'view': view, 'kind': kind, 'submitted': submitted, 'entries': entries})
    line_no, t = cur.expect('R4DRAW end', lambda t: t[:2] == ['R4DRAW', 'end'] and len(t) == 4)
    if num(t[2], line_no) != frame or num(t[3], line_no) != sum(s['submitted'] for s in scopes):
        raise ValueError(f'line {line_no}: R4DRAW end frame/total mismatch')
    return frame, scopes


def parse_buffers(cur, kind):
    buffers = {}
    shaders = {}
    while True:
        row_no, row = cur.peek()
        if row is None:
            raise ValueError(f'truncated inventory: expected LEVELINV end {kind}, reached end of log')
        if row[:2] == ['LEVELINV', 'shader']:
            cur.take('LEVELINV shader')
            if len(row) != 4:
                raise ValueError(f'line {row_no}: malformed LEVELINV shader')
            shader_id = num(row[2], row_no)
            if not shader_id or shader_id in shaders or not row[3] or row[3] == '-':
                raise ValueError(f'line {row_no}: duplicate/invalid shader id or missing shader name')
            shaders[shader_id] = row[3]
        elif row[:2] == ['LEVELINV', 'end']:
            break
        elif kind == 'draw' and row[:2] == ['LEVELINV', 'buffers']:
            break
        else:
            raise ValueError(f'line {row_no}: unexpected record inside LEVELINV {kind} block')
    if kind == 'draw':
        for gset in ('n', 'x'):
            line_no, t = cur.expect(f'LEVELINV buffers {gset}',
                                    lambda t: t[:3] == ['LEVELINV', 'buffers', gset] and len(t) == 5)
            vb_count, ib_count = num(t[3], line_no), num(t[4], line_no)
            vbs = {}
            for _ in range(vb_count):
                row_no, row = cur.expect('LEVELINV vb', lambda t: t[:2] == ['LEVELINV', 'vb'])
                if len(row) != 7 or row[2] != gset:
                    raise ValueError(f'line {row_no}: malformed LEVELINV vb')
                vb_id = num(row[3], row_no)
                if vb_id != len(vbs):
                    raise ValueError(f'line {row_no}: vb ids out of order')
                vertex_count, stride = num(row[4], row_no), num(row[5], row_no)
                if not vertex_count or not stride:
                    raise ValueError(f'line {row_no}: vb vertexCount/stride must be nonzero')
                elements = parse_layout(row[6], row_no)
                spans = {}
                for stream, offset, _typ, _usage, _index, size in elements:
                    if offset + size > stride:
                        raise ValueError(f'line {row_no}: element exceeds stride')
                    spans.setdefault(stream, []).append((offset, offset + size))
                for stream_spans in spans.values():
                    stream_spans.sort()
                    for (_, end), (start, _) in zip(stream_spans, stream_spans[1:]):
                        if start < end:
                            raise ValueError(f'line {row_no}: overlapping vertex elements')
                vbs[vb_id] = {'vertexCount': vertex_count, 'stride': stride, 'layout': elements}
            ibs = {}
            for _ in range(ib_count):
                row_no, row = cur.expect('LEVELINV ib', lambda t: t[:2] == ['LEVELINV', 'ib'])
                if len(row) != 5 or row[2] != gset:
                    raise ValueError(f'line {row_no}: malformed LEVELINV ib')
                ib_id = num(row[3], row_no)
                if ib_id != len(ibs):
                    raise ValueError(f'line {row_no}: ib ids out of order')
                count = num(row[4], row_no)
                if not count:
                    raise ValueError(f'line {row_no}: ib indexCount must be nonzero')
                ibs[ib_id] = count
            buffers[gset] = {'vb': vbs, 'ib': ibs}
    return shaders, buffers


def validate_tail(tail, buffers, line_no, visual_count=None):
    if tail['range'] == 'bad':
        raise ValueError(f'line {line_no}: range reported bad')
    # A known level id is a chunk index into the level visuals chunk, whose
    # size the LEVELINV begin line prints; it must lie inside that range.
    # Applies even on unk rows, where level (unlike buffers) may be known.
    if visual_count is not None and tail['level'] is not None and tail['level'] >= visual_count:
        raise ValueError(f'line {line_no}: level id {tail["level"]} outside visual count {visual_count}')
    if tail['range'] == 'unk':
        # Unknown identity: no buffer set may be claimed from transient data.
        if tail['set'] != '-' or tail['vb'] is not None or tail['ib'] is not None:
            raise ValueError(f'line {line_no}: unknown range claims a buffer identity')
        if tail['lod'] is not None:
            raise ValueError(f'line {line_no}: unknown range claims LOD/window identity')
        return
    if tail['set'] not in buffers:
        raise ValueError(f'line {line_no}: range ok with invalid buffer set {tail["set"]!r}')
    if tail['vb'] is None or tail['ib'] is None or tail['level'] is None:
        raise ValueError(f'line {line_no}: range ok with unknown identity fields')
    book = buffers[tail['set']]
    if tail['vb'] not in book['vb'] or tail['ib'] not in book['ib']:
        raise ValueError(f'line {line_no}: vb/ib id outside buffer records')
    if tail['startI'] + tail['count'] > book['ib'][tail['ib']]:
        raise ValueError(f'line {line_no}: index range exceeds ib record')
    vertex_count = book['vb'][tail['vb']]['vertexCount']
    if tail['baseV'] >= vertex_count:
        raise ValueError(f'line {line_no}: baseV outside vb record')
    if tail['lod'] is not None:
        if not (0 <= tail['lod'] < tail['lodCount']):
            raise ValueError(f'line {line_no}: lodId outside lodCount')
        if tail['count'] != tail['winTris'] * 3:
            raise ValueError(f'line {line_no}: count != windowTris*3')
        if tail['baseV'] + tail['winVerts'] > vertex_count:
            raise ValueError(f'line {line_no}: LOD window exceeds vb record')
        if not tail['winTris'] or not tail['winVerts']:
            raise ValueError(f'line {line_no}: empty LOD window')


def identity_entry(reason, tail):
    # Unknown rows contribute only their explicit fallback reason: raw offsets of
    # transient/dynamic buffers (e.g. accumulation ring) identify nothing durable.
    if tail['range'] == 'unk':
        return [reason, 'unknown']
    return [reason, tail['level'], tail['type'], tail['shader'], tail['set'], tail['vb'],
            tail['ib'], tail['baseV'], tail['startI'], tail['count'], tail['lod'],
            tail['lodCount'], tail['winOff'], tail['winVerts'], tail['winTris'], 'ok']


def parse_levelinv_draw(cur, frame, draw_scopes, buffers_out):
    line_no, t = cur.expect('LEVELINV begin draw',
                            lambda t: t[:3] == ['LEVELINV', 'begin', 'draw'] and len(t) == 5)
    if num(t[3], line_no) != frame:
        raise ValueError(f'line {line_no}: LEVELINV draw frame mismatch')
    visual_count = num(t[4], line_no)
    if not visual_count:
        raise ValueError(f'line {line_no}: LEVELINV draw visual count must be nonzero')
    static = [s for s in draw_scopes if s['kind'] == 'static']
    views = {}
    for scope in static:
        entries = []
        for ordinal, (kind, value) in enumerate(scope['entries']):
            row_no, row = cur.take('LEVELINV draw row')
            if row[:2] != ['LEVELINV', 'draw'] or len(row) != 22 or row[2] != scope['view']:
                raise ValueError(f'line {row_no}: malformed LEVELINV draw row (truncated?)')
            if num(row[3], row_no) != ordinal:
                raise ValueError(f'line {row_no}: draw ordinal mismatch')
            visual, reason, pass_index = num(row[4], row_no), row[5], num(row[6], row_no)
            if reason not in REASONS | {'ok'}:
                raise ValueError(f'line {row_no}: unknown draw reason {reason!r}')
            tail = parse_tail(row[7:], row_no)
            if kind == 'draw':
                if reason != 'ok' or visual != value[0] or pass_index != value[5]:
                    raise ValueError(f'line {row_no}: draw record does not align with R4DRAW')
            else:
                if reason != value or visual != 0:
                    raise ValueError(f'line {row_no}: fallback record does not align with R4DRAW')
            if reason == 'ok' and tail['range'] != 'ok':
                raise ValueError(f'line {row_no}: ok draw without ok range')
            if tail['range'] == 'unk' and reason == 'ok':
                raise ValueError(f'line {row_no}: unknown identity on ok draw')
            entries.append({'line': row_no, 'reason': reason, 'tail': tail})
        views[scope['view']] = entries
    shaders, buffers = parse_buffers(cur, 'draw')
    buffers_out.update(buffers)
    for view_entries in views.values():
        for entry in view_entries:
            validate_tail(entry['tail'], buffers, entry['line'], visual_count)
            shader = entry['tail']['shader']
            if entry['tail']['range'] == 'ok' and shader is not None and shader not in shaders:
                raise ValueError(f"line {entry['line']}: shader id not in shader records")
    used = {e['tail']['shader'] for v in views.values() for e in v
            if e['tail']['range'] == 'ok' and e['tail']['shader'] is not None}
    if used != set(shaders):
        raise ValueError('LEVELINV draw shader records do not match used shader ids')
    line_no, t = cur.expect('LEVELINV end draw',
                            lambda t: t[:3] == ['LEVELINV', 'end', 'draw'] and len(t) == 5)
    total = sum(scope['submitted'] for scope in static)
    if num(t[3], line_no) != frame or num(t[4], line_no) != total:
        raise ValueError(f'line {line_no}: LEVELINV draw end frame/total mismatch')
    return views, shaders, visual_count


def parse_r4cast(cur, frame, main_only=False):
    line_no, t = cur.expect('R4CAST begin', lambda t: t[:2] == ['R4CAST', 'begin'] and len(t) == 3)
    if num(t[2], line_no) != frame:
        raise ValueError(f'line {line_no}: R4CAST frame mismatch')
    lists = []
    for view, cascade in (CAST_LISTS[3:] if main_only else CAST_LISTS):
        line_no, t = cur.expect(f'R4CAST list {view} {cascade}',
                                lambda t: t[:4] == ['R4CAST', 'list', view, str(cascade)] and len(t) == 6)
        generation, submitted = num(t[4], line_no), num(t[5], line_no)
        entries = []
        while True:
            row_no, row = cur.peek()
            if row is None or row[:2] == ['R4CAST', 'list'] or row[:2] == ['R4CAST', 'end']:
                break
            cur.take('R4CAST record')
            if row[:2] == ['R4CAST', 'draw'] and len(row) == 13:
                values = [num(x, row_no) for x in row[2:]]
                if any(v == 0 for v in values[:5]) or not (1 <= values[6] <= 5) or not values[8]:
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
    line_no, t = cur.expect('R4CAST end', lambda t: t[:2] == ['R4CAST', 'end'] and len(t) == 4)
    if num(t[2], line_no) != frame or num(t[3], line_no) != sum(x['submitted'] for x in lists):
        raise ValueError(f'line {line_no}: R4CAST end frame/total mismatch')
    return lists


def parse_levelinv_cast(cur, frame, cast_lists, buffers, draw_shaders, draw_visual_count):
    line_no, t = cur.expect('LEVELINV begin cast',
                            lambda t: t[:3] == ['LEVELINV', 'begin', 'cast'] and len(t) == 5)
    if num(t[3], line_no) != frame:
        raise ValueError(f'line {line_no}: LEVELINV cast frame mismatch')
    visual_count = num(t[4], line_no)
    if visual_count != draw_visual_count:
        raise ValueError(f'line {line_no}: LEVELINV cast visual count {visual_count} '
                         f'differs from draw visual count {draw_visual_count}')
    cascades = {}
    for lst in cast_lists:
        entries = []
        for ordinal, (kind, value) in enumerate(lst['entries']):
            row_no, row = cur.take('LEVELINV cast row')
            if (row[:2] != ['LEVELINV', 'cast'] or len(row) != 23 or row[2] != lst['view']
                    or num(row[3], row_no) != lst['cascade']
                    or num(row[4], row_no) != lst['generation']):
                raise ValueError(f'line {row_no}: malformed LEVELINV cast row (truncated?)')
            if num(row[5], row_no) != ordinal:
                raise ValueError(f'line {row_no}: cast ordinal mismatch')
            reason, pass_index = row[6], num(row[7], row_no)
            if reason not in REASONS | {'ok'}:
                raise ValueError(f'line {row_no}: unknown cast reason {reason!r}')
            tail = parse_tail(row[8:], row_no)
            if kind == 'draw':
                if reason != 'ok' or pass_index != value[10]:
                    raise ValueError(f'line {row_no}: cast record does not align with R4CAST')
                if (tail['baseV'], tail['startI'], tail['count']) != (value[7], value[8], value[9]):
                    raise ValueError(f'line {row_no}: cast range differs from R4CAST draw')
            elif reason != value:
                raise ValueError(f'line {row_no}: fallback record does not align with R4CAST')
            if reason == 'ok' and tail['range'] != 'ok':
                raise ValueError(f'line {row_no}: ok cast without ok range')
            validate_tail(tail, buffers, row_no, visual_count)
            if kind == 'draw' and tail['range'] == 'ok':
                stride = buffers[tail['set']]['vb'][tail['vb']]['stride']
                if stride != value[5]:
                    raise ValueError(f'line {row_no}: cast stride differs from vb record')
            entries.append({'line': row_no, 'reason': reason, 'tail': tail})
        cascades[(lst['view'], lst['cascade'])] = entries
    shaders, _ = parse_buffers(cur, 'cast')
    used = {e['tail']['shader'] for v in cascades.values() for e in v
            if e['tail']['range'] == 'ok' and e['tail']['shader'] is not None}
    if used != set(shaders):
        raise ValueError('LEVELINV cast shader records do not match used shader ids')
    # The draw block legitimately uses a subset of cast shaders, so the sets
    # need not be equal; but an id printed in both must carry the same name
    # (material metadata) in both blocks.
    for shader_id, name in shaders.items():
        if shader_id in draw_shaders and draw_shaders[shader_id] != name:
            raise ValueError(f'LEVELINV shader id {shader_id} name differs between draw and cast blocks')
    merged_shaders = dict(draw_shaders)
    merged_shaders.update(shaders)
    line_no, t = cur.expect('LEVELINV end cast',
                            lambda t: t[:3] == ['LEVELINV', 'end', 'cast'] and len(t) == 5)
    if num(t[3], line_no) != frame or num(t[4], line_no) != sum(x['submitted'] for x in cast_lists):
        raise ValueError(f'line {line_no}: LEVELINV cast end frame/total mismatch')
    return cascades, merged_shaders


def fallback_counts(entries):
    counts = {}
    for entry in entries:
        if entry['reason'] != 'ok':
            counts[entry['reason']] = counts.get(entry['reason'], 0) + 1
    return counts


def analyze(lines, main_only=False):
    cur = Cursor(records(lines))
    if cur.at_end():
        raise ValueError('no R4DRAW/LEVELINV records found')
    frame, draw_scopes = parse_r4draw(cur, main_only)
    buffers = {}
    draw_views, draw_shaders, visual_count = parse_levelinv_draw(cur, frame, draw_scopes, buffers)
    cast_lists = parse_r4cast(cur, frame, main_only)
    cast_views, shaders = parse_levelinv_cast(cur, frame, cast_lists, buffers,
                                              draw_shaders, visual_count)
    if not cur.at_end():
        raise ValueError('extra records after LEVELINV cast end (duplicate block?)')

    # Dynamic scopes have no LEVELINV rows. Track reasons in submission
    # sequence separately per view: an aggregate count alone would let a
    # fallback moved from pip to main (or reordered) pass a pair comparison.
    dynamic_views = {}
    dynamic_fallbacks = {}
    for scope in draw_scopes:
        if scope['kind'] != 'dynamic':
            continue
        reasons = []
        for kind, value in scope['entries']:
            if kind != 'fallback':
                raise ValueError('dynamic scope contains a draw record without LEVELINV accounting')
            reasons.append(value)
            dynamic_fallbacks[value] = dynamic_fallbacks.get(value, 0) + 1
        dynamic_views[scope['view']] = reasons

    views = []
    for view in (('main',) if main_only else ('pip', 'main')):
        entries = draw_views[view]
        views.append({'view': view,
                      'submitted': draw_scopes[0]['submitted'] if view == 'pip' else draw_scopes[-2]['submitted'],
                      'fallbacks': fallback_counts(entries),
                      'unknown': sum(1 for e in entries if e['tail']['range'] == 'unk'),
                      'order_sha256': digest([identity_entry(e['reason'], e['tail']) for e in entries])})
    cascades = []
    for view, cascade in (CAST_LISTS[3:] if main_only else CAST_LISTS):
        entries = cast_views[(view, cascade)]
        lst = next(x for x in cast_lists if x['view'] == view and x['cascade'] == cascade)
        cascades.append({'view': view, 'cascade': cascade, 'generation': lst['generation'],
                         'submitted': lst['submitted'], 'fallbacks': fallback_counts(entries),
                         'unknown': sum(1 for e in entries if e['tail']['range'] == 'unk'),
                         'order_sha256': digest([identity_entry(e['reason'], e['tail']) for e in entries])})
    return {'frame': frame, 'visual_count': visual_count,
            'views': views, 'cascades': cascades,
            'dynamic_fallbacks': dynamic_fallbacks,
            'dynamic_views': dynamic_views,
            'shaders': {'count': len(shaders), 'sha256': digest(shader_entries(shaders))},
            'buffers_sha256': digest(buffer_entries(buffers)),
            'buffers': {gset: {'vb': len(book['vb']), 'ib': len(book['ib'])}
                        for gset, book in buffers.items()}}


def compare(left, right):
    diffs = []
    if left.get('frame') != right.get('frame'):
        diffs.append('frame differs')
    if left.get('visual_count') != right.get('visual_count'):
        diffs.append('visual count differs')
    if left.get('shaders') != right.get('shaders'):
        diffs.append('shader id/name records differ')
    if left.get('buffers_sha256') != right.get('buffers_sha256'):
        diffs.append('buffer sizes/layouts differ')
    for view in ('pip', 'main'):
        a = (left.get('dynamic_views') or {}).get(view)
        b = (right.get('dynamic_views') or {}).get(view)
        if a != b:
            diffs.append(f'dynamic fallback sequence for view {view} differs')
    if len(left['views']) != len(right['views']) or len(left['cascades']) != len(right['cascades']):
        diffs.append('view or cascade count differs')
    for a, b in zip(left['views'], right['views']):
        for key in ('view', 'submitted', 'fallbacks', 'unknown', 'order_sha256'):
            if a[key] != b[key]:
                diffs.append(f"draw view {a['view']} {key} differs")
    for a, b in zip(left['cascades'], right['cascades']):
        for key in ('view', 'cascade', 'submitted', 'fallbacks', 'unknown', 'order_sha256'):
            if a[key] != b[key]:
                diffs.append(f"cascade {a['view']} {a['cascade']} {key} differs")
    if left['dynamic_fallbacks'] != right['dynamic_fallbacks']:
        diffs.append('dynamic fallbacks differ')
    if left['buffers'] != right['buffers']:
        diffs.append('buffer record counts differ')
    return diffs


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--pair', type=Path, default=None,
                        help='second log; fail on any order/fallback mismatch')
    parser.add_argument('--main-only', action='store_true', help='require one main view and its three shadow cascades')
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, main_only=args.main_only)
        if args.pair is None:
            print(json.dumps(result, indent=2))
            return 0
        with args.pair.open(encoding='utf-8') as stream:
            other = analyze(stream, main_only=args.main_only)
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    diffs = compare(result, other)
    report = {'match': not diffs, 'differences': diffs, 'first': result, 'second': other}
    print(json.dumps(report, indent=2))
    return 0 if not diffs else 1


if __name__ == '__main__':
    sys.exit(main())

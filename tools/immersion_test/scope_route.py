"""Build capture routes from Phase 5 fixtures. Durations are in 10 ms replay ticks."""

import argparse
from pathlib import Path

SWEEP = [
    ('still', 'wait 1000'),
    ('pan', 'mouse_smooth 600 0 1000'),
    ('reverse', 'mouse_smooth -600 0 1000'),
    ('vertical', 'mouse_smooth 0 -300 600\nmouse_smooth 0 300 600'),
    ('flick', 'mouse 400 0 100\nwait 400\nmouse -400 0 100\nwait 400'),
    ('recover', 'wait 800'),
]
WALK = [
    ('forward', 'action forward down\nwait 1000\naction forward up'),
    ('strafe', 'action lstrafe down\nwait 600\naction lstrafe up'),
    ('return', 'action rstrafe down\nwait 600\naction rstrafe up'),
    ('back', 'action back down\nwait 1000\naction back up'),
    ('stop', 'wait 800'),
]


def zoom_steps(direction):
    return (f'cmd scope_wheel {direction}\nwait 100\n' * 32).strip()


ZOOM = [('increase', zoom_steps('up')), ('decrease', zoom_steps('down'))]
CYCLES = (
    'action wpn_zoom down\nwait 50\naction wpn_zoom up\nwait 500\n'
    'action crouch down\naction wpn_zoom down\nwait 900\naction wpn_zoom up\n'
    'wait 600\naction crouch up\nwait 500\n'
)


def route(fixture, traverse=False, zoom=False, cycles=False):
    header = '\n'.join(fixture.splitlines()[:5]) + '\n'
    if not header.startswith('# fixture ') or not header.splitlines()[4].startswith('cmd scope_fixture '):
        raise ValueError('Expected a generated Phase 5 fixture')
    script = header + 'wait 500\naction wpn_zoom down\nwait 1500\n'
    for name, commands in SWEEP + (WALK if traverse else []) + (ZOOM if zoom else []):
        script += f'marker seg:{name}\n{commands}\n'
    script += 'marker seg_end\naction wpn_zoom up\nwait 1500\n'
    return script + (CYCLES * 2 if cycles else '') + 'quit\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--traverse', action='store_true')
    parser.add_argument('--zoom', action='store_true')
    parser.add_argument('--cycles', action='store_true')
    args = parser.parse_args()
    with args.output.open('x', encoding='ascii') as out:
        out.write(route(args.fixture.read_text(encoding='ascii'), args.traverse, args.zoom, args.cycles))


def schedule(script):
    """Expand generated commands into (segment, marker, held actions) by play frame."""
    segment = marker = ''
    held = []
    ticks = []
    for line in script.splitlines():
        op, *args = line.split()
        if op == 'marker':
            (marker,) = args
            segment = marker[4:] if marker.startswith('seg:') else ''
        elif op == 'action':
            name, state = args
            (held.append if state == 'down' else held.remove)(name)
        elif op in ('wait', 'mouse_smooth', 'mouse', 'quit'):
            count = 1 if op == 'quit' else int(args[-1]) // 10
            for _ in range(count):
                ticks.append((segment, marker, '+'.join(held)))
                marker = ''
    return ticks

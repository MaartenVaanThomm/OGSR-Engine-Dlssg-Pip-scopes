"""Result of the V6 options run, per entry, from the game log.
usage: check_v6_options.py <game.log> <exit.txt> <part A|B1|B2> <ltx>...
       check_v6_options.py --pins <expected list> <file>...
The log must hold every entry of the part, in order, each with every command, load, key and restore of the
options script (the ltx files are the ones the run was made with). A change opens a window that lasts until
the next one. A window "draws" when a world frame is presented in its second half.
Exit 0 only if: no entry is missing or short; no validation message (check_validation.py); no refused frame
except the ones in ALLOWED_DROPS; no gap between presented world frames over PLAY_GAP, or over RECOVERY when a
load or vid_restart lies in it; no error line; the run reached "N7OPT done" with exit 0.
--pins: exit 0 only if every file's SHA-256 stands in the list ("hash *path" lines) under its own path.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
"""
import hashlib
import re
import sys
from datetime import datetime
from pathlib import Path

sys.dont_write_bytecode = True
import check_validation
import make_v6_options_script as maker

MARK = re.compile(r'N7OPT (entry|set|load|loaded|key|done)\b ?(\S*) ?(.*)')
WORLD = 'R5VK world presented '
APPEAR = re.compile(r'R5VK collect NOT DRAWN (\S+)$')
STOP = re.compile(r'R5VK collect DRAWN AGAIN (\S+)$')
# A dropped view: the collector's refusal, or the module's. The engine writes a row when the token changes, so a
# drop stands until the next presented world frame.
FAIL = re.compile(r'(?:result=FAIL|collect submit dropped) .*token=(\S+) .*fatal=(\d)')
ERROR = re.compile(r'LEVELIVE error|LEVELUI error(?! incomplete_selection 0 of 3)|! R5VK|fatal=1')
PLAY_GAP = 3.0   # seconds; the longest gap of the preview runs A and B1 outside a drop or load was 1.7 s
RECOVERY = 30.0  # seconds for a load or a vid_restart
# The names the gate passes with drops=true (vk_refused::terrainRefusal; vk_level_backend.cpp refusedSetting has
# no other), at vulkan-n7-v6-d 4447fede5. They need high terrain loaded, which only parallax_at_load does. The
# picture must come back. Every other refusal fails; a name first seen in a run is reported, not added here.
ALLOWED_DROPS = {'parallax_at_load': {'terrain_parallax', 'terrain_parallax_reload'}}


def expected(part, values):
    """[(entry, [window text, ...])] the options script of this part logs."""
    out = []
    for kind, text, _ in maker.steps(part, values):
        if kind == 'mark':
            out.append((text, []))
        elif not out or kind == 'quit':
            continue
        elif kind in ('cmd', 'vid'):
            out[-1][1].append(f'set {text}')
        elif kind == 'load':
            out[-1][1].extend(['load', 'loaded'])
        elif kind == 'key':
            out[-1][1].append(f'key {text}')
    return out


def stamp(line):
    try:
        return datetime.strptime(line[1:line.index(']')], '%d.%m.%y %H:%M:%S.%f')
    except ValueError:
        return None


def parse(lines):
    """Returns (entries in order, done, faults outside the entries). An entry is a list of windows."""
    entries, order, window, active, done, faults, last = {}, [], None, set(), False, [], None
    shown, recovering, dropping = None, False, set()  # the last presented frame and what lies since it
    entry = ''

    def gap(when):
        limit = RECOVERY if recovering else PLAY_GAP
        if dropping and dropping <= ALLOWED_DROPS.get(entry, set()):
            limit = RECOVERY
        if shown and when and (when - shown).total_seconds() > limit:
            faults.append(f'{entry or "start"}: no world frame for {(when - shown).total_seconds():.1f} s')

    for line in lines:
        when = stamp(line) or last
        last = when
        if m := MARK.search(line):
            kind, name, rest = m.groups()
            if kind == 'done':
                gap(when)
                shown = None
                done, window = True, None
                continue
            if kind == 'entry':
                order.append(name)
                entries[name] = []
                window, entry = None, name
                continue
            if name not in entries:
                continue
            if window is not None:
                window['end'] = when
            window = {'what': f'{kind} {rest}'.strip(), 'start': when, 'end': when, 'world': [], 'names': set(active),
                      'drops': set(dropping), 'errors': []}
            entries[name].append(window)
            recovering = recovering or kind in ('load', 'loaded') or rest == 'vid_restart'
            continue
        if m := APPEAR.search(line):
            active.add(m[1])
        elif m := STOP.search(line):
            active.discard(m[1])
        if (m := FAIL.search(line)) and m[2] == '0':
            dropping.add(m[1])
        if WORLD in line:
            gap(when)
            shown, recovering, dropping = when, False, set()
        if window is None:
            if (FAIL.search(line) or ERROR.search(line)) and not done:
                faults.append(line.strip())
            continue
        window['end'] = when
        if WORLD in line:
            window['world'].append(when)
        if APPEAR.search(line):
            window['names'].add(APPEAR.search(line)[1])
        if (m := FAIL.search(line)) and m[2] == '0':
            window['drops'].add(m[1])
        if ERROR.search(line):
            window['errors'].append(line.strip())
    return [(name, entries[name]) for name in order], done, faults


def classify(windows, allowed=frozenset()):
    """Returns (result, detail)."""
    names, drops, states = set(), set(), []
    for w in windows:
        names |= w['names']
        drops |= w['drops']
        if w['errors']:
            return 'PICTURE LOST', f'{w["what"]}: {w["errors"][0]}'
        if w['drops'] - allowed:
            return 'PICTURE LOST', f'{w["what"]}: refused {", ".join(sorted(w["drops"] - allowed))}'
        middle = w['start'] + (w['end'] - w['start']) / 2
        if any(t >= middle for t in w['world']):
            states.append('draws')
        elif w['drops']:
            states.append('dropped')
        else:
            return 'PICTURE LOST', f'{w["what"]}: no world frame and no named refusal'
    if not states:
        return 'not run', ''
    if states[-1] == 'dropped':
        return 'PICTURE LOST', f'still dropped after the last change ({", ".join(sorted(windows[-1]["drops"]))})'
    if 'dropped' in states:
        return 'dropped and back', ', '.join(sorted(drops))
    if names:
        return 'draws on with NOT DRAWN', ', '.join(sorted(names))
    return 'draws on', ''


def check(log_text, exit_text, part, values):
    """Returns (report lines, passed)."""
    entries, done, faults = parse(log_text.splitlines())
    wanted = expected(part, values)
    seen = {name: [w['what'] for w in windows] for name, windows in entries}
    out = []
    for name, windows in entries:
        result, detail = classify(windows, ALLOWED_DROPS.get(name, frozenset()))
        out.append(f'{name}: {result}' + (f' ({detail})' if detail else ''))
        if result in ('PICTURE LOST', 'not run'):
            faults.append(f'{name}: {result}')
    if [name for name, _ in entries] != [name for name, _ in wanted]:
        faults.append(f'entries: {len(entries)} in the log, {len(wanted)} expected in order; missing: '
                      + (', '.join(name for name, _ in wanted if name not in seen) or 'none'))
    for name, commands in wanted:
        if name in seen and [c.strip() for c in seen[name]] != commands:
            faults.append(f'{name}: logged {seen[name]}, expected {commands}')
    failures, others, _ = check_validation.check_log(log_text)
    faults += [f'validation: {line}' for line in failures + others]
    if not done:
        faults.append('no "N7OPT done"')
    if exit_text != '0':
        faults.append(f'exit={exit_text}')
    out += [f'FAULT {line}' for line in faults]
    out.append(f'part={part} entries={len(entries)}/{len(wanted)} faults={len(faults)}')
    out.append(f'check_v6_options: {"FAIL" if faults else "PASS"}')
    return out, not faults


def unpinned(listing, files):
    """The files whose hash does not stand under their path in the list."""
    pins = {}
    for line in Path(listing).read_text(encoding='utf-8-sig').splitlines():
        digest, _, path = line.partition(' *')
        if path:
            pins[path.strip().lower()] = digest.strip().lower()
    return [f for f in files if pins.get(str(f).lower()) != hashlib.sha256(Path(f).read_bytes()).hexdigest()]


def main(argv):
    if argv[1] == '--pins':
        bad = unpinned(argv[2], argv[3:])
        for f in bad:
            print(f'not pinned in {argv[2]}: {f}')
        return 1 if bad or not argv[3:] else 0
    log, exit_file, part, *ltx = argv[1:]
    lines, passed = check(Path(log).read_text(encoding='utf-8', errors='replace'),
                          Path(exit_file).read_text(encoding='utf-8-sig').strip(), part, maker.read_ltx(ltx))
    print('\n'.join(lines))
    return 0 if passed else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))

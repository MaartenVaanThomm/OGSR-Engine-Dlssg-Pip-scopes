"""Result of the V6 options run, per entry, from the game log.
usage: check_v6_options.py <game.log> <exit.txt> <part R|A|B1|B2|G>
       check_v6_options.py --owner <Vulkan|R4> <game.log> <exit.txt>
       check_v6_options.py --pins <expected list> <file>...
The log must hold every entry of the part in v6_options_list.txt (written by hand, apart from the script that
makes the run), in order, each with every command, restart and restore. A change opens a window that lasts until
the next one. A window "draws" when a world frame is presented in its second half.
An entry is NOT EXERCISED, and the run does not pass, unless the log shows that it did what it is for: the console
holds each commanded value; every level restart uploaded the level; parallax_at_load kept the commanded setting,
logged the missing effect and presented world frames across both loads using ordinary terrain;
pnv_modes drew past night and heat vision with their lines; texture_filter logged one line per change, each in
its own command's window, and aniso 4 / bias -1 once in the log; grass_fraction logged its line; in both grass
entries every frame of a window's second half records above 0 grass batches. The two grass_density second halves
must have distinct median batch counts, printed in the report. Each B2 vid_mode restart must present the commanded
extent, different from the extent before that restart.
The night-vision key itself is not tested.
Exit 0 only if: no entry is missing, short or NOT EXERCISED; no validation message (check_validation.py); no
refused frame except view_extent between a size change and the next world frame;
no gap between presented frames over PLAY_GAP, or over RECOVERY from a load or vid_restart, not vid_mode (while a
view is dropped on purpose the menu over it is the presented frame); no error line or case-insensitive
"Unknown command" anywhere up to the end of the log; exactly one "N7OPT done" with no N7OPT line after it, and exit 0.
--owner: the automatic part of an owner session's verdict. FAIL (exit 1): no line of the renderer, an unclean
exit, an error line or case-insensitive "Unknown command" except the single verified R4 startup line. OPEN (exit 3, neither pass nor failure: the lead rules
before the session counts): no fault, but a NOT DRAWN name that is not in v6_owner_allowed.txt. PASS (exit 0).
The session runs without
-vk_validation: a Vulkan log must say validation=0, "R5VK frame log off" and "upload verify=on", with one
clean teardown line; a missing line or a validation message fails.
--pins: exit 0 only if every file's SHA-256 stands in the list ("hash *path" lines) under its own path.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
"""
import hashlib
import re
import sys
from datetime import datetime
from pathlib import Path
from statistics import median

sys.dont_write_bytecode = True
import check_validation

MARK = re.compile(r'N7OPT (entry|set|load|loaded|read|value|reread|done)\b ?(\S*) ?(.*)')
UPLOADED = 'R5VK level uploaded '
GRASS = re.compile(r'R5VK sections recorded .*\bgrass=(\d+)')
# The two changes the rules name, and the restore that still differs from the level; the last restore logs nothing.
FILTER_EVENTS = ('aniso=4 bias=-0.5,', 'aniso=4 bias=-1,', 'aniso=16 bias=-1,', None)
FILTER = 'R5VK collect NOT DRAWN texture_filter_change '
MENU_UI = re.compile(r'R5VK flat presented .*\bmenu=1 count=[1-9]')
# A swapchain of the new size: refused only between the command that changes it and the next world frame.
RESIZE_TOKEN = 'view_extent'
RESIZED = 'view_extent (resize)'
WORLD = 'R5VK world presented '
LOG_PREFIX = r'^(?:\[[^\]]+\]\s*)*'
FRAME_ID = r'generation=(\d+) serial=(\d+)$'
WORLD_FRAME = re.compile(LOG_PREFIX + WORLD + FRAME_ID)
FIRST_WORLD_FRAME = re.compile(LOG_PREFIX + 'R5VK world first presented ' + FRAME_ID)
WORLD_EXTENT = re.compile(LOG_PREFIX + r'R5VK world extent=([1-9]\d*x[1-9]\d*) ' + FRAME_ID)
APPEAR = re.compile(r'R5VK collect NOT DRAWN (\S+)$')
STOP = re.compile(r'R5VK collect DRAWN AGAIN (\S+)$')
# A dropped view: the collector's refusal, or the module's. The engine writes a row when the token changes, so a
# drop stands until the next presented world frame.
FAIL = re.compile(r'(?:result=FAIL|collect submit dropped) .*token=(\S+) .*fatal=(\d)')
R4_PROOF = 'using native D3D11 SwapChain'
ERROR = re.compile(r'LEVELIVE error|LEVELUI error(?! incomplete_selection 0 of 3)|! R5VK|fatal=1')
UNKNOWN = re.compile(r'Unknown command', re.IGNORECASE)
PLAY_GAP = 3.0   # seconds; the longest gap of the preview runs A and B1 outside a drop or load was 1.7 s
RECOVERY = 30.0  # seconds for a load or a vid_restart


LIST = Path(__file__).with_name('v6_options_list.txt')


def expected(part):
    """[(entry, [window text, ...])] of this part in the hand-written list."""
    out, inside = [], False
    for line in LIST.read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        if line.startswith('['):
            inside = line == f'[{part}]'
            continue
        if not inside:
            continue
        name, _, actions = line.partition(': ')
        windows = []
        for action in actions.split('; '):
            if action == 'load':
                windows += ['load', 'loaded']
            elif action.startswith('read '):
                windows.append(action)
            else:
                windows.append(f'set {action}')
        out.append((name, windows))
    return out


def follows(logged, wanted):
    """A window of the log against one of the list: the same action, numbers compared as numbers."""
    logged, wanted = logged.strip().split(' ', 2), wanted.split(' ', 2)
    if wanted[0] == 'read':  # the list names the value too, the log reads it on its own line
        return logged == wanted[:2]
    return logged[:2] == wanted[:2] and same(' '.join(logged[2:]), ' '.join(wanted[2:]))


def stamp(line):
    try:
        return datetime.strptime(line[1:line.index(']')], '%d.%m.%y %H:%M:%S.%f')
    except ValueError:
        return None


def parse(lines):
    """Returns (entries in order, done, faults outside the entries). An entry is a list of windows."""
    entries, order, window, active, done, faults, last = {}, [], None, set(), False, [], None
    shown, recovering, dropping = None, False, set()  # the last presented frame and what lies since it
    loading, dones = False, 0
    old_level = False  # between "N7OPT load" and the new level's upload, frames are still the old level's
    entry, resizing = '', False
    pending = None  # a restart that has shown neither a world frame nor a refused view yet
    command = ''  # the last command or restart the script logged
    presented_frame, presented_extent = None, None

    def gap(when):
        limit = RECOVERY if recovering else PLAY_GAP
        if shown and when and (when - shown).total_seconds() > limit:
            faults.append(f'{entry or "start"}: no presented frame for {(when - shown).total_seconds():.1f} s')

    for line in lines:
        if UNKNOWN.search(line):
            faults.append(line.strip())
        when = stamp(line) or last
        last = when
        # An extent belongs only to the adjacent successful present, optionally through its first-present row.
        if m := WORLD_FRAME.match(line):
            presented_frame = m.groups()
        elif not ((m := FIRST_WORLD_FRAME.match(line)) and m.groups() == presented_frame):
            if (m := WORLD_EXTENT.match(line)) and m.groups()[1:] == presented_frame:
                extent = m[1]
                if window is not None:
                    window['last_extent'] = extent
                presented_extent = extent
            presented_frame = None
        if m := MARK.search(line):
            kind, name, rest = m.groups()
            if dones and kind != 'done':
                faults.append(f'after "N7OPT done": {m[0].strip()}')
                continue
            if kind == 'done':
                gap(when)
                shown = None
                dones, window = dones + 1, None
                continue
            if kind == 'entry':
                order.append(name)
                entries[name] = []
                window, entry = None, name
                continue
            if name not in entries:
                continue
            if kind == 'value':
                if window is not None:
                    command, _, value = rest.partition(' ')
                    window['values'][command] = value.strip()
                continue
            if kind == 'reread':
                if window is not None:
                    at, _, rest = rest.partition(' ')
                    window['reread'][at] = (rest.partition(' ')[2].strip(), command)
                continue
            loading = kind == 'load'
            if kind in ('set', 'load'):
                command = f'{kind} {name} {rest}'.strip()
            if window is not None:
                window['end'] = when
            window = {'what': f'{kind} {rest}'.strip(), 'start': when, 'end': when, 'world': [], 'names': set(active),
                      'drops': set(dropping), 'errors': [], 'values': {}, 'appeared': set(), 'uploaded': False,
                      'terrain_states': set(), 'reread': {}, 'filters': [], 'grass': [],
                      'extent_before': presented_extent, 'last_extent': None}
            entries[name].append(window)
            changes_size = kind == 'set' and (rest == 'vid_restart' or rest.startswith('vid_mode '))
            resizing = resizing or changes_size
            restarts = kind == 'set' and rest == 'vid_restart'
            if (restarts or kind == 'load') and not recovering:
                gap(when)  # the time before it is play time; the origin stays where it is
            recovering = recovering or restarts or kind in ('load', 'loaded')
            if kind == 'load':
                pending, old_level = when, True
            continue
        if m := APPEAR.search(line):
            active.add(m[1])
        elif m := STOP.search(line):
            active.discard(m[1])
        token = None
        if (m := FAIL.search(line)) and m[2] == '0':
            token = m[1]
            if token.startswith(RESIZE_TOKEN):
                token = RESIZED if resizing else f'{token} outside a resize'
            dropping.add(token)
        if UPLOADED in line:
            old_level = False
        if pending and not old_level and (token or WORLD in line or (dones and not window)):
            if (when - pending).total_seconds() > RECOVERY:
                faults.append(f'{entry}: {(when - pending).total_seconds():.1f} s from the restart to the first view')
            pending = None
        if WORLD in line:
            gap(when)
            if old_level:
                shown = when  # ends neither the restart allowance nor the wait for the new view
            else:
                shown, recovering, dropping, resizing = when, False, set(), False
        elif MENU_UI.search(line) and dropping == {RESIZED}:
            gap(when)
            shown, recovering = when, recovering and loading
        if window is None:
            if FAIL.search(line) or ERROR.search(line):
                faults.append(line.strip())
            continue
        window['end'] = when
        if WORLD in line:
            window['world'].append(when)
            window['terrain_states'].add('terrain_parallax' in active)
        if APPEAR.search(line):
            window['names'].add(APPEAR.search(line)[1])
            window['appeared'].add(APPEAR.search(line)[1])
        if token:
            window['drops'].add(token)
        window['uploaded'] = window['uploaded'] or UPLOADED in line
        if m := GRASS.search(line):
            window['grass'].append((when, int(m[1])))
        if FILTER in line:
            window['filters'].append(line.split(FILTER, 1)[1])
        if ERROR.search(line):
            window['errors'].append(line.strip())
    if pending:
        faults.append(f'{entry}: no view after the last restart')
    return [(name, entries[name]) for name in order], dones, faults


def classify(windows):
    """Returns (result, detail)."""
    names, drops, states = set(), set(), []
    for w in windows:
        names |= w['names']
        drops |= w['drops']
        if w['errors']:
            return 'PICTURE LOST', f'{w["what"]}: {w["errors"][0]}'
        refused = w['drops'] - {RESIZED}
        if refused:
            return 'PICTURE LOST', f'{w["what"]}: refused {", ".join(sorted(refused))}'
        if w['what'].startswith('set vid_mode '):
            continue  # vid_restart follows at once (the list holds the order); its window shows the picture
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


def same(logged, wanted):
    """The console's text for a value against the commanded one: numbers as numbers, also inside a vector."""
    def parts(text):
        out = []
        for item in text.strip().strip('()').split(','):
            try:
                out.append(round(float(item), 4))
            except ValueError:
                out.append(item.strip().lower())
        return out
    return parts(logged) == parts(wanted)


START_VALUES = {'rs_detail': 'off'}  # what a part's run ltx must hold before the first command


def second_half_grass(window):
    middle = window['start'] + (window['end'] - window['start']) / 2
    return [n for t, n in window['grass'] if t >= middle]


def grass_medians(windows):
    counts = [second_half_grass(w) for w in windows]
    return [median(values) if values else None for values in counts]


def unexercised(name, windows):
    """Why the log does not show that the entry did what it is for; [] if it does."""
    why = []
    for w in windows:
        kind, _, text = w['what'].partition(' ')
        if kind == 'set' and text.strip() != 'vid_restart':
            command, _, wanted = text.partition(' ')
            if not same(w['values'].get(command, ''), wanted):
                why.append(f'{command} reads "{w["values"].get(command, "")}" after "{text}"')
        if kind == 'read' and not same(w['values'].get(text.strip(), ''), START_VALUES[text.strip()]):
            why.append(f'{text.strip()} reads "{w["values"].get(text.strip(), "")}" at start')
    for i, w in enumerate(windows):
        if w['what'] == 'load' and not w['uploaded']:
            why.append(f'restart {i}: no level upload')
    if name == 'vid_mode':
        for mode, restart in zip(windows, windows[1:]):
            if mode['what'].startswith('set vid_mode ') and restart['what'] == 'set vid_restart':
                extent = mode['what'].split()[-1].lower()
                before = restart['extent_before']
                if before is None:
                    why.append(f'vid_mode {extent}: no presented extent before vid_restart')
                elif before == extent or restart['last_extent'] != extent:
                    why.append(f'vid_mode {extent}: no presented extent change from {before} to {extent} after vid_restart')
    if name in ('parallax_in_play', 'parallax_at_load'):
        wanted = ''
        for w in windows:
            kind, _, text = w['what'].partition(' ')
            if kind == 'set':
                wanted = text.partition(' ')[2]
                if wanted == 'on' and 'terrain_parallax' not in w['appeared']:
                    why.append('missing NOT DRAWN terrain_parallax after enabling it')
                continue
            if kind == 'loaded' and w['terrain_states'] != {wanted == 'on'}:
                why.append(f'expected world with terrain_parallax omission {wanted} after load')
            at = 'before_start' if kind == 'load' else 'after_upload'
            value, before = w['reread'].get(at, ('', ''))
            if not same(value, wanted):
                why.append(f'r_terrain_parallax_enable reads "{value}" {at}, commanded "{wanted}"; '
                           f'last command before it: {before or "none"}')
    if name == 'pnv_modes':
        for w in windows:
            mode = w['what'].rsplit(' ', 1)[-1]
            line = {'1': 'night_vision', '2': 'heat_vision', '3': 'heat_vision'}.get(mode)
            if line and line not in w['names']:
                why.append(f'r_pnv_mode {mode}: no {line} line')
    if name == 'texture_filter':
        for w, wanted in zip(windows, FILTER_EVENTS):
            if len(w['filters']) != bool(wanted) or (wanted and not w['filters'][0].startswith(wanted)):
                why.append(f'{w["what"]}: texture_filter_change lines {w["filters"]}, want '
                           + (f'one with {wanted[:-1]}' if wanted else 'none'))
    if name in ('grass_fraction', 'grass_density'):
        for w in windows:
            counts = second_half_grass(w)
            if not counts:
                why.append(f'{w["what"]}: no grass batch count')
            elif not all(counts):
                why.append(f'{w["what"]}: 0 grass batches')
    if name == 'grass_density':
        medians = grass_medians(windows)
        if len(medians) == 2 and all(m is not None for m in medians) and medians[0] == medians[1]:
            why.append(f'unchanged median grass batches {medians[0]:g} in both second halves')
    if name == 'grass_fraction' and not any('ssfx_grass_interactive' in w['appeared'] for w in windows):
        why.append('no ssfx_grass_interactive line: the fraction did not reach the route')
    return why


def check(log_text, exit_text, part):
    """Returns (report lines, passed)."""
    entries, dones, faults = parse(log_text.splitlines())
    wanted = expected(part)
    seen = {name: [w['what'] for w in windows] for name, windows in entries}
    out = []
    for name, windows in entries:
        result, detail = classify(windows)
        why = unexercised(name, windows)
        if why and result not in ('PICTURE LOST', 'not run'):
            result, detail = 'NOT EXERCISED', '; '.join(why)
        out.append(f'{name}: {result}' + (f' ({detail})' if detail else ''))
        if name == 'grass_density':
            medians = grass_medians(windows)
            out.append('grass_density second-half median grass batches: '
                       + ', '.join('missing' if m is None else f'{m:g}' for m in medians))
        if result in ('PICTURE LOST', 'NOT EXERCISED', 'not run'):
            faults.append(f'{name}: {result}')
    if [name for name, _ in entries] != [name for name, _ in wanted]:
        faults.append(f'entries: {len(entries)} in the log, {len(wanted)} expected in order; missing: '
                      + (', '.join(name for name, _ in wanted if name not in seen) or 'none'))
    for name, commands in wanted:
        if name in seen and (len(seen[name]) != len(commands) or not all(map(follows, seen[name], commands))):
            faults.append(f'{name}: logged {seen[name]}, expected {commands}')
    failures, others, _ = check_validation.check_log(log_text)
    faults += [f'validation: {line}' for line in failures + others]
    if part == 'B1' and any(name == 'texture_filter' for name, _ in wanted):
        for event in FILTER_EVENTS[:2]:
            times = sum(f'{FILTER}{event}' in line for line in log_text.splitlines())
            if times != 1:
                faults.append(f'texture_filter_change {event[:-1]} {times} times in the log, want 1')
    if dones != 1:
        faults.append(f'"N7OPT done" {dones} times, want 1' if dones else 'no "N7OPT done"')
    if exit_text != '0':
        faults.append(f'exit={exit_text}')
    if part == 'A':
        out.append('NOT TESTED: the night-vision key (r_pnv_mode is set from the console instead)')
    out += [f'FAULT {line}' for line in faults]
    out.append(f'part={part} entries={len(entries)}/{len(wanted)} faults={len(faults)}')
    out.append(f'check_v6_options: {"FAIL" if faults else "PASS"}')
    return out, not faults


ALLOWED_NAMES = Path(__file__).with_name('v6_owner_allowed.txt')
OWNER_CODES = {'PASS': 0, 'FAIL': 1, 'OPEN': 3}
LOST_FRAMES = 5  # begun - presented above this is OPEN in the owner session


OWNER_PROOFS = (('R5VK world first presented', re.compile(r'R5VK world first presented generation=\d+ serial=\d+\b')),
                ('device ready ... validation=0', re.compile(r'R5VK game device ready .*\bvalidation=0\b')),
                ('R5VK frame log off', re.compile(r'R5VK frame log off\b')),
                ('upload verify=on', re.compile(r'R5VK light image upload verify=on\b')))


# EngineAPI.cpp, R4 only. This command runs before config, even on upstream 034e05a.
def verified_startup(log):
    lines=log.splitlines()
    def unique(text):
        found=[n for n,s in enumerate(lines) if text.lower() in s.lower()]
        if len(found)!=1: raise ValueError(f'expected one {text}, got {len(found)}')
        return found[0]
    n=unique("Unknown command")
    if n==0 or n-1!=unique("Starting INPUT device..."): raise ValueError("renderer command not at startup")
    prefix=r'\[\d\d\.\d\d\.\d\d \d\d:\d\d:\d\d\.\d{3}\] \[(\d+)\] '
    a=re.fullmatch(prefix+r'Starting INPUT device\.\.\.',lines[n-1])
    b=re.fullmatch(prefix+r'! Unknown command: renderer',lines[n])
    config=next((k for k,s in enumerate(lines) if "Executing config-script" in s),-1)
    if not a or not b or a[1]!=b[1] or not n<config<unique("Disabled via -nodlssg switch (using native D3D11 SwapChain).") or "R5VK requested=" in log:
        raise ValueError("unexpected renderer startup sequence")
    return n


def check_owner(log_text, exit_text, renderer):
    """(report lines, PASS|FAIL|OPEN) of one start of the owner session."""
    lines, faults = log_text.splitlines(), []
    if exit_text != '0':
        faults.append(f'exit={exit_text}')
    if renderer == 'Vulkan':
        # The owner session runs without the layer, without the frame log and with the upload read-back:
        # each must be in the log (Claude Sonnet 5.6).
        for what, proof in OWNER_PROOFS:
            if not any(proof.search(line) for line in lines):
                faults.append(f'no "{what}" line')
        teardown = [line for line in lines if check_validation.TEARDOWN in line]
        if len(teardown) != 1 or not all(re.search(rf'\b{name}=0\b', teardown[0])
                                         for name in ('validationErrors', 'validationWarnings')):
            faults.append(f'no single clean teardown line ({len(teardown)} teardown lines)')
        if not any(re.search(r'\bpresented=[1-9]', line) for line in teardown):
            faults.append('no teardown line with presented frames (presented=>0)')
        faults += [f'validation message: {line}' for line in check_validation.check_log(log_text)[1]]
    else:
        if not any(R4_PROOF in line for line in lines):
            faults.append(f'no "{R4_PROOF}" line')
        faults += [f'Vulkan line: {line.strip()}' for line in lines if 'R5VK ' in line][:3]
    startup = None
    if renderer == 'R4' and UNKNOWN.search(log_text):
        try:
            startup = verified_startup(log_text)
        except ValueError:
            pass  # Keep all unknown commands fatal.
    faults += [line.strip() for i, line in enumerate(lines)
               if ERROR.search(line) or FAIL.search(line) or (i != startup and UNKNOWN.search(line))
               or 'FATAL ERROR' in line]
    allowed = {line.strip() for line in ALLOWED_NAMES.read_text(encoding='utf-8').splitlines()
               if line.strip() and not line.startswith('#')}
    names = sorted({m[1] for line in lines if (m := re.search(r'R5VK .*NOT DRAWN (\S+)', line))} - allowed)
    out = [f'OPEN NOT DRAWN {name}' for name in names] + [f'FAULT {line}' for line in faults]
    lost = False
    if renderer == 'Vulkan' and len(teardown) == 1:
        got = dict(re.findall(r'\b(begun|presented)=(\d+)\b', teardown[0]))
        out.append(f'teardown begun={got.get("begun", "?")} presented={got.get("presented", "?")}')
        lost = len(got) != 2 or int(got['begun']) - int(got['presented']) > LOST_FRAMES
        if lost:
            out.append(f'OPEN more than {LOST_FRAMES} begun frames were not presented, or a count is missing')
    result = 'FAIL' if faults else 'OPEN' if names or lost else 'PASS'
    if renderer == 'Vulkan':
        out.append('validation not used')
    out.append(f'{renderer} automatic check: {result}')
    return out, result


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
    owner = argv[1] == '--owner'
    renderer, log, exit_file, part = (argv[2], argv[3], argv[4], None) if owner else (None, *argv[1:4])
    text = Path(log).read_text(encoding='utf-8', errors='replace')
    code = Path(exit_file).read_text(encoding='utf-8-sig').strip()
    lines, result = check_owner(text, code, renderer) if owner else check(text, code, part)
    print('\n'.join(lines))
    return OWNER_CODES[result] if owner else 0 if result else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))

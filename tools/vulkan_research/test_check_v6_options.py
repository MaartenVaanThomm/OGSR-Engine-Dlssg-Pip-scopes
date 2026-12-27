"""Tests of check_v6_options.py on generated logs: each refusal has a case that passes without it.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
"""
import hashlib
import sys
import tempfile
import unittest
from datetime import datetime, timedelta
from pathlib import Path

sys.dont_write_bytecode = True
import check_v6_options as check

VALUES = {'r_aa_mode': 'st_opt_off', 'vid_mode': '2560x1440'}
HEAD = ['CommandLine: ["xrEngine.exe" -vk_validation ]',
        'R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4 impl 1',
        'R5VK game device ready extent=1 validation=1']
TAIL = 'R5VK game teardown begun validationErrors=0 validationWarnings=0'


FRAME = ('R5VK world presented generation=1', 1)
QUIET = ('R5VK other', 1)
MENU = ('R5VK flat presented dev=1 serial=1 menu=1 count=3', 0)


def log(part, edit=None, head=HEAD, tail=TAIL):
    """A clean run of the part: every command once with its value, a presented frame every second, the level
    restarts, and parallax_at_load's dropped view with the menu over it. edit changes the body."""
    body = []
    for name, commands in check.expected(part, VALUES):
        body.append((f'N7OPT entry {name}', 0))
        dropped, commanded = False, ''
        for text in commands:
            kind, _, rest = text.partition(' ')
            body.append((f'N7OPT {kind} {name} {rest}'.rstrip(), 0))
            if kind == 'set':
                commanded = rest.partition(' ')[2]
            if kind == 'load':
                body.append(('R5VK level uploaded generation=2', 1))
            if name == 'pnv_modes' and rest in ('r_pnv_mode 1', 'r_pnv_mode 2', 'r_pnv_mode 0'):
                mode = rest[-1]
                body += [(f'R5VK collect DRAWN AGAIN {v}', 0) for v in ('night_vision', 'heat_vision')]
                if mode != '0':
                    body.append((f'R5VK collect NOT DRAWN {"night" if mode == "1" else "heat"}_vision', 0))
            if name == 'parallax_at_load' and kind in ('load', 'loaded'):
                at_ = 'before_start' if kind == 'load' else 'after_upload'
                value = commanded
                body.append((f'N7OPT reread {name} {at_} r_terrain_parallax_enable {value}', 0))
            if name == 'parallax_at_load' and kind == 'load':
                dropped = not dropped
                if dropped:
                    body += [failed('terrain_parallax'), MENU]
            body += [(QUIET[0], 1) if dropped else FRAME] * 4
            if name == 'parallax_at_load' and dropped and kind == 'set':
                body.append(MENU)
            if kind == 'set' and rest != 'vid_restart':
                command, _, value = rest.partition(' ')
                body.append((f'N7OPT value {name} {command} {value}', 0))
    body.append(('N7OPT done', 0))
    if edit:
        body = edit(body)
    when, lines = datetime(2026, 12, 27, 12), []
    for text, seconds in [(h, 0) for h in head] + body + [(tail, 0)]:
        when += timedelta(seconds=seconds)
        lines.append(f'[{when:%d.%m.%y %H:%M:%S}.{when.microsecond // 1000:03d}] [1] {text}')
    return '\n'.join(lines)


def without(start, entry=None):
    """Removes the lines that begin with start, inside the entry if one is named."""
    def edit(body):
        out, here = [], None
        for line in body:
            if line[0].startswith('N7OPT entry '):
                here = line[0].split()[-1]
            if not (line[0].startswith(start) and entry in (None, here)):
                out.append(line)
        return out
    return edit


def at(body, start):
    return next(i for i, (text, _) in enumerate(body) if text.startswith(start))


def after(start, *extra):
    def edit(body):
        i = at(body, start) + 1
        return body[:i] + list(extra) + body[i:]
    return edit


def failed(token):
    return (f'R5VK collect validate result=FAIL dev=1 play=1 token={token} ordinal=-1 fatal=0', 0)


class Checker(unittest.TestCase):
    def assert_fails(self, text, why, part='A', exit_text='0'):
        lines, passed = check.check(text, exit_text, part, VALUES)
        self.assertFalse(passed, '\n'.join(lines))
        self.assertIn(why, '\n'.join(lines))

    def test_clean_parts_pass(self):
        for part, entries in (('A', 23), ('B1', 38)):
            lines, passed = check.check(log(part), '0', part, VALUES)
            self.assertTrue(passed, '\n'.join(lines))
            self.assertIn(f'entries={entries}/{entries} faults=0', '\n'.join(lines))
        lines, passed = check.check(log('B2'), '0', 'B2', VALUES)
        self.assertTrue(passed, '\n'.join(lines))

    def test_zero_entries(self):
        self.assert_fails(log('A', lambda body: [('N7OPT done', 0)]), 'entries: 0 in the log')

    def test_missing_entry(self):
        def edit(body):
            return body[:at(body, 'N7OPT entry visor')] + body[at(body, 'N7OPT entry gas_mask'):]
        self.assert_fails(log('A', edit), 'missing: visor')

    def test_missing_restore(self):
        def edit(body):
            i = at(body, 'N7OPT set ssfx_lut ssfx_lut (0,0,0,0)')
            return body[:i] + body[i + 1:]
        self.assert_fails(log('A', edit), 'ssfx_lut: logged')

    def test_validation_message(self):
        noisy = after('N7OPT entry visor', ('R5VK game validation error: VUID-x bad', 0))
        self.assert_fails(log('A', noisy), 'validation: ')

    def test_no_validation_layer(self):
        self.assert_fails(log('A', head=HEAD[:1]), 'validation: ')

    def test_refusal_that_recovers(self):
        self.assert_fails(log('A', after('N7OPT set visor', failed('visor'))), 'refused visor')

    def test_allowed_drop_passes_only_with_its_name_and_entry(self):
        start = 'N7OPT set parallax_at_load r_terrain_parallax_enable off'
        lines, passed = check.check(log('A', after(start, failed('terrain_parallax_reload'))), '0', 'A', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assert_fails(log('A', after(start, failed('rain'))), 'refused rain')
        for entry in ('parallax_in_play', 'height_fog_off'):
            self.assert_fails(log('A', after(f'N7OPT set {entry}', failed('terrain_parallax'))), 'refused terrain')

    def test_resize_drop_only_until_the_next_frame_after_a_size_change(self):
        row = failed('view_extent_mismatch')
        for start in ('N7OPT set vid_mode vid_restart', 'N7OPT set vid_mode vid_mode 1920x1080'):
            lines, passed = check.check(log('B2', after(start, row)), '0', 'B2', VALUES)
            self.assertTrue(passed, '\n'.join(lines))
        # After a world frame has come back, and in an entry that changes no size.
        def late(body):
            i = at(body, 'N7OPT set vid_mode vid_restart') + 2
            return body[:i] + [row] + body[i:]
        self.assert_fails(log('B2', late), 'outside a resize')
        self.assert_fails(log('B1', after('N7OPT set fov', row)), 'outside a resize')

    def test_resize_drop_keeps_the_recovery_bound(self):
        def edit(body):
            i = at(body, 'N7OPT set vid_mode vid_restart') + 1
            return body[:i] + [failed('view_extent'), (QUIET[0], 31)] + body[i:]
        self.assert_fails(log('B2', edit), 'no world frame for', part='B2')

    def test_value_that_did_not_change(self):
        self.assert_fails(log('A', without('N7OPT value', 'visor')), 'visor: NOT EXERCISED')
        stuck = lambda body: [(t.replace('value fov fov 140', 'value fov fov 67.5'), s) for t, s in body]
        self.assert_fails(log('B1', stuck), 'fov: NOT EXERCISED', part='B1')
        self.assertTrue(check.same('(0.500000, 0.000000)', '(0.5,0)'))
        self.assertTrue(check.same('5.00000', '5'))
        self.assertFalse(check.same('off', 'on'))

    def test_restart_must_upload_the_level(self):
        self.assert_fails(log('A', without('R5VK level uploaded', 'parallax_at_load')), 'no level upload')

    def test_parallax_needs_a_drop_the_ui_and_the_picture_back(self):
        def never_dropped(body):
            body = without('R5VK collect validate', 'parallax_at_load')(body)
            i = at(body, 'N7OPT entry parallax_at_load')
            return body[:i] + [FRAME if line == QUIET else line for line in body[i:]]
        self.assert_fails(log('A', never_dropped), 'high terrain never loaded')
        self.assert_fails(log('A', without('R5VK flat presented', 'parallax_at_load')), 'no UI frame presented')
        def stays(body):
            i = at(body, 'N7OPT entry parallax_at_load')
            j = [k for k, line in enumerate(body) if line[0].startswith('N7OPT loaded parallax_at_load')][-1]
            return body[:j + 2] + [QUIET] * 4 + body[j + 6:]
        self.assert_fails(log('A', stays), 'parallax_at_load: PICTURE LOST')

    def test_pnv_modes_need_their_lines_and_the_picture(self):
        for mode, line in (('1', 'night_vision'), ('2', 'heat_vision')):
            gone = without(f'R5VK collect NOT DRAWN {line}', 'pnv_modes')
            self.assert_fails(log('A', gone), f'r_pnv_mode {mode}: no {line} line')
        self.assert_fails(log('A', after('N7OPT set pnv_modes r_pnv_mode 3', failed('heat_vision'))), 'refused heat')
        lines, _ = check.check(log('A'), '0', 'A', VALUES)
        self.assertIn('NOT TESTED: the night-vision key', '\n'.join(lines))
        self.assertNotIn('night_vision_key', '\n'.join(lines))

    def test_parallax_value_must_survive_the_restart(self):
        for at_ in ('before_start', 'after_upload'):
            def reset(body, at_=at_):
                old = f'reread parallax_at_load {at_} r_terrain_parallax_enable on'
                return [(t.replace(old, old[:-2] + 'off'), s) for t, s in body]
            self.assert_fails(log('A', reset), f'reads "off" {at_}, commanded "on"; last command before it: '
                              + 'load parallax_at_load')
        self.assert_fails(log('A', without('N7OPT reread', 'parallax_at_load')), 'reads "" before_start')

    def test_restart_part_alone(self):
        lines, passed = check.check(log('R'), '0', 'R', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assertIn('entries=1/1', '\n'.join(lines))
        self.assert_fails(log('R', without('R5VK level uploaded')), 'no level upload', part='R')
        self.assert_fails(log('R', without('R5VK world presented')), 'level_restart: PICTURE LOST', part='R')

    def test_gap_in_play(self):
        frozen = after('N7OPT set visor', ('R5VK other', 5))
        self.assert_fails(log('A', frozen), 'no world frame for')

    def test_slow_load_within_and_over_the_recovery_bound(self):
        def wait(seconds):
            return after('N7OPT load parallax_at_load', ('R5VK other', seconds))
        lines, passed = check.check(log('A', wait(20)), '0', 'A', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assert_fails(log('A', wait(31)), 'from the restart to the first view')

    def test_picture_gone_before_done(self):
        def edit(body):
            return body[:-1] + [('R5VK other', 9), body[-1]]
        self.assert_fails(log('A', edit), 'no world frame for')

    def test_refusal_before_the_first_entry(self):
        self.assert_fails(log('A', lambda body: [failed('rain')] + body), 'token=rain')

    def test_not_done_and_bad_exit(self):
        self.assert_fails(log('A', lambda body: body[:-1]), 'no "N7OPT done"')
        self.assert_fails(log('A'), 'exit=timeout', exit_text='timeout')

    def test_main_exits_non_zero(self):
        with tempfile.TemporaryDirectory() as d:
            game, code, ltx = Path(d, 'game.log'), Path(d, 'exit.txt'), Path(d, 'v4.ltx')
            game.write_text(log('A'), encoding='utf-8')
            code.write_text('0', encoding='utf-8')
            ltx.write_text('r_aa_mode st_opt_off\nvid_mode 2560x1440\n', encoding='utf-8')
            self.assertEqual(check.main(['', str(game), str(code), 'A', str(ltx)]), 0)
            code.write_text('1', encoding='utf-8')
            self.assertEqual(check.main(['', str(game), str(code), 'A', str(ltx)]), 1)

    def test_patch_takes_the_vanilla_actor_script(self):
        script = b'function actor_binder:update(delta)\r\n\tobject_binder.update(self, delta)\r\nend\r\n'
        out = check.maker.patch(script, b'HOOK')
        self.assertIn(b'object_binder.update(self, delta)\r\n\tn7_game_step()\r\nend', out)
        self.assertTrue(out.endswith(b'HOOK'))
        for bad in (b'', script * 2):
            with self.assertRaises(ValueError):
                check.maker.patch(bad, b'HOOK')

    def test_hook_restarts_the_level_and_logs_values(self):
        for part in ('R', 'A', 'B1', 'B2'):
            code = check.maker.hook(check.maker.steps(part, VALUES))
            self.assertIn('get_console():execute("disconnect")', code)
            self.assertIn('N7OPT value ', code)
            self.assertIn('"^%S+"', code)
            self.assertNotIn('load n7opt', code)
        self.assertIn('{"load", "start server(n7opt/single/alife/load) client(localhost)", 10}',
                      check.maker.hook(check.maker.steps('A', VALUES)))

    def test_pins(self):
        with tempfile.TemporaryDirectory() as d:
            exe, listing = Path(d, 'xrEngine.exe'), Path(d, 'expected')
            exe.write_bytes(b'one')
            listing.write_text(f'{hashlib.sha256(b"one").hexdigest()} *{exe}\n', encoding='utf-8')
            self.assertEqual(check.main(['', '--pins', str(listing), str(exe)]), 0)
            exe.write_bytes(b'two')
            self.assertEqual(check.main(['', '--pins', str(listing), str(exe)]), 1)
            self.assertEqual(check.main(['', '--pins', str(listing)]), 1)


if __name__ == '__main__':
    unittest.main()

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


def log(part, edit=None, head=HEAD, tail=TAIL):
    """A clean run of the part: every command once, a presented frame every second. edit changes the body."""
    body = []
    for name, commands in check.expected(part, VALUES):
        body.append((f'N7OPT entry {name}', 0))
        for text in commands:
            kind, _, rest = text.partition(' ')
            body.append((f'N7OPT {kind} {name} {rest}'.rstrip(), 0))
            body += [('R5VK world presented generation=1', 1)] * 4
    body.append(('N7OPT done', 0))
    if edit:
        body = edit(body)
    when, lines = datetime(2026, 12, 27, 12), []
    for text, seconds in [(h, 0) for h in head] + body + [(tail, 0)]:
        when += timedelta(seconds=seconds)
        lines.append(f'[{when:%d.%m.%y %H:%M:%S}.{when.microsecond // 1000:03d}] [1] {text}')
    return '\n'.join(lines)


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
        start = 'N7OPT set parallax_at_load'
        for token in ('terrain_parallax', 'terrain_parallax_reload'):
            lines, passed = check.check(log('A', after(start, failed(token))), '0', 'A', VALUES)
            self.assertTrue(passed, '\n'.join(lines))
        self.assert_fails(log('A', after(start, failed('rain'))), 'refused rain')
        for entry in ('parallax_in_play', 'height_fog_off'):
            self.assert_fails(log('A', after(f'N7OPT set {entry}', failed('terrain_parallax'))), 'refused terrain')
        self.assert_fails(log('A', after('N7OPT set height_fog_off', failed('height_fog_off'))), 'refused height')

    def test_drop_without_a_new_row_is_still_named(self):
        # The row comes before 'load'; no world frame until the window after 'loaded'.
        def silent(body):
            i = at(body, 'N7OPT load parallax_at_load')
            quiet = [('R5VK other', 1)] * 4
            self.assertEqual(body[i + 5][0], 'N7OPT loaded parallax_at_load')
            return body[:i] + [failed('terrain_parallax'), body[i]] + quiet + [body[i + 5]] + quiet + body[i + 10:]
        lines, passed = check.check(log('A', silent), '0', 'A', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assertIn('parallax_at_load: dropped and back', '\n'.join(lines))

    def test_module_drop(self):
        row = ('R5VK collect submit dropped dev=1 play=1 token=pass_missing fatal=0', 0)
        self.assert_fails(log('A', after('N7OPT set visor', row)), 'refused pass_missing')

    def test_pinned_setting_line_is_listed_not_failed(self):
        row = ('R5VK collect NOT DRAWN r2_ls_depth_scale', 0)
        lines, passed = check.check(log('B1', after('N7OPT set fov', row)), '0', 'B1', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assertIn('fov: draws on with NOT DRAWN (r2_ls_depth_scale)', '\n'.join(lines))

    def test_gap_in_play(self):
        frozen = after('N7OPT set visor', ('R5VK other', 5))
        self.assert_fails(log('A', frozen), 'no world frame for')

    def test_slow_load_within_and_over_the_recovery_bound(self):
        def wait(seconds):
            return after('N7OPT load parallax_at_load', ('R5VK other', seconds))
        lines, passed = check.check(log('A', wait(20)), '0', 'A', VALUES)
        self.assertTrue(passed, '\n'.join(lines))
        self.assert_fails(log('A', wait(31)), 'no world frame for')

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

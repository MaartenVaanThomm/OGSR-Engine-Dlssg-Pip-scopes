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
import make_v6_options_script as maker

PARTS = {'R': 1, 'A': 23, 'B1': 39, 'B2': 16, 'G': 2}
# The run ltx values the script restores, as far as the list names them.
VALUES = dict(pair.split('=', 1) for pair in (
    '_preset=Default;ai_use_torch_dynamic_lights=off;cam_inert=0.;fov=67.5;g_actor_shadow=off;g_dof_reload=off;'
    'g_dof_zoom=off;hud_fov=0.45;r2_detail_bump=on;r2_ls_squality=1.;r2_mask=off;r2_mask_control=off;r2_mblur=0.;'
    'r2_mblur_enable=off;r2_rain_drops=off;r2_rain_drops_control=off;r2_slight_fade=1.;r2_ssao=st_opt_off;'
    'r2_steep_parallax=on;r2_sun_details=off;r2_sun_lumscale=1.;r2_sun_lumscale_amb=1.;r2_sun_lumscale_hemi=1.;'
    'r2_sun_quality=st_opt_low;r2_tonemap=on;r2_tonemap_middlegray=1.;r2_visor_refl=off;r2_visor_refl_control=off;'
    'r2_volumetric_lights=off;r3_dynamic_wet_surfaces=on;r3_volumetric_smoke=on;r4_enable_tessellation=off;'
    'r_3dss_scale_factor=1.;r__detail_density=0.6;r__detail_radius=100;r__detail_scale=1.;r__dyn_opt_dist=750.;'
    'r__geometry_lod=1.;r__smap_cascade0_size=2048x2048;r__tf_aniso=16;r__tf_mipbias=-0.5;r_aa_cas=0.5;'
    'r_aa_dlss_preset=st_opt_dlss_default;r_aa_dlss_quality=st_opt_dlaa;r_aa_fsr3_quality=st_opt_fsr3_native_aa;'
    'r_aa_mode=st_opt_off;r_fps_lock=nofpslock;r_lens_flare=on;r_lens_flare_mode=new_shader_flare;r_mt_texload=on;'
    'r_pnv_mode=0;r_sslr_enable=on;r_sunshafts_mode=ss_ogse;rs_v_sync=off;rs_vis_distance=1.;ssfx_exposure=1.;'
    'ssfx_gamma=1.;ssfx_grass_interactive=(1, 16, 2000, 1);ssfx_height_fog=on;ssfx_indirect_light=off;'
    'ssfx_lut=(0, 0, 0, 0);ssfx_saturation=1.;ssfx_shadows_enable=off;ssfx_sky_debanding=off;ssfx_sss_enable=off;'
    'ssfx_wpn_dof_2=0.5;vid_mode=2560x1440').split(';'))
HEAD = ['CommandLine: ["xrEngine.exe" -vk_validation ]',
        'R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4 impl 1',
        'R5VK game device ready extent=1 validation=1']
TAIL = 'R5VK game teardown begun validationErrors=0 validationWarnings=0'
OWNER_HEAD = ['CommandLine: ["xrEngine.exe" -renderer_r5_vk]', 'R5VK game device ready extent=1 validation=0',
              'R5VK frame log off', 'R5VK light image upload verify=on']
OWNER_FIRST = 'R5VK world first presented generation=1 serial=1'
OWNER_TAIL = 'R5VK game teardown begun=9 presented=9 validationErrors=0 validationWarnings=0'
FRAME = ('R5VK world presented generation=1', 1)
INITIAL_EXTENT = f'R5VK world extent={VALUES["vid_mode"]} generation=1 serial=1'
FIRST_RESIZE = 'R5VK world extent=1920x1080 generation=1 serial=2'
QUIET = ('R5VK other', 1)
SECTIONS = 'R5VK sections recorded wallmarks=1 emissive=0 equipment=1 grass=%d lods=1'
DROPPED = ('R5VK flat presented dev=1 serial=1 menu=1 count=3', 1)


def log(part, edit=None, head=HEAD, tail=TAIL):
    """A clean run of the part: every action once with its value, a presented frame every second, the level
    restarts and the named parallax omission while using ordinary terrain. edit changes the body."""
    body, grass = [], 14
    serial = 1
    if part == 'B2':
        body += [(f'{FRAME[0]} serial={serial}', 0), (INITIAL_EXTENT, 0)]
    for name, windows in check.expected(part):
        body.append((f'N7OPT entry {name}', 0))
        commanded = ''
        mode = ''
        for window in windows:
            kind, _, rest = window.partition(' ')
            command, _, value = rest.partition(' ')
            if kind == 'read':
                body.append((f'N7OPT read {name} {command}', 0))
            else:
                body.append((f'N7OPT {kind} {name} {rest}'.rstrip(), 0))
            if kind == 'set':
                commanded = value
            if command == 'vid_mode':
                mode = value
            if kind == 'load':
                body.append(('R5VK level uploaded generation=2', 1))
            if name == 'pnv_modes' and command == 'r_pnv_mode':
                body += [(f'R5VK collect DRAWN AGAIN {v}', 0) for v in ('night_vision', 'heat_vision')]
                if value != '0':
                    body.append((f'R5VK collect NOT DRAWN {"night" if value == "1" else "heat"}_vision', 0))
            if part == 'G':
                grass = 7 if name == 'grass_density' and value == '0.2' else 14
            if name == 'texture_filter' and value in ('4', '-1', '16'):
                detail = {'4': 'aniso=4 bias=-0.5', '-1': 'aniso=4 bias=-1', '16': 'aniso=16 bias=-1'}[value]
                body.append((f'{check.FILTER}{detail}, level has 16 -0.5; reload the level', 0))
            if name == 'grass_fraction' and '8.5' in value:
                body.append(('R5VK collect NOT DRAWN ssfx_grass_interactive', 0))
            if command == 'r_terrain_parallax_enable':
                action = 'NOT DRAWN' if value == 'on' else 'DRAWN AGAIN'
                body.append((f'R5VK collect {action} terrain_parallax', 0))
            for i in range(4):
                if part == 'G':
                    body.append((SECTIONS % grass, 0))
                if part == 'B2' and command == 'vid_restart' and mode and i == 0:
                    serial += 1
                    body.append((f'{FRAME[0]} serial={serial}', 1))
                    if serial == 2:
                        body.append((f'R5VK world first presented generation=1 serial={serial}', 0))
                    body.append((f'R5VK world extent={mode} generation=1 serial={serial}', 0))
                    mode = ''
                else:
                    body.append(FRAME)
            if name == 'parallax_at_load' and kind in ('load', 'loaded'):
                at_ = 'before_start' if kind == 'load' else 'after_upload'
                body.append((f'N7OPT reread {name} {at_} r_terrain_parallax_enable {commanded}', 0))
            if kind in ('set', 'read') and rest != 'vid_restart':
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
    def assert_passes(self, text, part='A'):
        lines, passed = check.check(text, '0', part)
        self.assertTrue(passed, '\n'.join(lines))
        return '\n'.join(lines)

    def assert_fails(self, text, why, part='A', exit_text='0'):
        lines, passed = check.check(text, exit_text, part)
        self.assertFalse(passed, '\n'.join(lines))
        self.assertIn(why, '\n'.join(lines))

    def test_clean_parts_pass(self):
        for part, entries in PARTS.items():
            self.assertIn(f'entries={entries}/{entries} faults=0', self.assert_passes(log(part), part))

    def test_script_makes_what_the_list_asks(self):
        for part in PARTS:
            made = []
            for kind, text, _ in maker.steps(part, VALUES):
                if kind == 'mark':
                    made.append((text, []))
                elif made and kind in ('cmd', 'vid'):
                    made[-1][1].append(f'set {text}')
                elif made and kind == 'load':
                    made[-1][1].extend(['load', 'loaded'])
                elif made and kind == 'read':
                    made[-1][1].append(f'read {text}')
            listed = check.expected(part)
            self.assertEqual([name for name, _ in made], [name for name, _ in listed])
            for (name, logged), (_, wanted) in zip(made, listed):
                self.assertEqual(len(logged), len(wanted), name)
                self.assertTrue(all(map(check.follows, logged, wanted)), f'{name}: {logged} / {wanted}')

    def test_named_cases_are_in_the_list(self):
        listed = {name: windows for part in PARTS for name, windows in check.expected(part)}
        self.assertEqual(listed['texture_filter'][:2], ['set r__tf_aniso 4', 'set r__tf_mipbias -1'])
        self.assertEqual([name for name, _ in check.expected('G')], ['grass_fraction', 'grass_density'])
        self.assertIn('8.5', listed['grass_fraction'][0])
        self.assertIn('r__detail_density', listed['grass_density'][0])

    def test_case_lost_by_the_script_is_still_asked_for(self):
        def edit(body):
            return body[:at(body, 'N7OPT entry texture_filter')] + body[at(body, 'N7OPT done'):]
        self.assert_fails(log('B1', edit), 'missing: texture_filter', part='B1')

    def test_named_case_proofs(self):
        self.assert_fails(log('B1', without(check.FILTER)), 'want one with aniso=4 bias=-0.5', part='B1')
        self.assert_fails(log('G', without('R5VK collect NOT DRAWN', 'grass_fraction')), 'did not reach the route',
                          part='G')

    def test_zero_entries(self):
        self.assert_fails(log('A', lambda body: [('N7OPT done', 0)]), 'entries: 0 in the log')

    def test_missing_entry_and_restore(self):
        def edit(body):
            return body[:at(body, 'N7OPT entry visor')] + body[at(body, 'N7OPT entry gas_mask'):]
        self.assert_fails(log('A', edit), 'missing: visor')
        self.assert_fails(log('A', without('N7OPT set ssfx_lut ssfx_lut (0,0,0,0)')), 'ssfx_lut: logged')

    def test_validation(self):
        noisy = after('N7OPT entry visor', ('R5VK game validation error: VUID-x bad', 0))
        self.assert_fails(log('A', noisy), 'validation: ')
        self.assert_fails(log('A', head=HEAD[:1]), 'validation: ')

    def test_refusals(self):
        self.assert_fails(log('A', after('N7OPT set visor', failed('visor'))), 'refused visor')
        self.assert_fails(log('A', lambda body: [failed('rain')] + body), 'token=rain')
        row = ('R5VK collect submit dropped dev=1 play=1 token=pass_missing fatal=0', 0)
        self.assert_fails(log('A', after('N7OPT set visor', row)), 'refused pass_missing')

    def test_done_exactly_once(self):
        self.assert_fails(log('A', lambda body: body[:-1]), 'no "N7OPT done"')
        self.assert_fails(log('A', lambda body: body + [('N7OPT done', 0)]), '2 times')

    def test_errors_to_the_end_of_the_log(self):
        for line in (('! R5VK something broke', 0), failed('rain')):
            self.assert_fails(log('A', lambda body: body + [line]), line[0])
        self.assert_passes(log('A', lambda body: body + [('LEVELUI error incomplete_selection 0 of 3', 0)]))
        self.assert_fails(log('A'), 'exit=timeout', exit_text='timeout')

    def test_unknown_command_anywhere_fails_every_option_part(self):
        for part in PARTS:
            for where, text in (('startup', 'unknown command: bad'),
                                ('entry', 'UNKNOWN COMMAND: bad'),
                                ('after_done', 'Unknown Command: bad')):
                with self.subTest(part=part, where=where):
                    row = (text, 0)
                    if where == 'startup':
                        edit = lambda body: [row] + body
                    elif where == 'entry':
                        edit = after('N7OPT entry ', row)
                    else:
                        edit = lambda body: body + [row]
                    self.assert_fails(log(part, edit), text, part=part)

    def test_parallax_refusal_fails_even_with_a_visible_hud(self):
        start = 'N7OPT set parallax_at_load r_terrain_parallax_enable off'
        for token in ('terrain_parallax', 'terrain_parallax_reload'):
            self.assert_fails(log('A', after(start, failed(token), DROPPED)), 'refused terrain')
        self.assert_fails(log('A', after(start, failed('rain'))), 'refused rain')
        for entry in ('parallax_in_play', 'height_fog_off'):
            self.assert_fails(log('A', after(f'N7OPT set {entry}', failed('terrain_parallax'))), 'refused terrain')

    def test_silence_after_terrain_change_is_a_gap(self):
        def silent(body):
            i = at(body, 'N7OPT set parallax_at_load r_terrain_parallax_enable off')
            return body[:i + 1] + [QUIET] * 4 + body[i + 5:]
        self.assert_fails(log('A', silent), 'no presented frame for')

    def test_recovery_bound_only_across_load_and_size_change(self):
        def wait(seconds, start):
            return after(start, ('R5VK other', seconds))
        self.assert_passes(log('A', wait(20, 'N7OPT load parallax_at_load')))
        self.assert_fails(log('A', wait(31, 'N7OPT load parallax_at_load')), 'from the restart to the first view')
        self.assert_passes(log('B2', wait(20, 'N7OPT set vid_mode vid_restart')), 'B2')
        self.assert_fails(log('A', wait(5, 'N7OPT set visor')), 'no presented frame for')

    def test_the_gap_runs_from_the_last_presented_frame(self):
        # 20 s before a restart and 20 s after it: each under 30 s, the picture was still for 40 s.
        def edit(body):
            i = at(body, 'N7OPT load parallax_at_load')
            return body[:i] + [('R5VK other', 20), body[i], ('R5VK other', 20)] + body[i + 1:]
        # Two 20 s stalls, 1 s to upload and 1 s to present the first world frame.
        self.assert_fails(log('A', edit), 'no presented frame for 42')

    def test_resize_drop_only_until_the_next_frame_after_a_size_change(self):
        row = failed('view_extent_mismatch')
        for start in ('N7OPT set vid_mode vid_restart', 'N7OPT set vid_mode vid_mode 1920x1080'):
            self.assert_passes(log('B2', after(start, row)), 'B2')

        def late(body):
            i = at(body, 'N7OPT set vid_mode vid_restart') + 2
            return body[:i] + [row] + body[i:]
        self.assert_fails(log('B2', late), 'outside a resize', part='B2')
        self.assert_fails(log('B1', after('N7OPT set fov', row)), 'outside a resize', part='B1')

    def test_value_that_did_not_change(self):
        self.assert_fails(log('A', without('N7OPT value', 'visor')), 'visor: NOT EXERCISED')
        stuck = lambda body: [(t.replace('value fov fov 140', 'value fov fov 67.5'), s) for t, s in body]
        self.assert_fails(log('B1', stuck), 'fov: NOT EXERCISED', part='B1')
        self.assertTrue(check.same('(0.500000, 0.000000)', '(0.5,0)'))
        self.assertTrue(check.same('5.00000', '5'))
        self.assertFalse(check.same('off', 'on'))

    def test_restart_must_upload_the_level(self):
        self.assert_fails(log('A', without('R5VK level uploaded', 'parallax_at_load')), 'no level upload')

    def test_parallax_needs_the_omission_and_world_on_both_loads(self):
        for name in ('parallax_in_play', 'parallax_at_load'):
            self.assert_fails(log('A', without('R5VK collect NOT DRAWN terrain_parallax', name)),
                              'missing NOT DRAWN terrain_parallax')
        self.assert_fails(log('A', without('R5VK collect DRAWN AGAIN terrain_parallax', 'parallax_at_load')),
                          'omission off after load')
        for load in (0, 1):
            def lost(body):
                j = [k for k, line in enumerate(body) if line[0].startswith('N7OPT loaded parallax_at_load')][load]
                return body[:j + 1] + [DROPPED] * 4 + body[j + 5:]
            self.assert_fails(log('A', lost), 'parallax_at_load: PICTURE LOST')

    def test_stuck_collector_after_high_terrain_load(self):
        def stuck(body):
            i = at(body, 'N7OPT loaded parallax_at_load')
            return body[:i] + [('LEVELIVE error shadow_leaf_rejected', 0)] + [
                QUIET if row == FRAME else row for row in body[i:]]
        self.assert_fails(log('A', stuck), 'parallax_at_load: PICTURE LOST')

    def test_pnv_modes_need_their_lines_and_the_picture(self):
        for mode, line in (('1', 'night_vision'), ('2', 'heat_vision')):
            gone = without(f'R5VK collect NOT DRAWN {line}', 'pnv_modes')
            self.assert_fails(log('A', gone), f'r_pnv_mode {mode}: no {line} line')
        self.assert_fails(log('A', after('N7OPT set pnv_modes r_pnv_mode 3', failed('heat_vision'))), 'refused heat')
        self.assertIn('NOT TESTED: the night-vision key', self.assert_passes(log('A')))

    def test_parallax_value_must_survive_the_restart(self):
        for at_ in ('before_start', 'after_upload'):
            def reset(body, at_=at_):
                old = f'reread parallax_at_load {at_} r_terrain_parallax_enable on'
                return [(t.replace(old, old[:-2] + 'off'), s) for t, s in body]
            self.assert_fails(log('A', reset),
                              f'reads "off" {at_}, commanded "on"; last command before it: load parallax_at_load')
        self.assert_fails(log('A', without('N7OPT reread', 'parallax_at_load')), 'reads "" before_start')

    def test_restart_part_alone(self):
        self.assert_passes(log('R'), 'R')
        self.assert_fails(log('R', without('R5VK level uploaded')), 'no level upload', part='R')
        self.assert_fails(log('R', without('R5VK world presented')), 'level_restart: PICTURE LOST', part='R')

    def test_pinned_setting_line_is_listed_not_failed(self):
        row = ('R5VK collect NOT DRAWN r2_ls_depth_scale', 0)
        report = self.assert_passes(log('B1', after('N7OPT set fov', row)), 'B1')
        self.assertIn('fov: draws on with NOT DRAWN (r2_ls_depth_scale)', report)

    def test_main_exits_non_zero(self):
        with tempfile.TemporaryDirectory() as d:
            game, code = Path(d, 'game.log'), Path(d, 'exit.txt')
            game.write_text(log('A'), encoding='utf-8')
            code.write_text('0', encoding='utf-8')
            self.assertEqual(check.main(['', str(game), str(code), 'A']), 0)
            code.write_text('1', encoding='utf-8')
            self.assertEqual(check.main(['', str(game), str(code), 'A']), 1)

    def test_r4_startup_command_requires_native_swapchain_and_exact_position(self):
        prefix = '[31.12.26 01:15:37.133] [17792] '
        start = prefix + 'Starting INPUT device...'
        unknown = prefix + '! Unknown command: renderer'
        config = prefix + 'Executing config-script "v4.ltx"...'
        proof = prefix + 'Disabled via -nodlssg switch (using native D3D11 SwapChain).'
        good = [start, unknown, config, proof]
        def result(rows, renderer='R4'):
            return check.check_owner('\n'.join(rows), '0', renderer)[1]
        self.assertEqual(result(good), 'PASS')
        for bad in (good + [unknown], [start, config, unknown, proof],
                    [start, unknown, proof, config], [start, unknown, proof],
                    [start, unknown + '2', config, proof], good[:-1],
                    [start, unknown.replace('17792', '17793'), config, proof],
                    good + ['R5VK requested=renderer_r5_vk']):
            self.assertEqual(result(bad), 'FAIL', bad)
        self.assertEqual(result(good + OWNER_HEAD + [OWNER_FIRST, OWNER_TAIL], 'Vulkan'), 'FAIL')

    def test_owner_session_needs_the_renderer_line_and_a_clean_end(self):
        vulkan = '\n'.join(OWNER_HEAD + [OWNER_FIRST, 'R5VK collect NOT DRAWN scope_lens', OWNER_TAIL])
        r4 = f'CommandLine: ["xrEngine.exe" -nodlssg]\n* [DLSS-G Bridge] Disabled ({check.R4_PROOF}).'

        def result(text, renderer, code='0'):
            lines, verdict = check.check_owner(text, code, renderer)
            return verdict == 'PASS', '\n'.join(lines)
        for text, renderer in ((vulkan, 'Vulkan'), (r4, 'R4')):
            self.assertTrue(result(text, renderer)[0], result(text, renderer)[1])
            self.assertFalse(result(text, renderer, '1')[0])
            self.assertFalse(result(text + '\nLEVELIVE error x', renderer)[0])
            for unknown in ('unknown command: bad', 'UNKNOWN COMMAND: bad'):
                self.assertFalse(result(text + '\n' + unknown, renderer)[0])
        self.assertFalse(result(vulkan.replace(OWNER_FIRST, ''), 'Vulkan')[0])
        self.assertFalse(result('no renderer line at all', 'R4')[0])
        self.assertFalse(result(r4 + '\nR5VK requested=renderer_r5_vk', 'R4')[0])
        self.assertIn('OPEN NOT DRAWN new_name', result(vulkan + '\nR5VK collect NOT DRAWN new_name', 'Vulkan')[1])

    def restart_faults(self, *events):
        """events: (seconds after the previous one, text) around one level restart."""
        when, lines = datetime(2026, 12, 28, 12), []
        for seconds, text in ((0, 'N7OPT entry level_restart'), (1, FRAME[0]), (1, 'N7OPT load level_restart x'),
                              *events, (1, 'N7OPT done')):
            when += timedelta(seconds=seconds)
            lines.append(f'[{when:%d.%m.%y %H:%M:%S}.000] [1] {text}')
        return check.parse(lines)[2]

    def test_restart_old_frames_then_a_load_pass(self):
        self.assertEqual(self.restart_faults((0, FRAME[0]), (2, check.UPLOADED), (5, FRAME[0])), [])

    def test_restart_world_never_returns(self):
        faults = self.restart_faults((0, FRAME[0]), (2, check.UPLOADED))
        self.assertIn('no view after the last restart', ' '.join(faults))

    def test_restart_over_the_allowance(self):
        faults = self.restart_faults((0, FRAME[0]), (26, check.UPLOADED), (5, FRAME[0]))
        self.assertIn('from the restart to the first view', ' '.join(faults))

    def test_restart_three_second_rule_returns_with_the_new_level(self):
        faults = self.restart_faults((0, FRAME[0]), (2, check.UPLOADED), (5, FRAME[0]), (4, FRAME[0]))
        self.assertIn('no presented frame for 4.0 s', ' '.join(faults))

    def test_restart_old_level_refusal_is_not_the_first_view(self):
        faults = self.restart_faults((0, failed('terrain_parallax')[0]), (2, check.UPLOADED))
        self.assertIn('no view after the last restart', ' '.join(faults))

    def test_patch_takes_the_vanilla_actor_script(self):
        script = b'function actor_binder:update(delta)\r\n\tobject_binder.update(self, delta)\r\nend\r\n'
        out = maker.patch(script, b'HOOK')
        self.assertIn(b'object_binder.update(self, delta)\r\n\tn7_game_step()\r\nend', out)
        self.assertTrue(out.startswith(b'HOOK\r\n'))
        for bad in (b'', script * 2):
            with self.assertRaises(ValueError):
                maker.patch(bad, b'HOOK')

    def test_patch_puts_the_hook_before_a_comment_that_never_closes(self):
        script = (b'function actor_binder:update(delta)\r\n\tobject_binder.update(self, delta)\r\nend\r\n'
                  b'/**\r\nprintf(1)\r\n/**/\r\n')
        out = maker.patch(script, b'HOOK')
        self.assertLess(out.index(b'HOOK'), out.index(b'/**'))
        self.assertEqual(out.replace(b'HOOK\r\n', b'', 1).replace(b'\r\n\tn7_game_step()', b'', 1), script)

    def test_hook_restarts_the_level_and_logs_values(self):
        for part in PARTS:
            code = maker.hook(maker.steps(part, VALUES))
            self.assertIn('get_console():execute("disconnect")', code)
            self.assertIn('N7OPT value ', code)
            self.assertIn('N7OPT read ', code)
            self.assertIn('"^%S+"', code)
            self.assertNotIn('load n7opt', code)

    def test_pins(self):
        with tempfile.TemporaryDirectory() as d:
            exe, listing = Path(d, 'xrEngine.exe'), Path(d, 'expected')
            exe.write_bytes(b'one')
            listing.write_text(f'{hashlib.sha256(b"one").hexdigest()} *{exe}\n', encoding='utf-8')
            self.assertEqual(check.main(['', '--pins', str(listing), str(exe)]), 0)
            exe.write_bytes(b'two')
            self.assertEqual(check.main(['', '--pins', str(listing), str(exe)]), 1)
            self.assertEqual(check.main(['', '--pins', str(listing)]), 1)

    def test_owner_session_needs_every_line(self):
        lines = OWNER_HEAD + [OWNER_FIRST, OWNER_TAIL]

        def report(body):
            out, verdict = check.check_owner('\n'.join(body), '0', 'Vulkan')
            return verdict, '\n'.join(out)
        verdict, text = report(lines)
        self.assertEqual(verdict, 'PASS', text)
        self.assertIn('validation not used', text)
        self.assertNotIn('0 validation errors', text)
        for drop in range(len(lines)):
            if lines[drop].startswith('CommandLine'):
                continue
            self.assertEqual(report(lines[:drop] + lines[drop + 1:])[0], 'FAIL', lines[drop])
        for old, new in (('validation=0', 'validation=1'), ('verify=on', 'verify=off'), ('log off', 'log on'),
                         ('validationErrors=0', 'validationErrors=1'),
                         ('presented=9', 'presented=0')):
            self.assertEqual(report([line.replace(old, new) for line in lines])[0], 'FAIL', new)
        self.assertEqual(report(lines + ['R5VK game validation error: VUID-x bad'])[0], 'FAIL')
        self.assertEqual(report(lines + ['LEVELIVE error x'])[0], 'FAIL')

    def test_owner_has_three_results(self):
        def result(*extra, code='0'):
            lines = OWNER_HEAD + [OWNER_FIRST] + list(extra) + [OWNER_TAIL]
            return check.check_owner('\n'.join(lines), code, 'Vulkan')[1]
        self.assertEqual(result('R5VK collect NOT DRAWN scope_lens', 'R5VK collect NOT DRAWN rain'), 'PASS')
        self.assertEqual(result('R5VK collect NOT DRAWN screenshot', 'R5VK collect NOT DRAWN window_rectangles'), 'PASS')
        self.assertEqual(result('R5VK collect NOT DRAWN screenshot_failed'), 'OPEN')
        self.assertEqual(result('R5VK collect NOT DRAWN height_fog_off'), 'OPEN')
        self.assertEqual(result('R5VK collect NOT DRAWN texture_filter_change aniso=4'), 'OPEN')
        self.assertEqual(result('R5VK collect NOT DRAWN height_fog_off', code='1'), 'FAIL')
        self.assertEqual(check.OWNER_CODES, {'PASS': 0, 'FAIL': 1, 'OPEN': 3})

    def test_frame_log_off_refuses_every_part(self):
        for part in ('R', 'A', 'B1', 'B2', 'G'):
            body = log(part, lambda lines: without('R5VK sections recorded')(
                without('R5VK flat presented')(without('R5VK world presented')(lines))))
            self.assertFalse(check.check(body, '0', part)[1], part)

    def test_owner_reports_begun_and_presented(self):
        def report(teardown):
            out, verdict = check.check_owner('\n'.join(OWNER_HEAD + [OWNER_FIRST, teardown]), '0', 'Vulkan')
            return verdict, '\n'.join(out)
        verdict, text = report(OWNER_TAIL.replace('begun=9', 'begun=14'))
        self.assertEqual(verdict, 'PASS', text)
        self.assertIn('teardown begun=14 presented=9', text)
        verdict, text = report(OWNER_TAIL.replace('begun=9', 'begun=15'))
        self.assertEqual(verdict, 'OPEN', text)
        self.assertIn('teardown begun=15 presented=9', text)
        self.assertEqual(report(OWNER_TAIL.replace('begun=9 ', ''))[0], 'OPEN')

    def test_owner_first_presented_needs_generation_and_serial(self):
        for line in ('R5VK world first presented ', 'R5VK world first presented generation=1',
                     'R5VK world first presented serial=1', 'R5VK world first presented generation=x serial=1'):
            self.assertEqual(check.check_owner('\n'.join(OWNER_HEAD + [line, OWNER_TAIL]), '0', 'Vulkan')[1], 'FAIL', line)

    # The closing review's B10 probes (V6_CRITERIA_CLOSING.md).
    def test_probe_done_moved_to_the_front(self):
        def front(body):
            return [body[-1]] + body[:-1]
        self.assert_fails(log('A', front), 'after "N7OPT done": N7OPT entry ssfx_lut')
        self.assert_fails(log('A', lambda body: body + [('N7OPT value visor r2_mask off', 0)]), 'after "N7OPT done"')

    def test_probe_pause_between_vid_mode_and_vid_restart(self):
        pause = after('N7OPT set vid_mode vid_mode 1280x720', ('R5VK other', 15))
        self.assert_fails(log('B2', pause), 'no presented frame for', part='B2')

    def test_vid_mode_is_followed_at_once_by_vid_restart(self):
        steps = maker.steps('B2', VALUES)
        for i, (kind, text, seconds) in enumerate(steps):
            if text.startswith('vid_mode '):
                self.assertEqual((seconds, steps[i + 1][1]), (0, 'vid_restart'))
        def no_frames(body):  # the vid_mode window itself shows nothing
            i = at(body, 'N7OPT set vid_mode vid_mode 1920x1080')
            j = at(body, 'N7OPT value vid_mode vid_mode 1920x1080')
            return body[:i + 1] + body[j:]
        self.assert_passes(log('B2', no_frames), 'B2')

    def test_vid_restart_requires_a_known_prior_extent(self):
        self.assert_fails(log('B2', without(INITIAL_EXTENT)), 'no presented extent before vid_restart', part='B2')

    def test_each_vid_restart_needs_a_matching_changed_extent(self):
        original = log('B2')
        for marker in (FIRST_RESIZE, 'R5VK world extent=1280x720', 'R5VK world extent=2560x1440 generation=1 serial=4'):
            with self.subTest(marker=marker):
                self.assert_fails(log('B2', without(marker)), 'vid_mode: NOT EXERCISED', part='B2')
        for wrong in ('extent=1600x900', 'generation=2', 'serial=1'):
            with self.subTest(wrong=wrong):
                field, _, _ = wrong.partition('=')
                marker = ' '.join(wrong if word.startswith(f'{field}=') else word for word in FIRST_RESIZE.split())
                self.assert_fails(original.replace(FIRST_RESIZE, marker), 'vid_mode: NOT EXERCISED', part='B2')
        same_extent = INITIAL_EXTENT.replace(VALUES['vid_mode'], '1920x1080')
        self.assert_fails(original.replace(INITIAL_EXTENT, same_extent),
                          'no presented extent change from 1920x1080 to 1920x1080', part='B2')

    def test_vid_restart_ignores_extent_proof_outside_its_window(self):
        def move_proof(body, destination):
            end = at(body, FIRST_RESIZE) + 1
            proof = body[end - 3:end]
            body = body[:end - 3] + body[end:]
            return after(destination, *proof)(body)

        for destination in ('N7OPT set vid_mode vid_mode 1920x1080', 'N7OPT set vid_mode vid_mode 1280x720'):
            with self.subTest(destination=destination):
                self.assert_fails(log('B2', lambda body: move_proof(body, destination)),
                                  'vid_mode: NOT EXERCISED', part='B2')

    def test_vid_restart_rejects_an_extent_detached_from_its_present(self):
        edit = after('R5VK world first presented generation=1 serial=2', QUIET)
        self.assert_fails(log('B2', edit), 'vid_mode: NOT EXERCISED', part='B2')

    def test_vid_restart_rejects_a_transient_change(self):
        revert = after(FIRST_RESIZE, (f'{FRAME[0]} serial=22', 0),
                       ('R5VK world extent=2560x1440 generation=1 serial=22', 0))
        self.assert_fails(log('B2', revert), 'no presented extent change from 2560x1440 to 1920x1080', part='B2')

    def test_vid_restart_refusal_alone_does_not_prove_resize(self):
        def refuse(body):
            start = at(body, 'N7OPT set vid_mode vid_restart') + 1
            end = at(body, 'N7OPT set vid_mode vid_mode 1280x720')
            return body[:start] + [failed('view_extent_mismatch'), DROPPED] + body[end:]

        self.assert_fails(log('B2', refuse), 'vid_mode: NOT EXERCISED', part='B2')

    def test_probe_filter_line_twice_or_in_the_wrong_window(self):
        line = f'{check.FILTER}aniso=4 bias=-1, level has 16 -0.5; reload the level'
        again = after('N7OPT set texture_filter r__tf_aniso 4', (line, 0))
        self.assert_fails(log('B1', again), 'texture_filter: NOT EXERCISED', part='B1')
        elsewhere = after('N7OPT set fov', (line, 0))
        self.assert_fails(log('B1', elsewhere), 'bias=-1 2 times in the log', part='B1')

        def late(body):  # the first change's line shows only in the next command's window
            i = next(i for i, (t, _) in enumerate(body) if t.startswith(f'{check.FILTER}aniso=4 bias=-0.5'))
            moved = body[i]
            body = body[:i] + body[i + 1:]
            j = at(body, 'N7OPT set texture_filter r__tf_mipbias -1') + 1
            return body[:j] + [moved] + body[j:]
        self.assert_fails(log('B1', late), 'texture_filter: NOT EXERCISED', part='B1')

    def test_probe_grass_that_never_shows_an_effect(self):
        def batches(change):
            return lambda body: [(SECTIONS % change(int(t.split('grass=')[1].split()[0])), s) if 'grass=' in t
                                 else (t, s) for t, s in body]
        # No batch line at all, as the probe had it: world frames and readbacks only.
        self.assert_fails(log('G', without('R5VK sections')), 'no grass batch count', part='G')
        self.assert_fails(log('G', batches(lambda n: 0)), '0 grass batches', part='G')
        self.assert_fails(log('G', batches(lambda n: 14)), 'unchanged median grass batches 14', part='G')

    def test_grass_density_prints_medians_and_missing_counts_fail(self):
        report = self.assert_passes(log('G'), 'G')
        self.assertIn('grass_density second-half median grass batches: 7, 14', report)

        def missing_first(body):
            start = at(body, 'N7OPT set grass_density r__detail_density 0.2')
            end = at(body, 'N7OPT set grass_density r__detail_density 0.6')
            return (body[:start + 1]
                    + [row for row in body[start + 1:end] if not row[0].startswith('R5VK sections')]
                    + body[end:])

        lines, passed = check.check(log('G', missing_first), '0', 'G')
        self.assertFalse(passed)
        report = '\n'.join(lines)
        self.assertIn('no grass batch count', report)
        self.assertIn('grass_density second-half median grass batches: missing, 14', report)


if __name__ == '__main__':
    unittest.main()

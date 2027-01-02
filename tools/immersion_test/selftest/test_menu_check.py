"""Offline self-test for menu_check.py.

Run: python -I tools/immersion_test/selftest/test_menu_check.py
Needs python stdlib and ffmpeg/ffprobe on PATH; no game.
Byline: Kimi K3.2 Flash
"""
import csv
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS_DIR = HERE.parent
MENU_CHECK = TOOLS_DIR / 'menu_check.py'
sys.path.insert(0, str(TOOLS_DIR))
import menu_check  # noqa: E402


def smoke_rows(hud_moves=True):
    rows = []
    for i in range(61):
        t = i * 20.0
        ui = 1 if 200.0 <= t < 800.0 else 0
        marker = {40.0: 'idle', 200.0: 'open', 500.0: 'held', 800.0: 'closed'}.get(t, '')
        hud_yaw = 0.6 if (ui == 1 and hud_moves) else 0.0
        r = {c: '0' for c in menu_check.REQUIRED_COLS}
        r.update({'frame': str(i), 't_ms': str(t), 'dt': '0.01', 'marker': marker, 'ui_menu': str(ui),
                  'hud_yaw': str(hud_yaw), 'active_section': 'wpn_val', 'scope_section': 'wpn_addon_scope',
                  'addon_flags': '1', 'inv_count': '78', 'ammo': '20', 'cam_y.out': '0'})
        rows.append(r)
    return rows


class MenuCheckSelfTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp_obj = tempfile.TemporaryDirectory()
        cls.tmp = Path(cls.tmp_obj.name)
        cls.master = cls.tmp / 'master.mp4'
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error',
                        '-f', 'lavfi', '-i', 'color=c=white:s=160x90:r=60:d=0.2',
                        '-f', 'lavfi', '-i', 'color=c=black:s=160x90:r=60:d=3.0',
                        '-filter_complex', '[0:v][1:v]concat=n=2:v=1:a=0,format=yuv420p[v]',
                        '-map', '[v]', '-c:v', 'libx264', '-pix_fmt', 'yuv420p', str(cls.master)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp_obj.cleanup()

    def make_run(self, name, rows=None, omit_file=None):
        d = self.tmp / name
        d.mkdir(parents=True, exist_ok=True)
        (d / 'video.mp4').write_bytes((self.master).read_bytes())
        if omit_file != 'game.log':
            (d / 'game.log').write_text('immersion_replay: done frames=61 csv=x\n', encoding='utf-8')
        if omit_file != 'video.mp4':
            pass
        elif (d / 'video.mp4').exists():
            (d / 'video.mp4').unlink()
        (d / 'meta.json').write_text(json.dumps({'label': name, 'scenario': 'menu_smoke.imr', 'exit_reason': 'done'}), encoding='utf-8')
        rs = smoke_rows() if rows is None else rows
        with (d / 'sample.csv').open('w', encoding='utf-8', newline='') as fh:
            w = csv.DictWriter(fh, fieldnames=menu_check.REQUIRED_COLS)
            w.writeheader()
            w.writerows(rs)
        return d

    def cli(self, *args):
        return subprocess.run([sys.executable, '-I', str(MENU_CHECK), *map(str, args)], capture_output=True, text=True)

    def test_pass_single_and_pair(self):
        r1 = self.make_run('good1')
        out1 = self.tmp / 'out_single'
        p = self.cli(r1, '--out', out1)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        s = json.loads((out1 / 'summary.json').read_text(encoding='utf-8'))
        self.assertTrue(s['pass'])
        for m in ('idle', 'open', 'held', 'closed'):
            self.assertTrue((out1 / 'stills' / f'{m}.png').is_file(), f'missing still {m}')

        r2 = self.make_run('good2')
        outp = self.tmp / 'out_pair'
        p2 = self.cli(r1, r2, '--out', outp)
        self.assertEqual(p2.returncode, 0, p2.stdout + p2.stderr)
        self.assertTrue((outp / 'side_by_side.mp4').stat().st_size > 0)
        html = (outp / 'index.html').read_text(encoding='utf-8')
        self.assertIn('side_by_side.mp4', html)
        self.assertGreaterEqual(html.count('href='), 2)
        self.assertGreaterEqual(html.count('video.mp4'), 2)

    def test_deliberately_bad_rule_input_fails(self):
        bad = self.make_run('bad_rule', smoke_rows(hud_moves=False))
        out = self.tmp / 'out_bad_rule'
        p = self.cli(bad, '--out', out)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn('FAIL', p.stdout)
        self.assertFalse(json.loads((out / 'summary.json').read_text(encoding='utf-8'))['pass'])

    def test_structural_failures_fail_loudly(self):
        rs = smoke_rows()
        for r in rs:
            if r['marker'] == 'closed':
                r['marker'] = ''
        d1 = self.make_run('missing_marker', rs)
        p1 = self.cli(d1, '--out', self.tmp / 'out_mm')
        self.assertNotEqual(p1.returncode, 0)
        self.assertIn('missing markers', p1.stderr)

        d2 = self.make_run('empty_csv', [])
        p2 = self.cli(d2, '--out', self.tmp / 'out_empty')
        self.assertNotEqual(p2.returncode, 0)

        d3 = self.make_run('missing_log', omit_file='game.log')
        p3 = self.cli(d3, '--out', self.tmp / 'out_ml')
        self.assertNotEqual(p3.returncode, 0)
        self.assertIn('missing required file game.log', p3.stderr)

    def test_b4_finding_verdict_logic(self):
        base = []
        t = 0.0
        for d in (50, 150, 250, 400, 900):
            r_open = {'t_ms': str(t), 'ui_menu': '1', 'marker': f'open_{d}', 'ammo': '20', 'shot_yaw_err': '0', 'shot_pitch_err': '0'}
            t += 20.0
            r_close = {'t_ms': str(t), 'ui_menu': '0', 'marker': f'close_{d}', 'ammo': '20', 'shot_yaw_err': '0', 'shot_pitch_err': '0'}
            t += float(d)
            r_shot = {'t_ms': str(t), 'ui_menu': '0', 'marker': f'shot_{d}', 'ammo': '19', 'shot_yaw_err': '0.0', 'shot_pitch_err': '0.0'}
            t += 200.0
            base += [r_open, r_close, r_shot]
        meta = {'exit_reason': 'done', '_log_text': 'immersion_replay: done frames=1 csv=x\n'}
        clean = menu_check.check_rows('menu_fire_after_close', base, meta)
        self.assertEqual(clean['finding']['verdict'], 'not reproduced')
        self.assertTrue(clean['pass'], clean['checks'])

        early = [dict(r) for r in base]
        for r in early:
            if r['marker'] == 'shot_50':
                r['shot_yaw_err'] = '0.2'
        bad = menu_check.check_rows('menu_fire_after_close', early, meta)
        self.assertEqual(bad['finding']['verdict'], 'reproduced')
        self.assertFalse(bad['pass'])

        nofire = [dict(r) for r in base]
        for r in nofire:
            if r['marker'] == 'shot_50':
                r['ammo'] = '20'
        inc = menu_check.check_rows('menu_fire_after_close', nofire, meta)
        self.assertEqual(inc['finding']['verdict'], 'inconclusive')
        self.assertFalse(inc['pass'])

    def b5_rows(self, with_spike):
        rows = []
        for i in range(200):
            t = 100.0 + i * 20.0
            marker = {200.0: 'ctrl_start', 1500.0: 'ctrl_settled', 1900.0: 'ctrl_done', 2100.0: 'b5_open',
                      2300.0: 'b5_closed', 2400.0: 'b5_ads_start', 3700.0: 'b5_settled'}.get(t, '')
            ui = 1 if 2100.0 <= t < 2300.0 else 0
            z = 0.0
            if 220.0 <= t < 1500.0:
                z = min(1.0, 0.2 * (1 + (t - 220.0) / 20.0))
            elif 1500.0 <= t < 1900.0:
                z = 1.0
            if 2420.0 <= t < 3700.0:
                z = min(1.0, 0.2 * (1 + (t - 2420.0) / 20.0))
            elif t >= 3700.0:
                z = 1.0
            hy = 0.0
            if with_spike and 2520.0 <= t <= 2560.0:
                hy = 0.25
            r = {c: '0' for c in menu_check.REQUIRED_COLS}
            r.update({'frame': str(i), 't_ms': str(t), 'dt': '0.016', 'marker': marker, 'ui_menu': str(ui), 'zoom': str(z),
                      'hud_yaw': str(hy), 'active_section': 'wpn_val', 'scope_section': 'wpn_addon_scope',
                      'addon_flags': '1', 'inv_count': '78', 'ammo': '20', 'cam_y.out': '0'})
            rows.append(r)
        return rows

    def test_b5_transition_rule(self):
        meta = {'exit_reason': 'done', '_log_text': 'immersion_replay: done frames=1 csv=x\n'}
        clean = menu_check.check_rows('menu_ads_after_close', self.b5_rows(False), meta)
        self.assertEqual(clean['finding']['verdict'], 'not reproduced', clean)
        self.assertTrue(clean['pass'], clean['checks'])
        spike = menu_check.check_rows('menu_ads_after_close', self.b5_rows(True), meta)
        self.assertEqual(spike['finding']['verdict'], 'reproduced', spike)
        self.assertFalse(spike['pass'])

    def test_cli_fails_when_finding_reproduced_or_inconclusive(self):
        # Reproduced B4 finding through full CLI exits 1.
        rows = []
        t = 0.0
        all_rows = []
        for d in (50, 150, 250, 400, 900):
            all_rows.append({'t_ms': str(t), 'ui_menu': '1', 'marker': f'open_{d}', 'ammo': '20', 'zoom': '0'})
            t += 20.0
            all_rows.append({'t_ms': str(t), 'ui_menu': '0', 'marker': f'close_{d}', 'ammo': '20', 'zoom': '0'})
            t += float(d)
            all_rows.append({'t_ms': str(t), 'ui_menu': '0', 'marker': f'shot_{d}', 'ammo': '19', 'zoom': '0',
                             'shot_yaw_err': '0.3' if d == 50 else '0.0', 'shot_pitch_err': '0.0'})
            t += 200.0
        full = []
        r = {c: '0' for c in menu_check.REQUIRED_COLS}
        r.update({'t_ms': '0', 'dt': '0.016', 'marker': 'idle', 'ui_menu': '0', 'active_section': 'wpn_val', 'inv_count': '78'})
        full.append(r)
        for i, ar in enumerate(all_rows):
            row = dict(r)
            row.update(ar)
            row['frame'] = str(i + 1)
            if 'shot_yaw_err' not in ar:
                row['shot_yaw_err'] = '0.0'
                row['shot_pitch_err'] = '0.0'
            full.append(row)
        self.make_run('cli_b4_fail_dir', full)
        d = self.tmp / 'cli_b4_fail_dir'
        # point meta scenario at menu_fire_after_close
        (d / 'meta.json').write_text(json.dumps({'label': 'cli_b4', 'scenario': 'menu_fire_after_close.imr', 'exit_reason': 'done'}), encoding='utf-8')
        p = self.cli(d, '--out', self.tmp / 'out_cli_b4')
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        s = json.loads((self.tmp / 'out_cli_b4' / 'summary.json').read_text(encoding='utf-8'))
        self.assertFalse(s['pass'])
        self.assertEqual(s['finding']['verdict'], 'reproduced')


    def test_b2_async_settled_window_rule(self):
        rows = []
        for m, t, sec, sc, flags, inv, ui in [
            ('before', 50.0, 'wpn_ak74', '', '0', '9', '0'),
            ('equipped', 100.0, 'wpn_ak74', '', '0', '9', '0'),
            ('after_give', 150.0, 'wpn_ak74', '', '0', '9', '0'),
            ('menu_open', 200.0, 'wpn_ak74', '', '0', '9', '1'),
            ('pso_attached', 400.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '8', '1'),
            ('kobra_selected', 500.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '8', '1'),
            ('swapped', 510.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '8', '1'),
            ('after_2s', 2600.0, 'wpn_ak74_cobra', 'wpn_addon_scope_kobra', '1', '8', '1'),
            (None, 3000.0, 'wpn_ak74_cobra', 'wpn_addon_scope_kobra', '1', '8', '0'),
            ('after_close', 3500.0, 'wpn_ak74_cobra', 'wpn_addon_scope_kobra', '1', '8', '0'),
        ]:
            r = {c: '0' for c in menu_check.REQUIRED_COLS}
            inv_sec = 'bolt:1;wpn_addon_scope_kobra:1;wpn_ak74_pso:1' if t <= 510.0 else 'bolt:1;wpn_addon_scope_pso:1;wpn_ak74_cobra:1'
            r.update({'t_ms': str(t), 'dt': '0.016', 'marker': m or '', 'active_section': sec, 'scope_section': sc,
                      'addon_flags': flags, 'inv_count': inv, 'ui_menu': ui, 'inv_sections': inv_sec})
            rows.append(r)
        meta = {'exit_reason': 'done', '_log_text': 'immersion_replay: done frames=10 csv=x\n'}
        ok = menu_check.check_rows('menu_scope_swap', rows, meta)
        self.assertEqual(ok['finding']['verdict'], 'not reproduced', ok)
        self.assertTrue(ok['pass'], ok['checks'])
        bad_rows = [dict(r) for r in rows]
        for r in bad_rows:
            if float(r['t_ms']) >= 2600.0:
                r['scope_section'] = ''
                r['addon_flags'] = '0'
        bad = menu_check.check_rows('menu_scope_swap', bad_rows, meta)
        self.assertEqual(bad['finding']['verdict'], 'reproduced')
        self.assertFalse(bad['pass'])

        bad_inv_rows = [dict(r) for r in rows]
        for r in bad_inv_rows:
            if float(r['t_ms']) >= 2600.0:
                r['inv_sections'] = 'bolt:2;wpn_addon_scope_pso:1;wpn_ak74_cobra:1'
        bad_inv = menu_check.check_rows('menu_scope_swap', bad_inv_rows, meta)
        self.assertEqual(bad_inv['finding']['verdict'], 'reproduced')
        self.assertFalse(bad_inv['pass'])

    def test_menu_swap_close_100ms_rule(self):
        spec = [
            ('before', 100.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '7', '0', 'bolt:1;wpn_ak74_pso:1'),
            ('menu_open', 800.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '8', '1', 'bolt:1;wpn_addon_scope_kobra:1;wpn_ak74_pso:1'),
            ('kobra_selected', 1700.0, 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '8', '1', 'bolt:1;wpn_addon_scope_kobra:1;wpn_ak74_pso:1'),
            ('menu_closed_100', 1900.0, 'wpn_ak74', '', '0', '9', '0', 'bolt:1;wpn_addon_scope_kobra:1;wpn_addon_scope_pso:1;wpn_ak74:1'),
            (None, 3500.0, 'wpn_ak74_cobra', 'wpn_addon_scope_kobra', '1', '8', '0', 'bolt:1;wpn_addon_scope_pso:1;wpn_ak74_cobra:1'),
            ('after_wait', 5400.0, 'wpn_ak74_cobra', 'wpn_addon_scope_kobra', '1', '8', '0', 'bolt:1;wpn_addon_scope_pso:1;wpn_ak74_cobra:1'),
        ]
        rows = []
        for m, t, sec, sc, flags, inv, ui, isec in spec:
            r = {c: '0' for c in menu_check.REQUIRED_COLS}
            r.update({'t_ms': str(t), 'dt': '0.016', 'marker': m or '', 'active_section': sec, 'scope_section': sc,
                      'addon_flags': flags, 'inv_count': inv, 'ui_menu': ui, 'inv_sections': isec})
            rows.append(r)
        meta = {'exit_reason': 'done', '_log_text': 'immersion_replay: done frames=6 csv=x\n'}
        ok = menu_check.check_rows('menu_swap_close_100ms', rows, meta)
        self.assertTrue(ok['pass'], ok['checks'])
        bad_rows = [dict(r) for r in rows]
        for r in bad_rows:
            if float(r['t_ms']) >= 1900.0 and float(r['t_ms']) < 3000.0:
                r['ui_menu'] = '1'
        bad = menu_check.check_rows('menu_swap_close_100ms', bad_rows, meta)
        self.assertFalse(bad['pass'])

    def test_menu_swap_switch_weapon_rule(self):
        inv0 = 'bolt:1;wpn_abakan_pso:1;wpn_addon_scope_kobra:1;wpn_ak74_pso:1'
        inv_after = 'bolt:1;wpn_abakan_pso:1;wpn_addon_scope_kobra:1;wpn_addon_scope_pso:1;wpn_ak74:1'
        rows = []

        def push(t, m, sec, sc, fl, inv, isec):
            r = {c: '0' for c in menu_check.REQUIRED_COLS}
            r.update({'t_ms': str(t), 'dt': '0.016', 'marker': m or '', 'active_section': sec, 'scope_section': sc,
                      'addon_flags': fl, 'inv_count': inv, 'ui_menu': '0', 'inv_sections': isec})
            rows.append(r)

        push(80.0, 'abakan_pso_ready', 'wpn_abakan_pso', 'wpn_addon_scope_pso', '1', '9', inv0)
        push(100.0, 'ak_ready', 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '9', 'bolt:1;wpn_abakan_pso:1;wpn_addon_scope_kobra:1;wpn_ak74_pso:1')
        push(200.0, 'kobra_selected', 'wpn_ak74_pso', 'wpn_addon_scope_pso', '1', '9', inv0)
        push(220.0, 'swap_started', 'wpn_ak74', '', '0', '10', inv_after)
        for t in range(280, 4501, 40):
            push(float(t), 'weapon_switched' if t == 280 else '', 'wpn_abakan_pso', 'wpn_addon_scope_pso', '1', '10', inv_after)
        push(4360.0, 'after_4s', 'wpn_abakan_pso', 'wpn_addon_scope_pso', '1', '10', inv_after)
        meta = {'exit_reason': 'done', '_log_text': 'immersion_replay: done frames=200 csv=x\n'}
        ok = menu_check.check_rows('menu_swap_switch_weapon', rows, meta)
        self.assertTrue(ok['pass'], ok['checks'])

        bad_rows = [dict(r) for r in rows]
        for r in bad_rows:
            if float(r['t_ms']) >= 3800.0:
                r['active_section'] = 'wpn_abakan'
                r['scope_section'] = ''
                r['addon_flags'] = '0'
                r['inv_sections'] = 'bolt:1;wpn_abakan_pso:1;wpn_addon_scope_kobra:1;wpn_addon_scope_pso:2;wpn_ak74:1'
        bad = menu_check.check_rows('menu_swap_switch_weapon', bad_rows, meta)
        self.assertFalse(bad['pass'])

if __name__ == '__main__':
    unittest.main(verbosity=2)

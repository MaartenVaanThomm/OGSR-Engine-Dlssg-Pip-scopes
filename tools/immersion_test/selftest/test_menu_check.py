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

        nofire = [dict(r) for r in base]
        for r in nofire:
            if r['marker'] == 'shot_50':
                r['ammo'] = '20'
        inc = menu_check.check_rows('menu_fire_after_close', nofire, meta)
        self.assertEqual(inc['finding']['verdict'], 'inconclusive')
        self.assertFalse(inc['pass'])


if __name__ == '__main__':
    unittest.main(verbosity=2)

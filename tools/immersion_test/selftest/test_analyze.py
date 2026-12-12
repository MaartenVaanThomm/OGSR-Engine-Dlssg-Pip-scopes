"""Offline regression tests for analyze.py benchmark timing and lens image checks.

Run: python -I tools/immersion_test/selftest/test_analyze.py   (needs ffmpeg/ffprobe on PATH, no game)
Written by Claude Sonnet 5.5 (claude-sonnet-5-5).

Synthetic runs: 320x180 capture at 60 fps. The lens ROI (default 0.35,0.35,0.30,0.30) shows a texture that is a
function of the replay position (summed fixed dt), so two builds that run at different real speeds still show the
same picture at the same position. Run B can have a stretch with a flat lens whose colour changes every frame while
its pip flag reads 0.
"""
import csv, json, math, subprocess, sys, tempfile, unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ANALYZE = HERE.parent / 'analyze.py'
W, H, FPS = 320, 180, 60
ROI = (112, 63, 96, 54)  # x, y, w, h in pixels for the default ROI fractions
FLASH_AT = 0.25          # video time of the first flash row
DT = 1 / 60
PAT = bytes(int(128 + 60 * math.sin(i * 0.37) + 40 * math.sin(i * 0.11 + 1) + 25 * math.sin(i * 1.3)) for i in range(4000))

def speed_a(pos): return 1000 / 60
def speed_b(pos): return 1000 / 45 if pos < 2.0 else 1000 / 25  # real ms per replay step; variable

def build_rows(period_fn, flat=None, shade=None, overlay=False):
    """Replay rows: 8 flash rows with jittery dt, then fixed-dt rows. flat=(from_pos,to_pos) makes the lens flat with pip=0."""
    rows = []; t = 0.0; pos = 0.0
    for i, dt in enumerate([0.012, 0.03, 0.018, 0.025, 0.014, 0.02, 0.016, 0.022]):
        rows.append(dict(frame=i, t_ms=t, dt=dt, zoom=0, pip=0, marker='flash')); t += dt * 1000
    n = int(3.9 / DT)
    for k in range(n):
        zoomed = pos >= 0.5
        in_flat = bool(flat) and flat[0] <= pos < flat[1]
        in_shade = bool(shade) and shade[0] <= pos < shade[1]  # lens shows only colour + vignette + reticle, pip flag still 1
        rows.append(dict(frame=8 + k, t_ms=t, dt=DT, zoom=1 if zoomed else 0, pip=(0 if in_flat else 1) if zoomed else 0, marker='', pos=pos, flat=in_flat, shade=in_shade, overlay=overlay))
        t += period_fn(pos); pos += DT
    return rows

def frame_bytes(row, rng):
    if row is None: return bytes(W * H)
    if row['marker'] == 'flash': return b'\xff' * (W * H)
    rx, ry, rw, rh = ROI; img = bytearray(W * H)
    if row.get('shade'):
        for y in range(ry, ry + rh): img[y * W + rx:y * W + rx + rw] = bytes(100 + (x * 30) // rw for x in range(rw))
    elif row['flat']:
        rng[0] = (rng[0] * 1103515245 + 12345) & 0x7fffffff; c = 40 + (rng[0] >> 8) % 170
        line = bytes([c]) * rw
        for y in range(ry, ry + rh): img[y * W + rx:y * W + rx + rw] = line
    else:
        shift = round(row['pos'] * 120)
        for y in range(ry, ry + rh): img[y * W + rx:y * W + rx + rw] = PAT[shift + y * 2: shift + y * 2 + rw]
    if row.get('overlay') and row['zoom']:  # fixed reticle (cross + ticks) and a dark housing frame over the lens, like the real scope
        cx, cy = rx + rw // 2, ry + rh // 2
        for x in range(rx, rx + rw): img[cy * W + x] = 255
        for y in range(ry, ry + rh): img[y * W + cx] = 255
        for k in range(-40, 41, 10): img[(cy + 2) * W + cx + k] = 255
        for x in range(rx, rx + rw):
            for y in (ry, ry + 1, ry + rh - 2, ry + rh - 1): img[y * W + x] = 10
    return bytes(img)

def make_run(d, label, rows, bench=None, scenario='synthetic'):
    d.mkdir(parents=True, exist_ok=True)
    fields = ['frame', 't_ms', 'dt', 'zoom', 'z', 'pip', 'in_dx', 'in_dy', 'cam_yaw', 'cam_pitch', 'actions', 'marker']
    with (d / 'synthetic_20260101_000000.csv').open('w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=fields, extrasaction='ignore'); w.writeheader()
        for r in rows: w.writerow(dict(r, z=r['zoom'], in_dx=0, in_dy=0, cam_yaw=0, cam_pitch=0, actions=''))
    ff = subprocess.Popen(['ffmpeg', '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'gray', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                           '-c:v', 'libx264', '-crf', '0', '-pix_fmt', 'yuv420p', str(d / 'video.mp4')], stdin=subprocess.PIPE)
    rng = [12345]; cur = None; idx = 0
    for n in range(int((rows[-1]['t_ms'] / 1000 + FLASH_AT + 0.3) * FPS)):
        tv = n / FPS - FLASH_AT
        while idx < len(rows) and rows[idx]['t_ms'] / 1000 <= tv + 1e-9: cur = rows[idx]; idx += 1
        ff.stdin.write(frame_bytes(cur if tv >= 0 else None, rng))
    ff.stdin.close(); assert ff.wait() == 0
    (d / 'meta.json').write_text(json.dumps({'label': label, 'scenario': f'C:\\x\\{scenario}.imr'}), encoding='utf-8')
    if bench is not None:
        with (d / 'synthetic_20260101_000000.bench.csv').open('w', newline='', encoding='utf-8') as f:
            w = csv.writer(f); w.writerow('seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran'.split(','))
            for r in bench: w.writerow(r)

def bench_rows(ms, n=200, seg=1, pip=1):
    rows = [[seg, 0, pip, i * ms, ms, 1.0, 1, 1, 10, 1, 1, 1] for i in range(n)]
    rows += [[seg, 0, pip, 0, 500.0, 1.0, 1, 0, 10, 1, 1, 1] for _ in range(5)]  # uncounted warm-up spikes must be ignored
    return rows

def analyze(a, b, out, *extra):
    r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(a), str(b), '--out', str(out), *extra], capture_output=True, text=True)
    if r.returncode: raise AssertionError(r.stderr + r.stdout)
    return json.loads((Path(out) / 'summary.json').read_text(encoding='utf-8')), r.stdout

class FlatContinuityTests(unittest.TestCase):
    def test_runs_break_at_unzoomed_and_unmapped_rows(self):
        sys.path.insert(0, str(HERE.parent))
        try:
            import lens_bench
        finally:
            sys.path.pop(0)
        rows = [dict(fi=i, zoomed=i < 4 or i >= 8, pip=1) for i in range(12)]
        p = dict(label='two short entries', stats_cache={}, thumbs=[bytes(range(48)) * 48] * 12, rows=rows)
        self.assertEqual(lens_bench.flat_check(p, lens_bench.DEFAULTS)['flat_frames'], 0)
        for gap in (dict(fi=4, zoomed=False, pip=1), dict(fi=None, zoomed=True, pip=1)):
            with self.subTest(gap=gap):
                rows = [dict(fi=i, zoomed=True, pip=1) for i in range(4)] + [gap] + [dict(fi=i, zoomed=True, pip=1) for i in range(4, 8)]
                p = dict(label='gap', stats_cache={i: (i * 20, 0, 0) for i in range(8)}, thumbs=[], rows=rows)
                result = lens_bench.flat_check(p, lens_bench.DEFAULTS)
                self.assertEqual(result['flat_frames'], 8)
                self.assertEqual(result['longest_flat_run'], 4)
                self.assertEqual(result['flat_changing'], 6)
                p['stats_cache'] = {i: (i * 20, lens_bench.DEFAULTS['flat_std'] + 1, 0) for i in range(8)}
                self.assertEqual(lens_bench.flat_check(p, lens_bench.DEFAULTS)['flat_frames'], 0)
        rows = [dict(fi=i // 2, zoomed=True, pip=1) for i in range(16)]
        p = dict(label='duplicates', stats_cache={i: (i * 20, 0, 0) for i in range(8)}, thumbs=[], rows=rows)
        result = lens_bench.flat_check(p, lens_bench.DEFAULTS)
        self.assertEqual((result['flat_frames'], result['longest_flat_run'], result['flat_changing']), (8, 8, 7))

class AnalyzeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(); root = Path(cls.tmp.name); cls.root = root
        make_run(root / 'ok_a', 'base', build_rows(speed_a), bench_rows(10.0))
        make_run(root / 'ok_b', 'cand', build_rows(speed_b), bench_rows(12.0, 150) + bench_rows(8.0, 60, seg=2, pip=0))
        make_run(root / 'flat_b', 'flat', build_rows(speed_b, flat=(1.5, 2.0)), None)
        make_run(root / 'ret_ok', 'reticle_ok', build_rows(speed_a, overlay=True), bench_rows(10.0))
        make_run(root / 'ret_shade', 'reticle_shade', build_rows(speed_a, shade=(1.5, 2.0), overlay=True), bench_rows(10.0))

    @classmethod
    def tearDownClass(cls): cls.tmp.cleanup()

    def test_variable_speed_pairs_by_replay_position(self):
        s, _ = analyze(self.root / 'ok_a', self.root / 'ok_b', self.root / 'o1')
        c = s['compare']
        self.assertGreater(c['compared'], 100)
        self.assertLess(c['mad_mean'], 3.0, 'same simulated moment must look alike despite different real speeds')
        self.assertEqual(c['diff_flagged'], 0)
        self.assertEqual(s['lens'][0]['flat_frames'], 0); self.assertEqual(s['lens'][1]['flat_frames'], 0)
        self.assertEqual(s['flagged'], [])
        self.assertEqual(s['compare']['pip_mismatch'], 0)

    def test_bench_stats_use_counted_rows_and_deltas(self):
        s, _ = analyze(self.root / 'ok_a', self.root / 'ok_b', self.root / 'o2')
        a, b = s['bench']
        self.assertEqual(a['groups']['all counted']['n'], 200); self.assertAlmostEqual(a['groups']['all counted']['mean_ms'], 10.0)
        self.assertAlmostEqual(a['groups']['all counted']['p99_ms'], 10.0)  # the 500 ms uncounted rows are ignored
        self.assertEqual(b['groups']['all counted']['n'], 210)
        d = {x['group']: x for x in s['bench_deltas']}
        self.assertAlmostEqual(d['seg 1 pip=1']['mean_ms'], 2.0); self.assertAlmostEqual(d['seg 1 pip=1']['mean_ms_pct'], 20.0)
        texts = ' '.join(f['text'] for f in s['flags'])
        self.assertIn('seg 2 pip=0: present in cand bench only', texts)
        self.assertIn('only 60 counted frames', texts)  # below --min-bench-frames, in B's seg 2

    def test_missing_bench_and_invalid_rows_are_flagged(self):
        s, _ = analyze(self.root / 'ok_a', self.root / 'flat_b', self.root / 'o3')
        self.assertTrue(any(f['level'] == 'error' and 'bench CSV missing for flat' in f['text'] for f in s['flags']))
        bad = self.root / 'bad_a'
        make_run(bad, 'bad', build_rows(speed_a), [[1, 0, 1, 0, 'abc', 0, 1, 1, 10, 1, 1, 1], [1, 0, 1, 0, -3, 0, 1, 1, 10, 1, 1, 1], [1, 0, 1, 0, 10, 0, 1, 1, 10, 1, 1, 0]] + bench_rows(10.0, 130))
        s, _ = analyze(bad, self.root / 'ok_b', self.root / 'o4')
        texts = ' '.join(f['text'] for f in s['flags'])
        self.assertIn('2 counted bench rows have a missing, non-numeric or non-positive frame_ms', texts)
        self.assertIn('pip_ran=0', texts)

    def test_unaimed_pip_enabled_frames_need_no_pass_but_aimed_ones_do(self):
        # Header and column order are the real BenchFrameCsvHeader(); pip=cvar enabled, aimed=zoomed in scope.
        cycle = bench_rows(10.0, 130)
        cycle += [[1, 0, 1, i, 25.0, 0.0, 0, 1, 0, 0, 1, 0] for i in range(10)]  # scope_cycles transition: pip=1 aimed=0 pip_ran=0
        ok = self.root / 'cycle_a'; make_run(ok, 'cycle', build_rows(speed_a), cycle)
        s, _ = analyze(ok, self.root / 'ok_b', self.root / 'o6')
        self.assertFalse(any('pip_ran=0' in f['text'] for f in s['flags']))
        self.assertEqual(s['bench'][0]['groups']['all counted']['n'], 140)  # transition timings are kept
        bad = self.root / 'nopass_a'
        make_run(bad, 'nopass', build_rows(speed_a), bench_rows(10.0, 130) + [[1, 0, 1, i, 10.0, 0.0, 1, 1, 10, 1, 1, 0] for i in range(3)])
        s, _ = analyze(bad, self.root / 'ok_b', self.root / 'o7')
        self.assertTrue(any(f['level'] == 'error' and '3 counted aimed pip=1 frames report pip_ran=0' in f['text'] for f in s['flags']))

    def test_flat_changing_lens_is_flagged_even_with_pip_flag_zero(self):
        s, out = analyze(self.root / 'ok_a', self.root / 'flat_b', self.root / 'o5')
        a, b = s['lens']
        self.assertEqual(a['flat_frames'], 0)
        self.assertGreaterEqual(b['flat_frames'], 15)
        self.assertGreaterEqual(b['flat_changing'], 10)
        self.assertGreater(b['zoomed_pip0_rows'], 0)
        self.assertGreaterEqual(s['compare']['diff_flagged'], 10)
        positions = [e['pos'] for e in s['flagged']]
        self.assertTrue(all(1.45 <= p <= 2.05 for p in positions), positions)
        self.assertTrue(any('flat flat' in r for e in s['flagged'] for r in e['reasons']))
        self.assertTrue((self.root / 'o5' / 'strip_flagged.png').exists())
        self.assertTrue((self.root / 'o5' / 'side_by_side.mp4').exists())
        html = (self.root / 'o5' / 'report.html').read_text(encoding='utf-8')
        self.assertIn('strip_flagged.png', html); self.assertIn('flat lens', html)

    def test_healthy_lens_with_reticle_and_housing_is_not_flat(self):
        r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(self.root / 'ret_ok'), '--out', str(self.root / 'o8'), '--fail-on-flags'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        s = json.loads((self.root / 'o8' / 'summary.json').read_text(encoding='utf-8'))
        self.assertEqual(s['lens'][0]['flat_frames'], 0)

    def test_shaded_lens_with_reticle_is_flat_despite_high_std(self):
        # Gradient + reticle + housing keep the ROI std far above flat_std, so only the detail (Laplacian) test can see it.
        r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(self.root / 'ret_shade'), '--out', str(self.root / 'o9'), '--fail-on-flags'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        s = json.loads((self.root / 'o9' / 'summary.json').read_text(encoding='utf-8'))
        self.assertGreaterEqual(s['lens'][0]['flat_frames'], 25)
        self.assertLessEqual(s['lens'][0]['flat_frames'], 35)
        self.assertGreaterEqual(s['lens'][0]['longest_flat_run'], 25)

    def test_short_dip_below_flat_run_is_ignored(self):
        r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(self.root / 'ret_shade'), '--out', str(self.root / 'o10'), '--flat-run', '100'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        s = json.loads((self.root / 'o10' / 'summary.json').read_text(encoding='utf-8'))
        self.assertEqual(s['lens'][0]['flat_frames'], 0)

    def test_fail_on_flags_fails_when_lens_check_raises(self):
        code = ('import sys; sys.path.insert(0, sys.argv[1]); import analyze, lens_bench\n'
                'def boom(*a, **k): raise ValueError("synthetic decode failure")\n'
                'lens_bench.analyze = boom; sys.argv = ["analyze.py"] + sys.argv[2:]; analyze.main()')
        r = subprocess.run([sys.executable, '-I', '-c', code, str(HERE.parent), str(self.root / 'ok_a'), '--out', str(self.root / 'o11'), '--fail-on-flags'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn('lens check failed', r.stderr + r.stdout)

    def test_single_run_and_roi_option(self):
        r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(self.root / 'flat_b'), '--out', str(self.root / 'o6'), '--lens-roi', '0.4,0.4,0.2,0.2', '--fail-on-flags'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 3, r.stderr)
        s = json.loads((self.root / 'o6' / 'summary.json').read_text(encoding='utf-8'))
        self.assertGreaterEqual(s['lens'][0]['flat_frames'], 15)

    def test_suite_folders_make_one_section_per_scenario(self):
        for side, src in (('A', 'ok_a'), ('B', 'flat_b')):
            for sc in ('flick', 'walk & # %'):
                d = self.root / 'suite' / side / sc; d.mkdir(parents=True)
                for f in (self.root / src).iterdir(): (d / f.name).write_bytes(f.read_bytes())
        r = subprocess.run([sys.executable, '-I', str(ANALYZE), str(self.root / 'suite' / 'A'), str(self.root / 'suite' / 'B'), '--out', str(self.root / 'o7')], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        idx = (self.root / 'o7' / 'index.html').read_text(encoding='utf-8')
        self.assertEqual(idx.count('<h2>'), 2)
        for sc, url in (('flick', 'flick'), ('walk & # %', 'walk%20%26%20%23%20%25')):
            report_dir = self.root / 'o7' / sc
            self.assertTrue((report_dir / 'strip_flagged.png').exists())
            self.assertIn(f'href="{url}/report.html"', idx)
            self.assertIn(f'src="{url}/strip_flagged.png"', idx)
            self.assertIn('src="strip_flagged.png"', (report_dir / 'report.html').read_text(encoding='utf-8'))

if __name__ == '__main__':
    unittest.main(verbosity=2)

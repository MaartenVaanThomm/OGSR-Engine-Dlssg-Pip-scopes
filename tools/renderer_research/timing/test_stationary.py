import unittest
import csv
import json
import subprocess
import sys
import tempfile
from copy import deepcopy
from pathlib import Path

import stationary
from test_r4_log import ENABLED, SUMMARY, sample, copies


def fixture():
    rows = []
    for i in range(402):
        inside = i < 400
        rows.append(dict(seg='0' if inside else '-1', pip='1', frame_ms='10', aimed='1',
                         counted='1' if inside else '0', snap_ok='1', pip_ran='1',
                         replay_frame=str(i + 267), play_frame=str(i + 250), engine_frame=str(i + 1000),
                         seg_name='still' if inside else '', marker='seg:still' if i == 0 else 'seg_end' if i == 400 else '',
                         flash='0', zoomed='1', last_sample='1' if i == 401 else '0'))
    lines = ['immersion_replay: start c:\\test.imr csv=c:\\replay.csv',
             '[pip_bench] replay started tag=test fixed_dt=0.010000 csv=c:\\bench.csv',
             'immersion_replay: marker seg:still frame=267', 'R4ALIGN start 1000',
             'immersion_replay: marker seg_end frame=667',
             '[pip_bench] replay finished reason=replay_done completed=1 csv_ok=1 rows=402 counted=400 tag=test csv=c:\\bench.csv',
             'immersion_replay: done frames=402 csv=c:\\replay.csv']
    return lines, rows


def queries():
    lines = [ENABLED]
    for i in range(256):
        f = 1064 + i
        for view, invocation, base in (('pip', 2*i+1, 0), ('main', 2*i+2, 100)):
            lines.extend((sample(f, view, invocation, base), copies(f, view, invocation)))
    return lines + [SUMMARY]


def draw():
    return ['R4DRAW begin 1064', 'R4DRAW scope pip static 0', 'R4DRAW scope pip dynamic 0',
            'R4DRAW scope main static 0', 'R4DRAW scope main dynamic 0', 'R4DRAW end 1064 0']


def gaps():
    return [f'R4GAP {1064+i} {view} {2*i+j} ' + ' '.join(str(base + x) for x in (20, 21, 22, 23, 24, 25, 30))
            for i in range(256) for view, j, base in (('pip', 1, 0), ('main', 2, 100))]


def sun():
    cpu_records, gpu_records = [], []
    for i in range(256):
        for view, invocation, base in (('pip', 2*i+1, 0), ('main', 2*i+2, 100)):
            frame = 1064 + i
            t = 1 + (2*i + (view == 'main')) * 100
            cpu_records.append(f'R4SUN {frame} {view} 1000 {t} {t+2} {t+3} {t+4} {t+5} {t+15} {t+1} {t+16} {t+17} {t+35}')
            for index in range(3):
                f = t + 18 + index * 5
                cpu_records.append(f'R4CAS {frame} {view} {index} {t+5} {t+6} {t+12} {f} {f+2} {f+3} {f+4}')
            gpu_records.append(f'R4SUNGPU {frame} {view} {invocation} {base+24} {base+24} {base+24} {base+24} {base+24} {base+25}')
    return cpu_records + list(reversed(gpu_records))


def cpu():
    lines = ['R4CPU begin 1064 1000']
    for i in range(256):
        frame, t = 1064 + i, 100 * i
        for view in ('pip', 'main'):
            mode = 'sync' if view == 'pip' else 'apply'
            lines.append(f'R4CPU view {frame} {view} {t} {t+1} {t+2} {t+3} {t+4} {t+5} {t+6} {mode} {t+7} {t+9} {mode} {t+10} {t+13} {t+14}')
            t += 20
        lines.append(f'R4CPU present {frame} {t} {t+1}')
    return lines + ['R4CPU end 1319 256']


def cpu_detail():
    lines = ['R4CPU begin 1064 1000']
    for i in range(256):
        frame, t = 1064 + i, 100 * i
        for view in ('pip', 'main'):
            mode = 'sync' if view == 'pip' else 'apply'
            lines.append(f'R4CPU view {frame} {view} {t} {t+1} {t+2} {t+3} {t+4} {t+5} {t+6} {mode} {t+7} {t+9} {mode} {t+10} {t+18} {t+19}')
            lines.append(f'R4CPU sun {frame} {view} ' + (f'{t+11} {t+12} draw {t+13} {t+14} {t+16} {t+17}' if view == 'pip' else '0 0 none 0 0 0 0'))
            t += 25
        lines.extend((f'R4CPU swap {frame} {t} {t+2}', f'R4CPU present {frame} {t+3} {t+4}'))
    return lines + ['R4CPU end 1319 256']


class StationaryTests(unittest.TestCase):
    def check(self, lines, rows, mode='control'):
        return stationary.validate(lines, rows, mode, r'c:\bench.csv')

    def test_sun_statistics_and_rejections(self):
        lines, rows = fixture()
        good = sun()
        capture = self.check(lines + queries() + gaps() + good, rows, 'sun')['capture']['sun_views']
        for view in ('pip', 'main'):
            for name, duration in [('calc_schedule', 2), ('draw_duration', 10), ('wait', 15),
                                   ('cascade_0_finish', 2), ('cascade_2_execute', 1),
                                   ('gpu_cascade_2', 1), ('gpu_sun_remaining', 0)]:
                self.assertEqual(capture[view][name], {'count': 256, 'mean_ms': duration, 'p95_ms': duration})
        cases = [good[:-1], good + [good[0]],
                 [good[0].replace(' 3 4 5 ', ' 5 4 5 ')] + good[1:],
                 good[:1] + [good[1].replace(' pip 0 ', ' pip 1 ')] + good[2:],
                 good[:1] + [good[1].replace(' 19 21 ', ' 22 21 ')] + good[2:],
                 good[:-1] + [good[-1] + ' 0'],
                 good[:-1] + [good[-1].replace(' 24 25', ' 24 26')]]
        for case in cases:
            with self.subTest(case=case[:2]), self.assertRaises(ValueError):
                self.check(lines + queries() + gaps() + case, rows, 'sun')
        for mode, extra in [('control', []), ('queries', queries()), ('gap', queries() + gaps()),
                            ('draw', draw()), ('cpu', cpu()), ('cpu-detail', cpu_detail())]:
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                self.check(lines + extra + good, rows, mode)

    def test_sun_cpu_causality(self):
        samples = [{'frame': 1064 + i, 'view': view, 'invocation': 2*i+j,
                    'frequency': 1000} for i in range(256)
                   for view, j in (('pip', 1), ('main', 2))]
        records = sun()
        cpu_records, gpu_records = records[:2048], records[2048:]
        def check(cpu):
            return stationary.sun_capture(cpu, gpu_records, gaps(), samples)
        check(cpu_records)  # sync precedes calc begin; cascade recording overlaps.
        def changed(record_index, field, value):
            result = cpu_records.copy()
            parts = result[record_index].split()
            parts[field] = str(value)
            result[record_index] = ' '.join(parts)
            return result
        cases = [changed(0, 4, 0),       # zero QPC
                 changed(1, 4, 0),       # zero cascade QPC
                 changed(4, 3, 2000),    # frequency change
                 changed(0, 4, 3),       # sync before enqueue (both positive)
                 changed(1, 4, 5),       # enqueue before draw begin
                 changed(1, 6, 17),      # recording after draw end
                 changed(1, 7, 17),      # finish before flush
                 changed(1, 10, 37),     # execute after flush
                 changed(2, 7, 22),      # previous execute overlaps next finish
                 changed(4, 4, 30),      # next view overlaps
                 cpu_records[4:8] + cpu_records[:4] + cpu_records[8:]]
        for case in cases:
            with self.subTest(first=case[:5]), self.assertRaises(ValueError):
                check(case)

    def test_gap_statistics_and_precision(self):
        lines, rows = fixture()
        report = self.check(lines + queries() + list(reversed(gaps())), rows, 'gap')['capture']['gap_views']
        for view in ('pip', 'main'):
            for name, value in zip(('light_wait_occq', 'scene_part1', 'depth_decision', 'wallmarks',
                                    'rain', 'sun', 'emissive', 'tail'), (0, 1, 1, 1, 1, 1, 5, 0)):
                self.assertEqual(report[view][name], {'count': 256, 'mean_ms': value, 'p95_ms': value})
        base = 2**63
        sample_data = [{'frame': 1, 'view': view, 'invocation': i, 't2': base,
                        't3': base + 8, 'frequency': 1000} for i, view in enumerate(('pip', 'main'))]
        records = [f"R4GAP 1 {s['view']} {s['invocation']} " + ' '.join(str(base + i) for i in range(1, 8)) for s in sample_data]
        self.assertEqual(stationary.gap_capture(records, sample_data)['pip']['tail']['mean_ms'], 1)

    def test_gap_rejections(self):
        lines, rows = fixture()
        good = gaps()
        cases = [good[:-1], good + [good[0]],
                 [good[0].replace('1064', '1063', 1)] + good[1:],
                 [good[0].replace('pip 1', 'main 1')] + good[1:],
                 [good[0].replace('pip 1', 'pip 2')] + good[1:],
                 [good[0].replace(' 20 21', ' 19 21')] + good[1:],
                 [good[0].replace(' 20 21', ' 22 21')] + good[1:],
                 [good[0].replace(' 25 30', ' 25 31')] + good[1:],
                 [good[0].replace(' 20 21', ' -1 21')] + good[1:],
                 [good[0] + ' 0'] + good[1:],
                 [good[0].replace(' 20 21', ' 18446744073709551616 21')] + good[1:]]
        for case in cases:
            with self.subTest(first=case[0]), self.assertRaises(ValueError):
                self.check(lines + queries() + case, rows, 'gap')
        for mode, extra in [('control', []), ('queries', queries()), ('draw', draw()),
                            ('cpu', cpu()), ('cpu-detail', cpu_detail())]:
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                self.check(lines + extra + good, rows, mode)

    def test_valid_modes(self):
        lines, rows = fixture()
        for mode, extra in [('control', []), ('queries', queries()), ('draw', draw()), ('cpu', cpu())]:
            with self.subTest(mode=mode):
                report = self.check(lines + extra, rows, mode)
                self.assertEqual(report['counted'], 400)
                self.assertEqual(report['frame_ms_p95'], 10)

    def test_cpu_statistics_and_matched_window(self):
        lines, rows = fixture()
        for row in rows[64:320]:
            row['frame_ms'] = '20'
        report = self.check(lines + cpu(), rows, 'cpu')
        self.assertEqual(report['matched_frame_ms'], {'count': 256, 'mean_ms': 20, 'p95_ms': 20})
        for view, rain in [('pip', 'rain_sync'), ('main', 'rain_apply')]:
            spans = report['capture']['views'][view]
            self.assertEqual(spans['light'], {'count': 256, 'mean_ms': 1, 'p95_ms': 1})
            self.assertEqual(spans[rain], {'count': 256, 'mean_ms': 2, 'p95_ms': 2})
            self.assertEqual(spans['sun_sync' if view == 'pip' else 'sun_apply']['mean_ms'], 3)
        self.assertEqual(report['capture']['present_cpu']['mean_ms'], 1)

    def test_cpu_rejections(self):
        lines, rows = fixture()
        good = cpu()
        cases = [good[:-1], good + ['R4CPU error bad'],
                 [good[0].replace('1000', '0')] + good[1:],
                 good[:1] + [good[1].replace('pip', 'main')] + good[2:],
                 good[:1] + [good[1].replace('sync', 'apply', 1)] + good[2:],
                 good[:1] + [good[1].replace(' 0 1 2 ', ' -1 1 2 ')] + good[2:],
                 good[:1] + [good[1].replace(' 0 1 2 ', ' 9223372036854775808 1 2 ')] + good[2:],
                 good[:2] + [good[2].replace(' 20 21 ', ' 1 21 ')] + good[3:],
                 good + draw(), good + queries()]
        for records in cases:
            with self.subTest(records=records[:2]), self.assertRaises(ValueError):
                self.check(lines + records, rows, 'cpu')
        for mode, extra in [('control', []), ('draw', draw()), ('queries', queries())]:
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                self.check(lines + extra + good, rows, mode)
        off = good.copy()
        off[1] = 'R4CPU view 1064 pip 0 1 2 3 4 5 6 sync 7 8 off 0 0 11'
        self.check(lines + off, rows, 'cpu')
        off[1] = off[1].replace('off 0 0', 'off 9 10')
        with self.assertRaises(ValueError):
            self.check(lines + off, rows, 'cpu')

    def test_cpu_detail_statistics(self):
        lines, rows = fixture()
        report = self.check(lines + cpu_detail(), rows, 'cpu-detail')['capture']
        pip = report['views']['pip']
        for name, value in [('sun_sync', 8), ('sun_calc_wait', 1), ('sun_draw', 1),
                            ('sun_flush', 1), ('sun_unassigned', 5)]:
            self.assertEqual(pip[name], {'count': 256, 'mean_ms': value, 'p95_ms': value})
        self.assertEqual(report['swap_wait']['mean_ms'], 2)
        self.assertNotIn('sun_unassigned', report['views']['main'])
        good = cpu_detail()
        good[2] = 'R4CPU sun 1064 pip 0 0 inline 13 14 16 17'
        result = self.check(lines + good, rows, 'cpu-detail')['capture']['views']['pip']
        self.assertEqual(result['sun_calc_wait']['count'], 255)
        self.assertEqual(result['sun_inline']['count'], 1)
        good[1] = good[1].replace('sync 10 18', 'off 0 0')
        good[2] = 'R4CPU sun 1064 pip 0 0 none 0 0 0 0'
        self.check(lines + good, rows, 'cpu-detail')

    def test_cpu_detail_rejections(self):
        lines, rows = fixture()
        good = cpu_detail()
        cases = []
        for index, replacement in [(2, 'R4CPU sun 1064 main 11 12 draw 13 14 16 17'),
                                   (2, 'R4CPU sun 1064 pip 11 12 none 13 14 16 17'),
                                   (2, 'R4CPU sun 1064 pip 11 14 draw 13 14 16 17'),
                                   (2, 'R4CPU sun 1064 pip 9 12 draw 13 14 16 17'),
                                   (2, 'R4CPU sun 1064 pip 0 0 draw 13 14 16 19'),
                                   (4, 'R4CPU sun 1064 main 0 0 none 1 0 0 0'),
                                   (5, 'R4CPU swap 1064 43 45'),
                                   (5, 'R4CPU swap 1064 50 54')]:
            case = good.copy()
            case[index] = replacement
            cases.append(case)
        cases.extend([good[:2] + good[3:], good[:2] + ['unrelated'] + good[2:],
                      good[:5] + good[6:], good + [good[2]], cpu()])
        for case in cases:
            with self.subTest(case=case[:6]), self.assertRaises(ValueError):
                self.check(lines + case, rows, 'cpu-detail')
        with self.assertRaises(ValueError):
            self.check(lines + good, rows, 'cpu')

    def test_pinned_scenario(self):
        lines, rows = fixture()
        self.assertEqual(self.check(lines, rows)['start_replay_frame'], 267)
        shifted = deepcopy(rows)
        for row in shifted:
            row['replay_frame'] = str(int(row['replay_frame']) - 1)
        shifted_lines = [line.replace('frame=267', 'frame=266').replace('frame=667', 'frame=666') for line in lines]
        self.assertEqual(self.check(shifted_lines, shifted)['start_replay_frame'], 266)
        shifted[0]['play_frame'] = '251'
        with self.assertRaises(ValueError):
            self.check(shifted_lines, shifted)
        shifted[0].pop('play_frame')
        with self.assertRaises(ValueError):
            self.check(shifted_lines, shifted)
        with self.assertRaises(ValueError):
            self.check([line.replace('0.010000', '0.016667') for line in lines], rows)
        for row in rows:
            row['replay_frame'] = str(int(row['replay_frame']) + 1)
        with self.assertRaises(ValueError):
            self.check(lines, rows)

    def test_rows_rejected(self):
        lines, original = fixture()
        for field, value in [('aimed', '0'), ('snap_ok', '0'), ('pip', '0'), ('pip_ran', '0'),
                             ('zoomed', '0'), ('flash', '1'), ('counted', '0'), ('last_sample', '1'),
                             ('frame_ms', 'nan'), ('engine_frame', '7'), ('replay_frame', '7'), ('seg_name', 'other')]:
            rows = deepcopy(original)
            rows[5][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.check(lines, rows)
        for mutate in (lambda r: r.pop(5), lambda r: r[400].update(marker=''),
                       lambda r: r[400].update(counted='1'), lambda r: r[0].pop('engine_frame')):
            rows = deepcopy(original)
            mutate(rows)
            with self.assertRaises((ValueError, KeyError)):
                self.check(lines, rows)

    def test_log_rejected(self):
        lines, rows = fixture()
        cases = [lines + ['R4ALIGN start 1000'], [x for x in lines if not x.startswith('R4ALIGN')],
                 lines + ['R4ALIGN nope'], lines + ['immersion_replay: error bad'],
                 [x.replace('counted=400', 'counted=399') for x in lines],
                 [x.replace('frame=667', 'frame=409') for x in lines], lines + draw()]
        for case in cases:
            with self.subTest(case=case[-1]), self.assertRaises(ValueError):
                self.check(case, rows)

    def test_capture_rejected(self):
        lines, rows = fixture()
        for extra, mode in [(queries()[:-1], 'queries'), (queries() + queries(), 'queries'),
                            ([x.replace('frame=1064', 'frame=1063') for x in queries()], 'queries'),
                            (draw()[:-1], 'draw'), ([x.replace('1064', '1065') for x in draw()], 'draw'),
                            (draw() + draw(), 'draw'), (draw() + queries(), 'draw')]:
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                self.check(lines + extra, rows, mode)

    def test_draw_offset(self):
        lines, rows = fixture()
        for offset in (64, 100, 319):
            frame = rows[offset]['engine_frame']
            capture = [line.replace('1064', frame) for line in draw()]
            report = stationary.validate(lines + capture, rows, 'draw', r'c:\bench.csv', draw_offset=offset)
            self.assertEqual(report['capture_start_engine_frame'], int(frame))
            self.assertEqual({pair['frame_id'] for pair in report['capture']['pairs']}, {int(frame)})
        for offset in (63, 320, -1, 64.0, True):
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                stationary.validate(lines + draw(), rows, 'draw', r'c:\bench.csv', draw_offset=offset)
        with self.assertRaises(ValueError):
            stationary.validate(lines + draw(), rows, 'draw', r'c:\bench.csv', draw_offset=100)
        with self.assertRaises(ValueError):
            stationary.validate(lines + draw() + draw(), rows, 'draw', r'c:\bench.csv')
        with self.assertRaises(ValueError):
            stationary.validate(lines, rows, 'control', r'c:\bench.csv', draw_offset=100)

    def test_draw_offset_cli(self):
        lines, rows = fixture()
        with tempfile.TemporaryDirectory() as directory:
            bench = Path(directory) / 'bench.csv'
            log = Path(directory) / 'game.log'
            with bench.open('w', encoding='utf-8', newline='') as stream:
                writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
                writer.writeheader()
                writer.writerows(rows)
            log.write_text('\n'.join(line.replace(r'c:\bench.csv', str(bench.resolve())) for line in
                                     lines + [line.replace('1064', '1319') for line in draw()]), encoding='utf-8')
            command = [sys.executable, '-B', str(Path(stationary.__file__)), str(log), str(bench)]
            good = subprocess.run(command + ['--mode', 'draw', '--draw-offset', '319'], capture_output=True, text=True)
            self.assertEqual(good.returncode, 0, good.stdout + good.stderr)
            self.assertEqual(json.loads(good.stdout)['capture_start_engine_frame'], 1319)
            for args in (['--mode', 'draw', '--draw-offset', '320'],
                         ['--mode', 'draw', '--draw-offset', '64'],
                         ['--mode', 'control', '--draw-offset', '64']):
                result = subprocess.run(command + args, capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertFalse(json.loads(result.stdout)['qualified'])


if __name__ == '__main__':
    unittest.main()

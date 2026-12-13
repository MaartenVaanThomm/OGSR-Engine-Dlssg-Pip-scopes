"""Compare capture-free replay pairs. No video or external Python packages required."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lens_bench as lb


def rows(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


def measure(folder, *, control=False):
    scenario = (folder / 'scenario.imr').read_bytes()
    meta = json.loads((folder / 'meta.json').read_text(encoding='utf-8-sig'))
    if (meta['exit_reason'] != 'done' or meta['timing_only'] is not True
            or meta['ffmpeg_command'] or (folder / 'video.mp4').exists()
            or meta['install_warnings']):
        raise ValueError(f'{folder}: incomplete, recorded or incompatible run')
    if hashlib.sha256(scenario).hexdigest() != meta['scenario_sha256'].lower():
        raise ValueError(f'{folder}: scenario hash mismatch')
    return validate_csv(folder, scenario, meta['save_sha256'], control=control)


def validate_csv(folder, scenario, save_hash, *, control=False):
    script = re.sub(r'#.*', '', scenario.decode('utf-8-sig'))
    expected = re.findall(r'(?im)^[ \t]*marker[ \t]+(seg:\S+|seg_end)\s*$', script)
    if not expected or expected[-1] != 'seg_end':
        raise ValueError('Timing scenarios require explicit segments ending in seg_end')
    bench, = folder.glob('*.bench.csv')
    motion = bench.with_name(bench.name.removesuffix('.bench.csv') + '.csv')
    samples = rows(bench)
    inputs = []
    markers = []
    active = ''
    labels = {}
    aimed_passes = 0
    for i, (b, m) in enumerate(zip(samples, rows(motion), strict=True)):
        if (b['replay_frame'] != str(i) or m['frame'] != str(i)
                or b['last_sample'] != str(int(i == len(samples)-1))):
            raise ValueError(f'{folder}: incomplete replay at frame {i}')
        if b['flash'] == '1':
            if b['counted'] != '0':
                raise ValueError('Flash frame counted')
            continue
        marker = b['marker']
        if marker.startswith('seg:') or marker == 'seg_end':
            markers.append(marker)
            active = marker[4:] if marker.startswith('seg:') else ''
        if (b['counted'] != str(int(bool(active))) or b['seg_name'] != active
                or b['play_frame'] != str(len(inputs))):
            raise ValueError(f'{folder}: inconsistent segment at frame {i}')
        if active:
            if b['snap_ok'] != '1' or any(b[k] not in ('0','1') for k in ('pip','aimed','pip_ran')):
                raise ValueError(f'{folder}: invalid renderer telemetry at frame {i}')
            if b['pip'] == b['aimed'] == b['pip_ran'] == '1':
                aimed_passes += 1
            labels[b['seg']] = active
        inputs.append((b['seg'], b['pip'], marker, m['dt'], m['actions'], m['in_dx'], m['in_dy']))
    if markers != expected or not labels:
        raise ValueError(f'{folder}: expected {expected}, found {markers}')
    if control and any(r['counted'] == '1' and (r['aimed'] != '0' or r['pip_ran'] != '0') for r in samples):
        raise ValueError(f'{folder}: unexpected PiP on control')
    if not control and not aimed_passes:
        raise ValueError(f'{folder}: no counted aimed PiP passes')
    result = lb.load_bench(bench, lb.DEFAULTS)
    if result['flags']:
        raise ValueError(f"{folder}: {result['flags']}")
    result['segments'] = labels
    result['aimed_passes'] = aimed_passes
    return result, (scenario, save_hash, inputs)


def compare(a, b):
    left, key_a = measure(a)
    right, key_b = measure(b)
    if key_a != key_b:
        raise ValueError('Scenario, save, segment or replay input mismatch')
    return dict(A=left, B=right, delta_B_minus_A=lb.bench_deltas(left, right))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('A', type=Path)
    parser.add_argument('B', type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    report = compare(args.A, args.B)
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / 'summary.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    for label in ('A', 'B'):
        stats = report[label]['groups']['all counted']
        print(f"{label}  {stats['n']} frames  {stats['mean_ms']:.3f} ms  "
              f"{stats['avg_fps']:.2f} FPS  1% low {stats['low1_fps']:.2f} FPS")

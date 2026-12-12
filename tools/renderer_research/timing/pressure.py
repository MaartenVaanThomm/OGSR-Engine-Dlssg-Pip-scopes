"""Measure repeated static submissions in the full R4 stationary workload."""
import argparse
import csv
import json
import ntpath
from pathlib import Path
import statistics

import legacy
import overhead
import series
import stationary
from series import require

ORDER = ('0a 01 1a 11 12 14 18 1b 2b 28 24 22 21 2a 32 34 3a 3b 38 31 '
         '41 48 4b 4a 44 42 54 52 5b 51 5a 58').split()


def counts(lines, first, factor):
    records = [line.split('R4DENSITY ')[-1].split() for line in lines if 'R4DENSITY' in line]
    require(len(records) == 512, 'missing or extra submission counts')
    totals = []
    for i, record in enumerate(records):
        require(len(record) == 7 and record[:3] == [str(first + i//2), ('pip','main')[i%2], str(factor)],
                'wrong frame, view or multiplier')
        require(all(v.isdecimal() and 0 < int(v) <= 8192 for v in record[3:]), 'invalid graph counts')
        totals.append(sum(map(int, record[3:])))
    return [totals[i]+totals[i+1] for i in range(0, 512, 2)]


def summarize(runs):
    def group(arms):
        values = [r['p95_ms'] for key, r in runs.items() if key[0] != '0' and key[1] in arms]
        return dict(median=statistics.median(values), low=min(values), high=max(values))
    budget = group('ab')['median']
    return dict(max_p95_ms=budget, stretch_p95_ms=.9*budget,
                arms={arm:group(arm) for arm in 'ab1248'},
                aa_spread_ms=[runs[f'{i}a']['p95_ms']-runs[f'{i}b']['p95_ms'] for i in range(1,6)])


def analyze(root):
    runs, builds, identity, previous = {}, {}, None, None
    for key in ORDER:
        folder = root / key
        meta = json.loads((folder/'run.json').read_text(encoding='utf-8-sig'), object_pairs_hook=series.unique_json)
        clean = key[1] in 'ab'
        require(meta['id'] == key and meta['exit'] == 0, 'bad run')
        start, end = map(series.timestamp, (meta['started'], meta['ended']))
        require(start < end and (previous is None or start >= previous), 'wrong run order')
        previous = end
        require(meta['args'] == '-nodlssg' + ('' if clean else ' -r4_stationary') + overhead.TAIL, 'unexpected flags')
        require(meta['pressure'] in (None, '') if clean else meta['pressure'] == key[1], 'wrong pressure')
        current = {k:meta[k] for k in ('profile_sha256','save_sha256','imr_sha256','content_sha256')}
        require(all(series.HEX.fullmatch(v) for v in current.values()), 'invalid hash')
        identity = identity or current
        require(identity == current, 'changed inputs')
        build = (meta['revision'], meta['exe_sha256'])
        require(series.REV.fullmatch(build[0]) and series.HEX.fullmatch(build[1]), 'bad build')
        require(builds.setdefault('clean' if clean else 'probe', build) == build, 'changed build')
        require(ntpath.basename(meta['csv']) == meta['csv'] and meta['csv'].endswith('.bench.csv'), 'bad csv name')
        log, bench = folder/'game.log', folder/meta['csv']
        require(series.digest(log) == meta['log_sha256'] and series.digest(bench) == meta['csv_sha256'], 'archive changed')
        lines = log.read_text(encoding='utf-8-sig').splitlines()
        extra = {}
        if clean:
            require(not any('R4DENSITY' in line or stationary.TOKEN.search(line) for line in lines), 'instrumented baseline')
            values = legacy.validate(log, bench)
        else:
            paths = [m[1] for line in lines if (m := series.LOG_PATH.search(line))]
            require(len(paths) == 1 and ntpath.basename(paths[0]) == bench.name, 'wrong CSV')
            with bench.open(encoding='utf-8-sig', newline='') as stream:
                rows = list(csv.DictReader(stream, strict=True))
            control = stationary.validate(lines, rows, 'control', paths[0])
            base = counts(lines, control['start_engine_frame'] + 64, int(key[1]))
            extra = dict(min_static=min(base), max_static=max(base), total_extra=sum(base)*(int(key[1])-1))
            window = [row for row in rows if row['play_frame'] in {str(n) for n in range(314,570)}]
            require([int(r['play_frame']) for r in window] == list(range(314,570)), 'wrong timing window')
            values = [float(row['frame_ms']) for row in window]
        runs[key] = dict(**overhead.stats(values), **extra, log=meta['log_sha256'], csv=meta['csv_sha256'])
    require(builds['clean'][0] == 'd023920dfb2d46fdd849715adb1f136cb0996006' and
            builds['clean'][1] != builds['probe'][1], 'wrong clean control')
    return dict(inputs=identity, builds=builds, runs=runs, summary=summarize(runs))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    print(json.dumps(analyze(parser.parse_args().root), indent=2))

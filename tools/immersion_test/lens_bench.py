"""Benchmark timing and lens image checks for analyze.py (stdlib + ffmpeg/ffprobe only).

Written by Claude Sonnet 5.5 (claude-sonnet-5-5) for issue #10 steps 4-5.

Inputs per run folder: replay CSV (CONTRACT.md), video.mp4 and optionally <name>.bench.csv.
Everything here is bounded: at most `max_video_frames` lens thumbnails per run
(thumb*thumb gray bytes each) and at most `max_samples` frame pairs are compared.

Frame pairing (two runs): with fixed_dt each replay row advances the simulation by the same dt, so the
replay position is the summed dt of the non-flash rows before the row. Flash rows have variable dt and
are left out. A row of run A is paired with the row of run B at the nearest position (within half a
step). The CSV t_ms of each row is mapped to its own video through that video's flash time, so builds
that run at different real speeds still compare the same simulated moment. Several rows can fall on one
captured video frame; the capture rate limits how many distinct frames exist.
"""
import bisect, csv, html, math, operator, statistics, subprocess
from pathlib import Path

DEFAULTS = dict(
    zoom_min=0.95,                 # zoom column value that counts as "zoomed"
    roi=(0.44, 0.37, 0.12, 0.26),  # lens region x, y, w, h as frame fractions: inner part of a screen-centred ADS scope lens, clear of the housing rim
    thumb=48,                      # ROI is scaled to thumb x thumb gray pixels
    flat_std=2.5,                  # ROI luma std (0..255) below this is a flat lens
    flat_lap=2.0,                  # median |Laplacian| of the ROI thumb (0..255 units) at or below this = no image detail
    flat_run=8,                    # consecutive zoomed video frames with no detail before a detail-flat stretch counts
    flat_jump=3.0,                 # mean luma change between consecutive flat frames = "changing colour"
    mad_thr=10.0,                  # mean absolute luma difference between builds that flags a frame
    max_samples=600,               # compared frame pairs per scenario
    max_strip=16,                  # flagged frames shown in strips
    min_bench_frames=100,          # counted bench frames below this are flagged
    max_video_frames=20000,        # decode limit per video
)

def parse_roi(text):
    vals = [float(v) for v in text.split(',')]
    if len(vals) != 4: raise ValueError('--lens-roi needs x,y,w,h')
    x, y, w, h = vals
    if x < 0 or y < 0 or w <= 0 or h <= 0 or x + w > 1.0001 or y + h > 1.0001: raise ValueError('--lens-roi fractions must lie inside the frame')
    return (x, y, w, h)

def number(row, key):
    try:
        v = float(row[key])
    except (ValueError, KeyError, TypeError):
        return None
    return v if math.isfinite(v) else None

def flag(level, text): return {'level': level, 'text': text}

# ---------------------------------------------------------------- bench CSV

def pct(sorted_vals, p):
    return sorted_vals[min(len(sorted_vals) - 1, max(0, math.ceil(p / 100 * len(sorted_vals)) - 1))]

def timing_stats(vals):
    s = sorted(vals); n = len(s); mean = sum(s) / n
    k = max(1, math.ceil(n * 0.01)); worst = sum(s[-k:]) / k
    return dict(n=n, mean_ms=mean, median_ms=statistics.median(s), p95_ms=pct(s, 95), p99_ms=pct(s, 99), max_ms=s[-1],
                avg_fps=1000 / mean, low1_fps=1000 / worst)

def group_label(key): return 'all counted' if key == 'all' else f'seg {key[0]} pip={key[1]}'

def load_bench(path, opts):
    """Counted rows only. Returns dict(groups, problems, flags). Never raises on bad data; it flags it."""
    flags = []; res = dict(path=str(path), groups={}, counted=0, uncounted=0, invalid=0, flags=flags)
    try:
        with Path(path).open(encoding='utf-8-sig', newline='') as f: rows = list(csv.DictReader(f))
        header = rows and set(rows[0].keys()) or set()
    except (OSError, UnicodeDecodeError, csv.Error) as e:
        flags.append(flag('error', f'bench CSV unreadable: {e}')); return res
    if not rows: flags.append(flag('error', 'bench CSV has no rows')); return res
    missing = [c for c in ('frame_ms', 'counted') if c not in header]
    if missing:
        flags.append(flag('error', f'bench CSV lacks column(s) {", ".join(missing)}; no timing used')); return res
    buckets = {}; pip_not_run = snap_bad = 0
    for r in rows:
        if str(r.get('counted') or '').strip() != '1': res['uncounted'] += 1; continue
        v = number(r, 'frame_ms')
        if v is None or v <= 0: res['invalid'] += 1; continue
        res['counted'] += 1
        pip = str(r.get('pip') or '?').strip(); seg = str(r.get('seg') or '?').strip()
        buckets.setdefault('all', []).append(v); buckets.setdefault((seg, pip), []).append(v)
        # pip = cvar enabled. Counted rows may be unzoomed/transition frames (scope_cycles.imr), where no pass is expected.
        # Require the pass only when aimed=1; rows without an aimed value keep the legacy rule (pip=1 => pass expected).
        aimed = str(r.get('aimed') or '').strip()
        if pip == '1' and aimed in ('', '1') and str(r.get('pip_ran') or '').strip() == '0': pip_not_run += 1
        if str(r.get('snap_ok') or '').strip() == '0': snap_bad += 1
    def natural(k): return (0, 0, '') if k == 'all' else (1, int(k[0]) if k[0].lstrip('-').isdigit() else 10**9, k[0] + k[1])
    for k in sorted(buckets, key=natural): res['groups'][group_label(k)] = timing_stats(buckets[k])
    if res['invalid']: flags.append(flag('warn', f'{res["invalid"]} counted bench rows have a missing, non-numeric or non-positive frame_ms (skipped)'))
    if not res['counted']: flags.append(flag('error', 'bench CSV has no valid counted frames'))
    elif res['counted'] < opts['min_bench_frames']: flags.append(flag('warn', f'only {res["counted"]} counted bench frames (< {opts["min_bench_frames"]}); percentiles are unreliable'))
    if pip_not_run: flags.append(flag('error', f'{pip_not_run} counted aimed pip=1 frames report pip_ran=0 (scope pass did not run)'))
    if snap_bad: flags.append(flag('warn', f'{snap_bad} counted frames report snap_ok=0'))
    return res

def bench_deltas(a, b):
    out = []
    for name, sa in a['groups'].items():
        sb = b['groups'].get(name)
        if not sb: continue
        d = {'group': name}
        for k in ('mean_ms', 'median_ms', 'p95_ms', 'p99_ms'):
            d[k] = sb[k] - sa[k]; d[k + '_pct'] = 100 * (sb[k] - sa[k]) / sa[k] if sa[k] else None
        d['low1_fps'] = sb['low1_fps'] - sa['low1_fps']; d['low1_fps_pct'] = 100 * d['low1_fps'] / sa['low1_fps'] if sa['low1_fps'] else None
        out.append(d)
    return out

# ---------------------------------------------------------------- video

def probe_times(video):
    r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'packet=pts_time', '-of', 'csv=p=0', str(video)], capture_output=True, text=True)
    if r.returncode: raise ValueError(f'ffprobe failed on {video}')
    ts = []
    for tok in r.stdout.split():
        try: ts.append(float(tok.split(',')[0]))
        except ValueError: pass
    ts.sort()
    if not ts: raise ValueError(f'{video}: no video packets')
    return ts

def read_thumbs(video, roi, thumb, limit):
    rx, ry, rw, rh = roi
    vf = f'crop=round(iw*{rw}):round(ih*{rh}):round(iw*{rx}):round(ih*{ry}):exact=1,scale={thumb}:{thumb}:flags=area,format=gray'
    p = subprocess.Popen(['ffmpeg', '-v', 'error', '-i', str(video), '-vf', vf, '-fps_mode', 'passthrough', '-frames:v', str(limit), '-f', 'rawvideo', '-'],
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    size = thumb * thumb; out = []
    while True:
        buf = p.stdout.read(size)
        if len(buf) < size: break
        out.append(buf)
    p.stdout.close()
    if p.wait() and not out: raise ValueError(f'ffmpeg could not decode {video}')
    return out

def tile_stats(b):
    """(mean, std, median |Laplacian|) of a square gray thumb. The median is robust against reticle lines, rim or housing edges that
    cover only a few pixels, so a lens that shows only a flat colour plus reticle still reads ~0 while a real scene reads several units."""
    n = len(b); m = sum(b) / n; s = math.isqrt(n)
    lap = sorted(abs(4 * b[i] - b[i - 1] - b[i + 1] - b[i - s] - b[i + s]) for y in range(1, s - 1) for i in range(y * s + 1, y * s + s - 1)) if s > 2 else [0]
    return m, math.sqrt(max(sum(map(operator.mul, b, b)) / n - m * m, 0.0)), lap[len(lap) // 2]

def prepare(run, opts):
    """Per-run replay rows with positions, zoom gating state and the video frame each row is shown in."""
    times = probe_times(run['path'] / 'video.mp4'); notes = []
    thumbs = read_thumbs(run['path'] / 'video.mp4', opts['roi'], opts['thumb'], opts['max_video_frames'])
    if len(thumbs) != len(times):
        n = min(len(thumbs), len(times))
        if len(times) > len(thumbs) and len(thumbs) >= opts['max_video_frames']: notes.append(flag('warn', f'{run["label"]}: video has more than {opts["max_video_frames"]} frames; later frames not checked'))
        else: notes.append(flag('warn', f'{run["label"]}: {len(times)} video packets but {len(thumbs)} decoded frames'))
        times = times[:n]; thumbs = thumbs[:n]
    period = statistics.median([b - a for a, b in zip(times, times[1:])]) if len(times) > 1 else 1 / 60
    csv_rows = run['rows']
    nonflash = [(i, r) for i, r in enumerate(csv_rows) if r.get('marker') != 'flash']
    dts = [number(r, 'dt') for _, r in nonflash]
    good = [d for d in dts if d and d > 0]
    med = statistics.median(good) if good else None
    fixed = bool(good) and sum(abs(d - med) > 0.01 * med for d in good) / len(good) <= 0.01
    if not good: notes.append(flag('warn', f'{run["label"]}: no valid dt column; replay positions fall back to row count'))
    elif not fixed: notes.append(flag('warn', f'{run["label"]}: dt is not constant outside the flash rows (no fixed_dt?); matching by simulated time is approximate'))
    step = med or 1.0
    has_zoom = any(number(r, 'zoom') is not None for _, r in nonflash)
    has_pip = any(number(r, 'pip') is not None for _, r in nonflash)
    mode = 'zoom' if has_zoom else ('pip' if has_pip else 'none')
    if mode == 'none': notes.append(flag('warn', f'{run["label"]}: no zoom or pip column; lens image check cannot be gated'))
    elif mode == 'pip': notes.append(flag('warn', f'{run["label"]}: no zoom column; gating on pip=1 only'))
    rows = []; pos = 0.0; unmapped = 0
    for (i, r), d in zip(nonflash, dts):
        t = number(r, 't_ms')
        if t is None: continue
        z = number(r, 'zoom'); pip = number(r, 'pip')
        zoomed = (z is not None and z >= opts['zoom_min']) if mode == 'zoom' else (pip == 1 if mode == 'pip' else False)
        tv = run['flash'] + t / 1000
        fi = bisect.bisect_right(times, tv + 1e-6) - 1
        if fi < 0 or (times and tv > times[-1] + period): fi = None
        if fi is None and zoomed: unmapped += 1
        rows.append(dict(i=i, pos=pos, t=t, zoom=z, pip=pip, zoomed=zoomed, fi=fi))
        pos += d if d and d > 0 else step
    if unmapped: notes.append(flag('warn', f'{run["label"]}: {unmapped} zoomed replay rows fall outside the video (video shorter than the replay); not checked'))
    return dict(run=run, label=run['label'], times=times, thumbs=thumbs, period=period, rows=rows, dt=step, fixed=fixed, mode=mode, notes=notes, stats_cache={})

def frame_stats(P, fi):
    c = P['stats_cache']
    if fi not in c: c[fi] = tile_stats(P['thumbs'][fi])
    return c[fi]

# ---------------------------------------------------------------- flat lens

def flat_check(P, opts):
    """Zoom-gated flat lens detection. Does not require the pip flag, so a build that fails to set pip is still checked."""
    seen = set(); order = []; breaks = []; zoomed_rows = pip0 = 0; separated = True
    for r in P['rows']:
        if not r['zoomed']:
            separated = True; continue
        zoomed_rows += 1
        if r['pip'] == 0: pip0 += 1
        if r['fi'] is None:
            separated = True; continue
        if r['fi'] in seen: continue
        seen.add(r['fi']); order.append(r); breaks.append(separated); separated = False
    # Two criteria: strictly flat (ROI std below flat_std; never legitimate) or detail-flat (median |Laplacian| <= flat_lap, so reticle/rim/
    # vignette cannot hide it) lasting at least flat_run consecutive zoomed frames (healthy scenes dip for at most a few frames).
    stats = [frame_stats(P, r['fi']) for r in order]
    raw = [st[1] < opts['flat_std'] or st[2] <= opts['flat_lap'] for st in stats]
    keep = [st[1] < opts['flat_std'] for st in stats]
    i = 0
    while i < len(raw):
        if not raw[i]: i += 1; continue
        j = i
        while j < len(raw) and raw[j] and (j == i or not breaks[j]): j += 1
        if j - i >= opts['flat_run']: keep[i:j] = [True] * (j - i)
        i = j
    flat = {}; longest = run_len = changing = 0; prev_mean = None
    for r, st, k, separated in zip(order, stats, keep, breaks):
        if separated: run_len = 0; prev_mean = None
        if k:
            flat[r['fi']] = st; run_len += 1; longest = max(longest, run_len)
            if prev_mean is not None and abs(prev_mean - st[0]) > opts['flat_jump']: changing += 1
            prev_mean = st[0]
        else: run_len = 0; prev_mean = None
    return dict(label=P['label'], zoomed_rows=zoomed_rows, zoomed_frames=len(order), flat_frames=len(flat), flat_pct=100 * len(flat) / len(order) if order else None,
                longest_flat_run=longest, flat_changing=changing, zoomed_pip0_rows=pip0, flat=flat)

# ---------------------------------------------------------------- pair comparison

def compare(PA, PB, fa, fb, opts):
    rows_b = PB['rows']; tol = 0.5 * max(PA['dt'], PB['dt']); j = 0
    cand = {}; matched = zoom_mismatch = pip_mismatch = 0
    for ra in PA['rows']:
        if not rows_b: break
        while j + 1 < len(rows_b) and abs(rows_b[j + 1]['pos'] - ra['pos']) < abs(rows_b[j]['pos'] - ra['pos']): j += 1
        rb = rows_b[j]
        if abs(rb['pos'] - ra['pos']) > tol: continue
        matched += 1
        if ra['zoomed'] != rb['zoomed']: zoom_mismatch += 1
        if not (ra['zoomed'] or rb['zoomed']): continue
        key = (ra['fi'], rb['fi'])
        if key in cand: continue
        reasons = []
        flat_a = ra['zoomed'] and ra['fi'] in fa['flat']; flat_b = rb['zoomed'] and rb['fi'] in fb['flat']
        if flat_a: reasons.append(f'flat {PA["label"]}')
        if flat_b: reasons.append(f'flat {PB["label"]}')
        if ra['zoomed'] and rb['zoomed'] and ra['pip'] is not None and rb['pip'] is not None and ra['pip'] != rb['pip']:
            pip_mismatch += 1; reasons.append('pip flag differs')
        cand[key] = dict(pos=ra['pos'], t=[ra['t'], rb['t']], fi=[ra['fi'], rb['fi']], both=ra['zoomed'] and rb['zoomed'] and None not in key, reasons=reasons, mad=None, psnr=None)
    comparable = [k for k, e in cand.items() if e['both']]
    if len(comparable) > opts['max_samples']:
        step = len(comparable) / opts['max_samples']
        pick = {comparable[int(i * step)] for i in range(opts['max_samples'])}
        pick |= {k for k in comparable if cand[k]['reasons']}
        comparable = [k for k in comparable if k in pick]
    mads = []
    for k in comparable:
        a, b = PA['thumbs'][k[0]], PB['thumbs'][k[1]]
        d = list(map(operator.sub, a, b)); n = len(d)
        mad = sum(map(abs, d)) / n; mse = sum(map(operator.mul, d, d)) / n
        e = cand[k]; e['mad'] = mad; e['psnr'] = 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse); mads.append(mad)
        if mad > opts['mad_thr']: e['reasons'].append(f'MAD {mad:.1f} > {opts["mad_thr"]:g}')
    covered = [set(), set()]
    events = []
    for e in cand.values():
        if e['reasons']: events.append(e); covered[0].add(e['fi'][0]); covered[1].add(e['fi'][1])
    # Flat frames whose replay position has no partner in the other run still get listed.
    for side, (P, f) in enumerate(((PA, fa), (PB, fb))):
        done = {e['fi'][side] for e in events}
        for r in P['rows']:
            if r['zoomed'] and r['fi'] in f['flat'] and r['fi'] not in done:
                done.add(r['fi']); fi = [None, None]; t = [None, None]; fi[side] = r['fi']; t[side] = r['t']
                events.append(dict(pos=r['pos'], t=t, fi=fi, both=False, mad=None, psnr=None, reasons=[f'flat {P["label"]} (no partner)']))
    events.sort(key=lambda e: e['pos'])
    ms = sorted(mads)
    return dict(matched=matched, zoom_mismatch=zoom_mismatch, pip_mismatch=pip_mismatch, compared=len(mads), flagged_pairs=len(events),
                diff_flagged=sum(1 for e in events if e['mad'] is not None and e['mad'] > opts['mad_thr']),
                mad_mean=sum(mads) / len(mads) if mads else None, mad_p95=pct(ms, 95) if ms else None, mad_max=ms[-1] if ms else None,
                psnr_min=min((e['psnr'] for e in cand.values() if e['psnr'] is not None), default=None)), events

def flag_intervals(P, events, side, limit=40):
    """Merged [start, end] seconds (CSV time) of flagged frames of one run, for overlays in the side-by-side video."""
    spans = sorted((e['t'][side] / 1000, e['t'][side] / 1000 + P['period']) for e in events if e['t'][side] is not None)
    merged = []
    for s, t in spans:
        if merged and s <= merged[-1][1] + P['period']: merged[-1][1] = max(merged[-1][1], t)
        else: merged.append([s, t])
    return merged[:limit]

# ---------------------------------------------------------------- orchestration

def analyze(runs, opts):
    """Returns dict(summary, flags, events, prepared). Never raises for bad data: problems become flags."""
    flags = []; res = dict(labels=[x['label'] for x in runs], flags=flags, events=[], prepared=[])
    # bench
    bench = []
    for x in runs:
        if x.get('bench'):
            b = load_bench(x['bench'], opts); bench.append(b)
            for f in b['flags']: flags.append(dict(f, text=f'{x["label"]}: {f["text"]}'))
        else: bench.append(None)
    have = [b is not None for b in bench]
    if any(have) and not all(have): flags.append(flag('error', 'bench CSV missing for ' + ', '.join(x['label'] for x, h in zip(runs, have) if not h) + '; no timing comparison'))
    res['bench'] = bench; res['bench_deltas'] = []
    if len(runs) == 2 and all(have):
        a, b = bench
        res['bench_deltas'] = bench_deltas(a, b)
        for name in a['groups']:
            if name not in b['groups']: flags.append(flag('warn', f'{name}: present in {runs[0]["label"]} bench only'))
        for name in b['groups']:
            if name not in a['groups']: flags.append(flag('warn', f'{name}: present in {runs[1]["label"]} bench only'))
        for x, bb in zip(runs, bench):
            for name, s in bb['groups'].items():
                if name != 'all counted' and s['n'] < opts['min_bench_frames']: flags.append(flag('warn', f'{x["label"]} {name}: only {s["n"]} counted frames'))
    # lens
    P = []; F = []
    for x in runs:
        p = prepare(x, opts); flags.extend(p['notes']); P.append(p)
        f = flat_check(p, opts); F.append(f)
        if f['zoomed_frames'] == 0: flags.append(flag('warn', f'{x["label"]}: no zoomed video frames; lens image check not applied'))
        if f['flat_frames']: flags.append(flag('error', f'{x["label"]}: {f["flat_frames"]} of {f["zoomed_frames"]} zoomed frames have a flat lens (std < {opts["flat_std"]:g}, or median Laplacian <= {opts["flat_lap"]:g} for {opts["flat_run"]}+ frames)' + (f', colour changing in {f["flat_changing"]} steps' if f['flat_changing'] else '')))
        if f['zoomed_pip0_rows']: flags.append(flag('warn', f'{x["label"]}: {f["zoomed_pip0_rows"]} zoomed rows report pip=0'))
    cmp_ = None; events = []
    if len(runs) == 2:
        cmp_, events = compare(P[0], P[1], F[0], F[1], opts)
        if not cmp_['matched']: flags.append(flag('error', 'no replay positions match between the runs (different scenario or dt?)'))
        elif not cmp_['compared']: flags.append(flag('warn', 'no zoomed positions in both runs; no lens difference computed'))
        if cmp_['zoom_mismatch'] > 0.02 * max(cmp_['matched'], 1): flags.append(flag('warn', f'{cmp_["zoom_mismatch"]} of {cmp_["matched"]} matched positions are zoomed in one run only (not compared)'))
        if cmp_['pip_mismatch']: flags.append(flag('error', f'{cmp_["pip_mismatch"]} zoomed positions have a different pip flag in the two runs'))
        if cmp_['diff_flagged']: flags.append(flag('error', f'{cmp_["diff_flagged"]} compared positions exceed lens MAD {opts["mad_thr"]:g}'))
        if P[0]['rows'] and P[1]['rows'] and abs(P[0]['rows'][-1]['pos'] - P[1]['rows'][-1]['pos']) > 2 * max(P[0]['dt'], P[1]['dt']):
            flags.append(flag('warn', 'the runs cover different replay lengths'))
    res.update(prepared=P, flat=F, compare=cmp_, events=events)
    return res

def summary_json(res, opts, scenario):
    def bench_out(b): return None if b is None else dict(counted=b['counted'], uncounted=b['uncounted'], invalid=b['invalid'], groups=b['groups'])
    return dict(scenario=scenario, labels=res['labels'], bench=[bench_out(b) for b in res['bench']], bench_deltas=res['bench_deltas'],
                lens=[{k: v for k, v in f.items() if k != 'flat'} for f in res['flat']], compare=res['compare'],
                flagged=[{k: e[k] for k in ('pos', 't', 'mad', 'psnr', 'reasons')} for e in res['events']],
                flags=res['flags'], thresholds={k: v for k, v in opts.items()})

# ---------------------------------------------------------------- ffmpeg outputs

def ff_text(s): return str(s).replace('\\', '\\\\').replace(':', '\\:').replace("'", "\\'").replace('%', '\\%')

def pick_for_strip(events, limit):
    if len(events) <= limit: return events
    ranked = sorted(events, key=lambda e: (-(any(r.startswith('flat') for r in e['reasons'])), -(e['mad'] or 0)))[:limit]
    return sorted(ranked, key=lambda e: e['pos'])

def flagged_strip(out_png, res, opts, font, run_ffmpeg):
    """Flagged frames of every run, one band of up to 8 columns per 8 events; rows = runs."""
    P = res['prepared']; events = pick_for_strip(res['events'], opts['max_strip'])
    if not events: return None
    TW, TH, COLS = 320, 180, 8; inputs = []; filters = []; layout = []; k = 0
    rx, ry, rw, rh = opts['roi']
    for j, e in enumerate(events):
        for side, p in enumerate(P):
            x, y = (j % COLS) * TW, ((j // COLS) * len(P) + side) * TH
            fi = e['fi'][side]
            if fi is None:
                inputs += ['-f', 'lavfi', '-i', f'color=c=black:s={TW}x{TH}:r=1']; filters.append(f'[{k}:v]null[t{k}]')
            else:
                inputs += ['-ss', f'{p["times"][fi]:.4f}', '-i', str(p['run']['path'] / 'video.mp4')]
                text = f'{p["label"]} pos {e["pos"]:.2f}s' + (f' MAD {e["mad"]:.1f}' if e['mad'] is not None else '') + (' FLAT' if any(r.startswith('flat') and p['label'] in r for r in e['reasons']) else '')
                draw = f",drawtext=fontfile='{font}':text='{ff_text(text)}':x=4:y=4:fontsize=14:fontcolor=white:box=1:boxcolor=black@0.6" if font else ''
                filters.append(f'[{k}:v]drawbox=x=iw*{rx}:y=ih*{ry}:w=iw*{rw}:h=ih*{rh}:color=yellow@0.9:t=2,scale={TW}:{TH}:force_original_aspect_ratio=decrease,pad={TW}:{TH}:(ow-iw)/2:(oh-ih)/2,setsar=1{draw}[t{k}]')
            layout.append(f'{x}_{y}'); k += 1
    chain = ';'.join(filters) + ';' + ''.join(f'[t{i}]' for i in range(k)) + f'xstack=inputs={k}:layout={"|".join(layout)}:fill=black[v]'
    run_ffmpeg(['ffmpeg', '-y', '-loglevel', 'error', *inputs, '-filter_complex', chain, '-map', '[v]', '-frames:v', '1', str(out_png)])
    return Path(out_png).name

# ---------------------------------------------------------------- HTML

def esc(s): return html.escape(str(s))
def fmt(v, spec='.2f'): return 'n/a' if v is None else format(v, spec)
def signed(v, spec='.2f'): return 'n/a' if v is None else format(v, '+' + spec)

STYLE = '.flag-error{color:#b00020;font-weight:600}.flag-warn{color:#8a5a00}.ok{color:#168450}'

def section_html(res, opts, scenario, strip_name=None):
    labels = res['labels']; out = [f'<h2>Scenario: {esc(scenario)}</h2>']
    if res['flags']:
        out.append('<ul>' + ''.join(f'<li class="flag-{f["level"]}">{esc(f["level"].upper())}: {esc(f["text"])}</li>' for f in res['flags']) + '</ul>')
    else: out.append('<p class="ok">No flags.</p>')
    bench = res['bench']
    if any(b is not None for b in bench):
        out.append('<h3>Frame time (counted bench rows, real frame_ms)</h3><table><tr><th>Group</th>' + ''.join(f'<th>{esc(l)} n</th><th>mean ms</th><th>median</th><th>p95</th><th>p99</th><th>1% low fps</th>' for l in labels) + ('<th>Δ mean ms (%)</th><th>Δ p95 ms (%)</th><th>Δ p99 ms (%)</th><th>Δ 1% low fps (%)</th>' if len(labels) == 2 else '') + '</tr>')
        names = list(dict.fromkeys(n for b in bench if b for n in b['groups']))
        deltas = {d['group']: d for d in res['bench_deltas']}
        for n in names:
            cells = []
            for b in bench:
                s = b and b['groups'].get(n)
                cells += [fmt(s['n'], 'd'), fmt(s['mean_ms']), fmt(s['median_ms']), fmt(s['p95_ms']), fmt(s['p99_ms']), fmt(s['low1_fps'], '.1f')] if s else ['n/a'] * 6
            d = deltas.get(n)
            if len(labels) == 2:
                cells += [f'{signed(d[k])} ({signed(d[k + "_pct"], ".1f")}%)' for k in ('mean_ms', 'p95_ms', 'p99_ms')] + [f'{signed(d["low1_fps"], ".1f")} ({signed(d["low1_fps_pct"], ".1f")}%)'] if d else ['n/a'] * 4
            out.append(f'<tr><th>{esc(n)}</th>' + ''.join(f'<td>{c}</td>' for c in cells) + '</tr>')
        out.append('</table><p>Δ = ' + (f'{esc(labels[1])} − {esc(labels[0])}' if len(labels) == 2 else '') + '. Uncounted rows are ignored. Lower ms is better; higher fps is better.</p>')
    out.append(f'<h3>Lens image check (ROI x,y,w,h = {esc(",".join(f"{v:g}" for v in opts["roi"]))}, zoom ≥ {opts["zoom_min"]:g}, flat = std &lt; {opts["flat_std"]:g}, or median |Laplacian| ≤ {opts["flat_lap"]:g} for ≥ {opts["flat_run"]} frames)</h3><table><tr><th>Build</th><th>zoomed frames</th><th>flat frames</th><th>flat %</th><th>longest flat run</th><th>flat steps changing colour</th><th>zoomed rows with pip=0</th></tr>')
    for f in res['flat']:
        out.append(f'<tr><th>{esc(f["label"])}</th><td>{f["zoomed_frames"]}</td><td>{f["flat_frames"]}</td><td>{fmt(f["flat_pct"], ".1f")}</td><td>{f["longest_flat_run"]}</td><td>{f["flat_changing"]}</td><td>{f["zoomed_pip0_rows"]}</td></tr>')
    out.append('</table>')
    c = res['compare']
    if c:
        out.append(f'<table><tr><th>matched positions</th><th>compared (both zoomed)</th><th>mean MAD</th><th>p95 MAD</th><th>max MAD</th><th>min PSNR dB</th><th>over MAD {opts["mad_thr"]:g}</th><th>flagged frames</th></tr><tr><td>{c["matched"]}</td><td>{c["compared"]}</td><td>{fmt(c["mad_mean"])}</td><td>{fmt(c["mad_p95"])}</td><td>{fmt(c["mad_max"])}</td><td>{fmt(c["psnr_min"], ".1f")}</td><td>{c["diff_flagged"]}</td><td>{c["flagged_pairs"]}</td></tr></table>')
        out.append('<p>MAD = mean absolute luma difference in the lens ROI (0..255). Positions are simulated time (summed fixed dt, flash rows excluded); each video is mapped through its own flash, so capture fps limits the sample density.</p>')
    ev = res['events']
    if ev:
        out.append(f'<h3>Flagged frames ({len(ev)}{", first 60 listed" if len(ev) > 60 else ""})</h3><table><tr><th>pos s</th>' + ''.join(f'<th>{esc(l)} t_ms</th>' for l in labels) + '<th>MAD</th><th>PSNR</th><th>reasons</th></tr>')
        for e in ev[:60]:
            out.append(f'<tr><td>{e["pos"]:.3f}</td>' + ''.join(f'<td>{fmt(t, ".0f")}</td>' for t in e['t']) + f'<td>{fmt(e["mad"], ".1f")}</td><td>{fmt(e["psnr"], ".1f")}</td><td>{esc("; ".join(e["reasons"]))}</td></tr>')
        out.append('</table>')
        if strip_name: out.append(f'<p>Rows = builds in order ({esc(", ".join(labels))}), yellow box = lens ROI.</p><img src="{esc(strip_name)}" alt="flagged frames" style="max-width:100%">')
    return ''.join(out)

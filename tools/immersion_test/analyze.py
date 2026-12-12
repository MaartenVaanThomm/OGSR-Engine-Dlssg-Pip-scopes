import argparse, csv, html, json, math, os, re, subprocess, sys
from pathlib import Path
from urllib.parse import quote

sys.path.insert(0, str(Path(__file__).resolve().parent))  # python -I drops the script dir; lens_bench.py sits next to this file
import lens_bench as lb

CHANNELS = ['cam_roll','cam_pitch_s','cam_y','cam_surge','cam_lat','wpn_yaw','wpn_pitch','wpn_roll','wpn_x','wpn_y','wpn_z']
GROUPS = {'Camera angles': CHANNELS[:2], 'Camera positions': CHANNELS[2:5], 'Weapon angles': CHANNELS[5:8], 'Weapon positions': CHANNELS[8:]}

def run(args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)

def number(row, key):
    try: return float(row[key])
    except (ValueError, KeyError, TypeError): return None

def load(path):
    path = Path(path)
    csvs = sorted(path.glob('*.csv'))
    benches = [c for c in csvs if c.name.lower().endswith('.bench.csv')]
    files = [c for c in csvs if c not in benches]
    if len(files) != 1: raise ValueError(f'{path}: expected exactly one replay CSV (<name>.bench.csv is read separately)')
    with files[0].open(encoding='utf-8-sig', newline='') as f: rows = list(csv.DictReader(f))
    if not rows or 't_ms' not in rows[0]: raise ValueError(f'{files[0]}: empty or invalid CSV')
    meta = json.loads((path/'meta.json').read_text(encoding='utf-8-sig')) if (path/'meta.json').exists() else {}
    result = subprocess.run(['ffmpeg','-hide_banner','-i',str(path/'video.mp4'),'-vf','signalstats,metadata=print','-an','-f','null','-'], capture_output=True, text=True, check=True)
    frames = []
    for match in re.finditer(r'frame:\s*\d+\s+pts:\s*\d+\s+pts_time:([\d.]+).*?lavfi.signalstats.YAVG=([\d.]+)', result.stderr, re.S):
        frames.append((float(match.group(1)),float(match.group(2))))
    # Require two adjacent bright frames to avoid ordinary brief highlights.
    runs = []
    start = None
    for i in range(len(frames) + 1):
        if i < len(frames) and frames[i][1] >= 230:
            if start is None: start = i
        elif start is not None:
            if i - start >= 2: runs.append((sum(v for _, v in frames[start:i]) / (i-start), start))
            start = None
    if not runs: raise ValueError(f'{path}: no consecutive bright flash frames found')
    _, flash_index = max(runs, key=lambda r: (r[0], -r[1]))
    flash = frames[flash_index][0]
    scenario = Path(str(meta['scenario']).replace('\\','/')).stem if meta.get('scenario') else re.sub(r'_\d{8}_\d{6}$','',files[0].stem)
    return {'path':path,'rows':rows,'label':str(meta.get('label',path.name)),'scenario':scenario,'bench':benches[0] if benches else None,'flash':flash,'flash_index':flash_index,'last_frame':frames[-1][0],'markers':[(r['marker'],float(r['t_ms'])) for r in rows if r.get('marker') and r['marker'] != 'flash']}

def esc(s): return html.escape(str(s))
def fftext(s): return s.replace('\\','\\\\').replace(':','\\:').replace("'", "\\'").replace('%','\\%')

def plot(runs, keys, title):
    width,height=1000,220; left,right,top,bottom=65,15,25,30
    end=max(float(x['rows'][-1]['t_ms']) for x in runs) or 1
    vals=[abs(v) for x in runs for row in x['rows'] for key in keys if (v:=number(row,key)) is not None]
    scale=max(vals, default=0) or 1
    def px(t): return left+(width-left-right)*t/end
    def py(v): return top+(height-top-bottom)*(1-v/scale)/2
    out=[f'<svg viewBox="0 0 {width} {height}" role="img" aria-label="{esc(title)}"><rect class="plotbg" width="{width}" height="{height}"/>']
    for run_i,x in enumerate(runs):
        for ch in [k[:-4] for k in keys if k.endswith('.out')]:
            active=None
            for row in x['rows']+[{'t_ms':str(end),ch+'.clamp':'0'}]:
                t=float(row['t_ms']); flag=number(row,ch+'.clamp') == 1
                if flag and active is None: active=t
                if not flag and active is not None:
                    out.append(f'<rect x="{px(active):.1f}" y="{top}" width="{max(0,px(t)-px(active)):.1f}" height="{height-top-bottom}" fill="{["#d97c00","#994cc3"][run_i]}" opacity=".09"/>'); active=None
    out.append(f'<path d="M {left} {py(0)} H {width-right}" stroke="#888"/>')
    colors=['#006cc8','#e4502b','#168450','#a232ad','#b07300','#008c92']
    for ri,x in enumerate(runs):
        for ki,key in enumerate(keys):
            points=' '.join(f'{px(float(r["t_ms"])):.1f},{py(v):.1f}' for r in x['rows'] if (v:=number(r,key)) is not None)
            if points: out.append(f'<polyline points="{points}" fill="none" stroke="{colors[ki%len(colors)]}" stroke-width="1.5" {"stroke-dasharray=\"5,3\"" if ri else ""}/>')
        for name,t in x['markers']:
            out.append(f'<path d="M {px(t):.1f} {top} V {height-bottom}" stroke="#888" stroke-dasharray="2,4"/><text x="{px(t)+2:.1f}" y="{top+10+ri*13}" font-size="10">{esc(name)}</text>')
    out.append(f'<text x="3" y="{top+10}" font-size="11">{scale:.3g}</text><text x="3" y="{height-bottom}" font-size="11">{-scale:.3g}</text><text x="{left}" y="{height-5}" font-size="11">0 ms</text><text x="{width-100}" y="{height-5}" font-size="11">{end:.0f} ms</text></svg>')
    legend=' · '.join(f'<span style="color:{colors[i%len(colors)]}">{esc(k)}</span>' for i,k in enumerate(keys))
    return f'<h3>{esc(title)}</h3><div>{legend}; solid A, dashed B; shading = clamp active</div>'+''.join(out)

def stats(x,ch):
    values=[(float(r['t_ms']),number(r,ch+'.out')) for r in x['rows']]; valid=[abs(v) for _,v in values if v is not None]
    if not valid: return None
    peak=max(valid); clamps=[number(r,ch+'.clamp') for r in x['rows']]; clamps=[v for v in clamps if v is not None]
    settles=[]
    for name,t in x['markers']:
        tail=[(tt,v) for tt,v in values if tt>=t and v is not None]
        last=next((i for i in range(len(tail)-1,-1,-1) if abs(tail[i][1]) >= peak*.05 and (peak != 0)),None)
        settle=0 if last is None else (tail[last+1][0]-t if last+1<len(tail) else None)
        settles.append(f'{name}: '+(f'{settle:.0f} ms' if settle is not None else 'not settled'))
    return peak, (100*sum(v==1 for v in clamps)/len(clamps) if clamps else None), ', '.join(settles)

def analyze_pair(pa,pb,out,opts,lens=True):
    """One scenario: run folder pa (and optional pb) -> out/report.html, strips, videos, summary.json. Returns (summary, section html)."""
    arial=Path(os.environ.get('WINDIR','C:/Windows'))/'Fonts'/'arial.ttf'
    font=fftext(str(arial).replace('\\','/')); lb_font=str(arial).replace('\\','/').replace(':','\\:') if arial.exists() else None
    runs=[load(pa)]+([load(pb)] if pb else []); out=Path(out); out.mkdir(parents=True,exist_ok=True)
    res=None; lens_section=''; summary=None; lens_error=False
    if lens:
        try: res=lb.analyze(runs,opts)
        except (ValueError,OSError,subprocess.CalledProcessError) as e:
            lens_error=True; lens_section=f'<p class="flag-error">ERROR: benchmark/lens check failed: {esc(e)}</p>'; print(f'benchmark/lens check failed: {e}',file=sys.stderr)
    if res:
        try: strip_name=lb.flagged_strip(out/'strip_flagged.png',res,opts,lb_font,run)
        except (ValueError,OSError,subprocess.CalledProcessError) as e:
            strip_name=None; res['flags'].append(lb.flag('warn',f'flagged-frame strip failed: {e}'))
        scenario=runs[0]['scenario']
        lens_section=lb.section_html(res,opts,scenario,strip_name)
        summary=lb.summary_json(res,opts,scenario)
        (out/'summary.json').write_text(json.dumps(summary,indent=1),encoding='utf-8')
    if len(runs)==2:
        duration=min(float(x['rows'][-1]['t_ms']) for x in runs)/1000
        filters=[]
        for i,x in enumerate(runs):
            iv=lb.flag_intervals(res['prepared'][i],res['events'],i) if res else []  # flagged lens frames get a red border
            marks=(",drawbox=x=0:y=0:w=iw:h=ih:color=red@0.85:t=8:enable='"+'+'.join(f'between(t,{s:.4f},{t:.4f})' for s,t in iv)+"'") if iv else ''
            filters.append(f"[{i}:v]trim=start={x['flash']}:duration={duration},setpts=PTS-STARTPTS{marks},drawtext=fontfile='{font}':text='{fftext(x['label'])}':x=10:y=10:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.6[v{i}]")
        filters.append('[v0][v1]hstack=inputs=2[v]')
        run(['ffmpeg','-y','-loglevel','error','-i',str(runs[0]['path']/'video.mp4'),'-i',str(runs[1]['path']/'video.mp4'),'-filter_complex',';'.join(filters),'-map','[v]','-c:v','libx264','-pix_fmt','yuv420p',str(out/'side_by_side.mp4')])
        run(['ffmpeg','-y','-loglevel','error','-i',str(out/'side_by_side.mp4'),'-vf','setpts=4*PTS','-an','-c:v','libx264','-pix_fmt','yuv420p',str(out/'side_by_side_slow.mp4')])
    markers=list(dict.fromkeys(name for x in runs for name,_ in x['markers']))
    for name in markers:
        inputs=[]; filters=[]; indices=[]
        for x in runs:
            t=next((t for n,t in x['markers'] if n==name),None)
            if t is None: continue
            for offset in (0,50,100,150,250,400,700):
                seek = max(0, x['flash']+(t+offset)/1000)
                if seek > x['last_frame']: continue
                inputs += ['-ss',str(seek),'-i',str(x['path']/'video.mp4')]
                idx=len(indices); indices.append(idx); filters.append(f'[{idx}:v]scale=320:-2,setsar=1,drawtext=fontfile=\'{font}\':text=\'{fftext(x["label"])} +{offset}ms\':x=4:y=4:fontsize=14:fontcolor=white:box=1:boxcolor=black@0.6[f{idx}]')
        if indices:
            if len(indices) == 1: filters.append('[f0]null[v]')
            else: filters.append(''.join(f'[f{i}]' for i in indices)+f'xstack=inputs={len(indices)}:layout='+ '|'.join(f'{"+".join(["w0"] * (i % 7)) or "0"}_{"+".join(["h0"] * (i // 7)) or "0"}' for i in indices)+'[v]')
            safe=re.sub(r'[^A-Za-z0-9_.-]','_',name)
            run(['ffmpeg','-y','-loglevel','error',*inputs,'-filter_complex',';'.join(filters),'-map','[v]','-frames:v','1',str(out/f'strip_{safe}.png')])
    sections=[plot(runs,['in_dx','in_dy'],'Injected mouse counts')]
    sections += [plot(runs,[ch+'.out' for ch in channels],title) for title,channels in GROUPS.items()]
    table=[]
    for ch in CHANNELS:
        ss=[stats(x,ch) for x in runs]; cells=[]
        for s in ss: cells += [f'{s[0]:.6g}',f'{s[1]:.1f}%' if s[1] is not None else 'n/a',esc(s[2])] if s else ['n/a']*3
        if len(runs)==2:
            # Nearest CSV sample on the common time axis, limited to half a frame interval.
            b=runs[1]['rows']; dif=[]; j=0
            for row in runs[0]['rows']:
                t=float(row['t_ms'])
                while j+1<len(b) and abs(float(b[j+1]['t_ms'])-t)<abs(float(b[j]['t_ms'])-t): j+=1
                av=number(row,ch+'.out'); bv=number(b[j],ch+'.out'); dt=number(b[j],'dt') or 0
                if av is not None and bv is not None and abs(float(b[j]['t_ms'])-t)<=max(1,dt*500): dif.append((av-bv)**2)
            cells.append(f'{math.sqrt(sum(dif)/len(dif)):.6g}' if dif else 'n/a')
        table.append('<tr><th>'+esc(ch)+'</th>'+''.join('<td>'+str(c)+'</td>' for c in cells)+'</tr>')
    headers=''.join(f'<th>{esc(x["label"])} peak |out|</th><th>clamped</th><th>settle after marker</th>' for x in runs)+('<th>RMS A−B</th>' if len(runs)==2 else '')
    document='<!doctype html><meta charset="utf-8"><title>Immersion motion report</title><style>:root{color-scheme:light dark}body{font:14px system-ui;max-width:1200px;margin:auto;padding:1em}svg{width:100%;height:auto}.plotbg{fill:#fff}svg text{fill:#222}table{border-collapse:collapse}td,th{border:1px solid #888;padding:.35em;text-align:left}td{vertical-align:top}'+lb.STYLE+'</style><h1>Immersion motion report</h1>'+lens_section+'<h2>Motion channels</h2><p>CSV time starts at the first flash. Settle is measured against 5% of the whole-run peak, through the end of the run. Shading combines active clamps within each group.</p><table><tr><th>Channel</th>'+headers+'</tr>'+''.join(table)+'</table>'+''.join(sections)
    (out/'report.html').write_text(document,encoding='utf-8')
    print('Flash offsets:', ', '.join(f'{x["label"]}: frame {x["flash_index"]}, {x["flash"]:.3f}s' for x in runs))
    if res:
        for f in res['flags']: print(f'{f["level"].upper()}: {f["text"]}')
    if lens_error: res=dict(flags=[lb.flag('error','benchmark/lens check failed')])  # --fail-on-flags must not pass silently
    return res,lens_section

def scenario_dirs(path):
    """Subfolders (one per scenario) when `path` is a suite folder rather than a single run folder."""
    path=Path(path)
    if (path/'video.mp4').exists() or not path.is_dir(): return {}
    return {d.name:d for d in sorted(path.iterdir()) if (d/'video.mp4').exists()}

def main():
    p=argparse.ArgumentParser(description='Compare ImmersionReplay runs (motion channels, benchmark timing, lens image check). A and B may also be suite folders holding one run folder per scenario (same names).')
    p.add_argument('a'); p.add_argument('b',nargs='?'); p.add_argument('--out',required=True)
    d=lb.DEFAULTS
    p.add_argument('--no-lens',action='store_true',help='skip the benchmark and lens image checks')
    p.add_argument('--lens-roi',default=','.join(str(v) for v in d['roi']),help='lens region x,y,w,h as frame fractions (default %(default)s)')
    p.add_argument('--zoom-min',type=float,default=d['zoom_min'],help='zoom column value counted as zoomed (default %(default)s)')
    p.add_argument('--flat-std',type=float,default=d['flat_std'],help='ROI luma std (0..255) below this is a flat lens (default %(default)s)')
    p.add_argument('--flat-lap',type=float,default=d['flat_lap'],help='ROI thumb median |Laplacian| at or below this means no image detail; counts as flat after --flat-run frames (default %(default)s)')
    p.add_argument('--flat-run',type=int,default=d['flat_run'],help='consecutive zoomed frames without detail needed (default %(default)s)')
    p.add_argument('--flat-jump',type=float,default=d['flat_jump'],help='mean luma change between consecutive flat frames that counts as changing colour (default %(default)s)')
    p.add_argument('--mad-thr',type=float,default=d['mad_thr'],help='lens mean absolute difference that flags a frame (default %(default)s)')
    p.add_argument('--max-samples',type=int,default=d['max_samples'],help='compared frame pairs per scenario (default %(default)s)')
    p.add_argument('--max-strip',type=int,default=d['max_strip'],help='flagged frames in strip_flagged.png (default %(default)s)')
    p.add_argument('--min-bench-frames',type=int,default=d['min_bench_frames'],help='counted bench frames below this are flagged (default %(default)s)')
    p.add_argument('--max-video-frames',type=int,default=d['max_video_frames'],help='video frames decoded per run (default %(default)s)')
    p.add_argument('--fail-on-flags',action='store_true',help='exit 3 if any error-level flag is raised')
    a=p.parse_args()
    opts=dict(d,roi=lb.parse_roi(a.lens_roi),zoom_min=a.zoom_min,flat_std=a.flat_std,flat_lap=a.flat_lap,flat_run=a.flat_run,flat_jump=a.flat_jump,mad_thr=a.mad_thr,max_samples=a.max_samples,max_strip=a.max_strip,min_bench_frames=a.min_bench_frames,max_video_frames=a.max_video_frames)
    out=Path(a.out); suite=scenario_dirs(a.a); failed=False
    if suite:
        other=scenario_dirs(a.b) if a.b else {}
        names=[n for n in suite if not a.b or n in other]
        if not names: raise ValueError(f'{a.a}: no scenario folders in common with {a.b}')
        parts=[]
        for n in names:
            res,section=analyze_pair(suite[n],other.get(n),out/n,opts,not a.no_lens)
            prefix=esc(quote(n,safe=''))
            section=section.replace('src="strip_flagged.png"',f'src="{prefix}/strip_flagged.png"')
            parts.append(section.replace('<h2>Scenario:',f'<h2><a href="{prefix}/report.html">',1).replace('</h2>','</a></h2>',1) if section else f'<h2>{esc(n)}</h2>')
            failed|=bool(res and any(f['level']=='error' for f in res['flags']))
        for n in suite:
            if a.b and n not in other: parts.append(f'<p class="flag-error">ERROR: scenario {esc(n)} exists only in A</p>'); failed=True
        for n in other:
            if n not in suite: parts.append(f'<p class="flag-error">ERROR: scenario {esc(n)} exists only in B</p>'); failed=True
        (out/'index.html').write_text('<!doctype html><meta charset="utf-8"><title>Scope benchmark comparison</title><style>:root{color-scheme:light dark}body{font:14px system-ui;max-width:1200px;margin:auto;padding:1em}table{border-collapse:collapse}td,th{border:1px solid #888;padding:.35em;text-align:left}img{max-width:100%}'+lb.STYLE+'</style><h1>Scope benchmark comparison</h1>'+''.join(parts),encoding='utf-8')
    else:
        res,_=analyze_pair(a.a,a.b,out,opts,not a.no_lens)
        failed=bool(res and any(f['level']=='error' for f in res['flags']))
    if a.fail_on_flags and failed: sys.exit(3)

if __name__=='__main__':
    try: main()
    except (ValueError, OSError, subprocess.CalledProcessError) as e: print(e,file=sys.stderr); sys.exit(1)





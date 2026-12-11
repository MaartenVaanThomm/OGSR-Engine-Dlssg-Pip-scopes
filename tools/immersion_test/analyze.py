import argparse, csv, html, json, math, os, re, subprocess, sys
from pathlib import Path

CHANNELS = ['cam_roll','cam_pitch_s','cam_y','cam_surge','cam_lat','wpn_yaw','wpn_pitch','wpn_roll','wpn_x','wpn_y','wpn_z']
GROUPS = {'Camera angles': CHANNELS[:2], 'Camera positions': CHANNELS[2:5], 'Weapon angles': CHANNELS[5:8], 'Weapon positions': CHANNELS[8:]}

def run(args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)

def number(row, key):
    try: return float(row[key])
    except (ValueError, KeyError, TypeError): return None

def load(path):
    path = Path(path)
    files = list(path.glob('*.csv'))
    if len(files) != 1: raise ValueError(f'{path}: expected exactly one CSV')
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
    return {'path':path,'rows':rows,'label':str(meta.get('label',path.name)),'flash':flash,'flash_index':flash_index,'last_frame':frames[-1][0],'markers':[(r['marker'],float(r['t_ms'])) for r in rows if r.get('marker') and r['marker'] != 'flash']}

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

def main():
    p=argparse.ArgumentParser(); p.add_argument('a'); p.add_argument('b',nargs='?'); p.add_argument('--out',required=True); a=p.parse_args()
    font=fftext(str(Path(os.environ['WINDIR'])/'Fonts'/'arial.ttf').replace('\\','/'))
    runs=[load(a.a)]+([load(a.b)] if a.b else []); out=Path(a.out); out.mkdir(parents=True,exist_ok=True)
    if len(runs)==2:
        duration=min(float(x['rows'][-1]['t_ms']) for x in runs)/1000
        filters=[]
        for i,x in enumerate(runs): filters.append(f"[{i}:v]trim=start={x['flash']}:duration={duration},setpts=PTS-STARTPTS,drawtext=fontfile='{font}':text='{fftext(x['label'])}':x=10:y=10:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.6[v{i}]")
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
    document='<!doctype html><meta charset="utf-8"><title>Immersion motion report</title><style>:root{color-scheme:light dark}body{font:14px system-ui;max-width:1200px;margin:auto;padding:1em}svg{width:100%;height:auto}.plotbg{fill:#fff}svg text{fill:#222}table{border-collapse:collapse}td,th{border:1px solid #888;padding:.35em;text-align:left}td{vertical-align:top}</style><h1>Immersion motion report</h1><p>CSV time starts at the first flash. Settle is measured against 5% of the whole-run peak, through the end of the run. Shading combines active clamps within each group.</p><table><tr><th>Channel</th>'+headers+'</tr>'+''.join(table)+'</table>'+''.join(sections)
    (out/'report.html').write_text(document,encoding='utf-8')
    print('Flash offsets:', ', '.join(f'{x["label"]}: frame {x["flash_index"]}, {x["flash"]:.3f}s' for x in runs))
if __name__=='__main__':
    try: main()
    except (ValueError, OSError, subprocess.CalledProcessError) as e: print(e,file=sys.stderr); sys.exit(1)





import csv, json, math, subprocess
from pathlib import Path
root=Path(__file__).parent
channels=['cam_roll','cam_pitch_s','cam_y','cam_surge','cam_lat','wpn_yaw','wpn_pitch','wpn_roll','wpn_x','wpn_y','wpn_z']
for label,scale in [('A',1),('B',0.8)]:
    d=root/label; d.mkdir(exist_ok=True)
    subprocess.run(['ffmpeg','-y','-loglevel','error','-f','lavfi','-i',"color=black:s=320x180:r=60:d=4,drawbox=x=mod(t*60\\,280):y=80:w=40:h=30:color=red:t=fill,drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:enable='between(n,30,36)'",'-c:v','libx264','-pix_fmt','yuv420p',str(d/'video.mp4')],check=True)
    fields=['frame','t_ms','dt','zoom','z','pip','in_dx','in_dy','cam_yaw','cam_pitch','actions','marker']+[c+'.'+s for c in channels for s in ('tgt','x','v','out','clamp')]
    with (d/'run.csv').open('w',newline='',encoding='utf-8') as f:
        w=csv.DictWriter(f,fieldnames=fields); w.writeheader()
        for i in range(180):
            t=i/60; value=scale*math.exp(-max(t-.5,0)*3)*math.sin(max(t-.5,0)*12) if t>=.5 else 0
            row=dict(frame=i,t_ms=t*1000,dt=1/60,zoom=0,z=0,pip=0,in_dx=3 if 30<=i<40 else 0,in_dy=0,cam_yaw=0,cam_pitch=0,actions='',marker='flash' if i<7 else ('flick' if i==30 else ''))
            for c in channels:
                for s in ('tgt','x','v','out'): row[c+'.'+s]=value
                row[c+'.clamp']=int(abs(value)>.4)
            w.writerow(row)
    (d/'meta.json').write_text(json.dumps({'label':label}),encoding='utf-8')

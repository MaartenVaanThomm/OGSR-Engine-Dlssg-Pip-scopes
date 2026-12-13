"""Audit same-input camera and PiP behaviour separately from measured frame times."""
import argparse
import csv
from datetime import datetime
import json
import math
from pathlib import Path
from statistics import median

import r5_pairs
from series import require

def audit(root, motion):
    # The series validator checks input and result hashes before any reporting.
    report = r5_pairs.analyze(root, True, 'zoom' if motion else None)
    reference = {}
    records = []
    # The first measured stock run precedes 1a. Load the reference first.
    order = report['order']
    for key in sorted(order, key=lambda k: k != '1a'):
        folder = root / key
        meta = json.loads((folder/'run.json').read_text(encoding='utf-8-sig'))
        lines = (folder/'game.log').read_text(encoding='utf-8-sig',errors='replace').splitlines()
        def time_of(tag):
            hits = [line for line in lines if tag in line]
            require(len(hits) == 1, 'missing or duplicated '+tag)
            return datetime.strptime(hits[0].split(']')[0], '[%d.%m.%y %H:%M:%S.%f')
        startup = (time_of('[pip_bench] replay started') - time_of('R5START requested=')).total_seconds()
        require(startup > 0, 'clock reversal')
        with (folder/meta['csv']).open(encoding='utf-8-sig') as file:
            bench = list(csv.DictReader(file))
        if motion:
            with (folder/meta['csv'].replace('.bench.csv','.csv')).open(encoding='utf-8-sig') as file:
                camera = list(csv.DictReader(file))
        for seg in (('off','zoom','walk') if motion else ('still',)):
            ids = [i for i,row in enumerate(bench) if row['counted']=='1' and row['seg_name']==seg]
            require(len(ids)==400,'incomplete segment')
            if not motion:
                ids=ids[64:320]
            pip = [int(bench[i]['pip_ran']) for i in ids]
            row = dict(run=key,segment=seg,requested_to_replay_s=startup,pip_frames=sum(pip))
            if motion:
                inputs = [(m['actions'],int(m['in_dx']),int(m['in_dy'])) for m in (camera[i] for i in ids)]
                pose = [(float(camera[i]['cam_yaw']),float(camera[i]['cam_pitch'])) for i in ids]
                require(all(math.isfinite(v) for pair in pose for v in pair),'invalid camera')
                if key=='1a':
                    reference[seg]=(inputs,pose,pip)
                if key[0]!='0':
                    base,angles,mask=reference[seg]
                    row.update(input_rows_different=sum(x!=y for x,y in zip(inputs,base)),
                               pip_rows_different=sum(x!=y for x,y in zip(pip,mask)),
                               max_yaw_delta_rad=max(abs(math.remainder(a[0]-b[0],math.tau)) for a,b in zip(pose,angles)),
                               max_pitch_delta_rad=max(abs(a[1]-b[1]) for a,b in zip(pose,angles)))
            records.append(row)
    return sorted(records, key=lambda row: order.index(row['run']))

if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('root',type=Path)
    cli.add_argument('output',type=Path)
    cli.add_argument('--movement',action='store_true')
    args=cli.parse_args()
    rows=audit(args.root,args.movement)
    with args.output.open('x',encoding='utf-8',newline='') as stream:
        writer=csv.DictWriter(stream,rows[-1].keys(),lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)
    for seg in sorted({r['segment'] for r in rows}):
        group=[r for r in rows if r['run'][0]!='0' and r['segment']==seg]
        print(seg,{k:(min(v),median(v),max(v)) for k in list(group[0])[2:] if (v:=[r[k] for r in group])})

"""Check the two yard API paths at three predeclared camera frames."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import series


def require(value, message):
    if not value:
        raise ValueError(message)


def sample(a, b, w, h):
    require(len(a) == len(b) == w*h*4, 'wrong RGBA8 dimensions')
    require(a == b, 'back buffers differ')
    require(len(set(a[0::4])) > 16, 'insufficient image contrast')
    return hashlib.sha256(a).hexdigest()


def check(root, debug=False):
    inputs = None
    captures = []
    for arm, api, code in [('0a', 'renderer_r4 d3d11', 4), ('0r', 'renderer_r5 d3d12 11on12', 5)]:
        path = root / arm
        run = json.loads((path/'run.json').read_text(encoding='utf-8-sig'), object_pairs_hook=series.unique_json)
        log = path/'game.log'
        require(run['exit'] == 0 and run['id'] == arm and run['log_sha256'] == series.digest(log), 'wrong run identity')
        require(run['args'] == f'-nodlssg -r5_yard_test -r{code}' + (' -dxdbg' if debug else ''), 'wrong switches')
        lines = log.read_text(encoding='utf-8-sig',errors='replace').splitlines()
        def one(prefix):
            hits = [line[line.index(prefix):].strip() for line in lines if prefix in line]
            require(len(hits) == 1, f'{arm}: missing or duplicate {prefix}')
            return hits[0]
        active = one('R5START active=')
        m = re.fullmatch('R5START active='+api+r' vendor=([0-9a-f]+) device=([0-9a-f]+) size=2560x1440 feature=[0-9a-f]+',active)
        require(m, 'wrong adapter or size')
        identity = [run['revision'],run['exe_sha256'],run['profile_sha256'],*m.groups()]
        require(series.REV.fullmatch(identity[0]) and all(series.HEX.fullmatch(x) for x in identity[1:3]),'bad hashes')
        inputs = inputs or identity
        require(inputs == identity, 'input mismatch')
        require(one('R5YARD begin') == f'R5YARD begin api={code} width=2560 height=1440 test=1 bench=0', 'wrong mode')
        actual = [line[line.index('R5YARD reset'):].strip() for line in lines if 'R5YARD reset' in line]
        require(actual == ['R5YARD reset frame=80 size=1280x720','R5YARD reset frame=160 size=2560x1440'], 'missing reset')
        require(re.fullmatch(r'R5YARD focus left=1 paused=1 restored=1',one('R5YARD focus')), 'focus transfer failed')
        require(one('R5YARD end') == 'R5YARD end frames=360','incomplete run')
        if code == 5:
            require(one('R5PRESENT ') == 'R5PRESENT first d3d12', 'no native present')
            require(int(one('R5END retired=').split('=')[-1]) >= 360, 'missing retirement')
            require(re.fullmatch(f'R5DEBUG enabled={int(debug)} errors=0 warnings=[0-9]+',one('R5DEBUG ')), 'debug status')
        captures.append(run['log_sha256'])
    images = {}
    for frame,w,h in [(40,2560,1440),(120,1280,720),(220,2560,1440)]:
        a,b = [(root/arm/f'image.{frame}.rgba').read_bytes() for arm in ('0a','0r')]
        images[frame] = sample(a,b,w,h)
    require(images[40] != images[220], 'camera image did not change')
    return dict(identity=inputs, logs=captures, images=images, debug=debug)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('root',type=Path)
    cli.add_argument('--debug',action='store_true')
    args=cli.parse_args()
    print(json.dumps(check(args.root,args.debug),indent=2))

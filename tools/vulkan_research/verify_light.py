"""Verify paired combine_1 lighting captures and translate the exact permutation."""
import argparse
from contextlib import redirect_stdout
import json
from pathlib import Path
import subprocess
import sys

from linked_bindings import bindings
from translate_opaque import translate
from verify_proof import BUILD, HERE, parse, recompile, require, sha

ROOT = BUILD.parent
OUT = ROOT / 'translation-light'


def check():
    pin = {}
    for hit, mode in enumerate(('cold', 'warm')):
        directory = ROOT / f'light-{mode}-a'
        run = json.loads((directory / 'run.json').read_text())
        require(run['mode'] == mode and run['exit_code'] == 0 and '-r4_freeze_light' in run['arguments'], mode)
        identity = {k: run[k] for k in ('exe_sha256', 'profile_sha256', 'save_sha256', 'replay_sha256', 'arguments', 'cache')}
        require(pin.setdefault('run', identity) == identity, 'run identity')
        archive = directory / 'draw.bin'
        log = directory / 'game.log'
        issue = json.loads(subprocess.check_output([sys.executable, '-B', HERE.parent / 'renderer_research/overlap/freeze.py',
                                                   log, archive, '--light']))
        lines = subprocess.check_output([BUILD / 'Release/vulkan_opaque_digest.exe', archive, '--linked'], text=True).splitlines()
        require(len(lines) == 6 and lines[-2].split()[-1] == lines[-1].split()[-1] and
                lines[2].split()[-1] != lines[3].split()[-1], 'colour or depth control failed')
        proof = (directory / 'draw.bin.provenance').read_bytes()
        stages = parse(proof.decode(), hit, [line.split()[2] for line in lines[:2]])
        require([s['name'] for s in stages] == ['stub_screen_space', 'combine_1'], 'wrong lighting shaders')
        require(pin.setdefault('stages', stages) == stages, 'shader drift')
        if not hit:
            for stage in stages:
                cache = Path(run['cache']) / (stage['name'] + '.' + stage['profile'][:2]) / ('main-' + stage['profile'] + '-8')
                require(sha(cache.read_bytes()[8:]) == stage['dxbc'], 'stale cache')
                recompile(stage)
            with redirect_stdout(sys.stderr):
                translate(stages, OUT / 'light')
        layout = bindings(archive, 'light', OUT)
        require(pin.setdefault('modules', layout) == layout, 'layout drift')
        pin[mode] = dict(issue=issue, hashes=lines, log=sha(log.read_bytes()), proof=sha(proof))
    return pin


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidate', action='store_true')
    args = parser.parse_args()
    evidence = check()
    if args.candidate:
        print(json.dumps(evidence, indent=2))
    else:
        require(evidence == json.loads((HERE / 'light_proof.json').read_text()), 'lighting evidence drift')
        print('Verified lighting shader permutation, cache hits, issue records, bindings and attachment hashes')

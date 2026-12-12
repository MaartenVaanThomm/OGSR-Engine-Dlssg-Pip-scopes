"""Verify first-cascade depth captures against the R4 issue ledger and shader cache."""
import argparse
from contextlib import redirect_stdout
import json
from pathlib import Path
import subprocess
import sys

from verify_proof import BUILD, HERE, parse, recompile, require, sha, verify
from translate_opaque import translate
from linked_bindings import bindings

ROOT = BUILD.parent
OUT = ROOT / 'translation-sun'


def check():
    cold, warm = [ROOT / f'sun-{mode}-a' for mode in ('cold', 'warm')]
    opaque = verify(cold, warm)
    require(opaque['stages'] == json.loads((HERE / 'opaque_proof.json').read_text())['stages'], 'opaque drift')
    result = dict(exe=opaque['exe'], opaque=sha(json.dumps(opaque, sort_keys=True).encode()))
    for hit, directory in enumerate([cold, warm]):
        run = json.loads((directory / 'run.json').read_text())
        require(run['shadow'] and '-r4_readback' in run['arguments'], 'wrong profile')
        log = (directory / 'game.log').read_text().splitlines()
        mode = run['mode']
        frame = opaque[mode]['issue']['frame']
        records = [line.split('R4SHADOW ')[1] for line in log if 'R4SHADOW ' in line]
        require(len(records) == 2, 'missing shadow record')
        result[mode] = {}
        for view, name in enumerate(['pip', 'main']):
            archive = directory / ('draw.bin.sun-' + name)
            lines = subprocess.check_output([BUILD / 'Release/vulkan_opaque_digest.exe', archive, '--shadow'],
                                            text=True).splitlines()
            issue = f'{frame} {view} 0 28449 201231 339'
            require(records[view] == 'ok ' + issue and lines[2] == 'sun ' + issue, 'draw mismatch')
            index, = [i for i, line in enumerate(log) if f'R4CAST list {name} 0 ' in line]
            require(log[index+1].endswith('R4CAST draw 1 1 1 1 1 12 4 28449 201231 339 0'), 'caster identity')
            require(lines[3:5] == ['stride 12 raster 1 clip 1 bias 0 0 depth 4 mask 4294967295', 'POSITION 6 0']
                    and lines[5].startswith('b0 464 ') and len(lines) == 8, 'sun state')
            require(lines[6].split()[-1] != lines[7].split()[-1], 'no depth writes')
            proof = Path(str(archive) + '.provenance').read_bytes()
            stages = parse(proof.decode(), hit, [row.split()[2] for row in lines[:2]])
            require([s['name'] for s in stages] == ['shadow_direct_base', 'dumb'], 'unsupported permutation')
            if not hit and not view:
                for stage in stages:
                    cache = Path(run['cache']) / (stage['name'] + '.' + stage['profile'][:2]) / ('main-' + stage['profile'] + '-8')
                    require(sha(cache.read_bytes()[8:]) == stage['dxbc'], 'stale cache')
                    recompile(stage)
                with redirect_stdout(sys.stderr):
                    translate(stages, OUT / 'sun')
                result['stages'] = stages
            require(stages == result['stages'], 'permutation drift')
            layout = bindings(archive, 'sun', OUT)
            require(layout['vs']['slots'] == {'dynamic_transforms': [0, 0, 0]} and not layout['ps']['slots'], 'unexpected shader inputs')
            require(layout == result.setdefault('modules', layout), 'module drift')
            result[mode][name] = dict(archive=sha(archive.read_bytes()), proof=sha(proof), hashes=lines)
        require(result[mode]['pip']['hashes'][-1] != result[mode]['main']['hashes'][-1], 'aliased depth')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidate', action='store_true')
    evidence = check()
    if parser.parse_args().candidate:
        print(json.dumps(evidence, indent=2))
    else:
        require(evidence == json.loads((HERE / 'sun_proof.json').read_text()), 'sun evidence drift')
        print('Verified both views, shader identities, binding maps and shadow archives')

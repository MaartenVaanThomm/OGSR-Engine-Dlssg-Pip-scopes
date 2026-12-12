"""Verify a linked PiP producer and GS lens against the cold and warm captures."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

from verify_proof import ROOT, BUILD, HERE, COMPILER, FXC, parse, recompile, require, sha


def inspect(directory, hit, base=ROOT):
    run = json.loads((directory / 'run.json').read_text())
    require(run['mode'] == ('warm' if hit else 'cold') and run['exit_code'] == 0, 'launch')
    archive = directory / 'draw.bin'
    log = directory / 'game.log'
    issue = json.loads(subprocess.check_output([
        sys.executable, '-B', HERE.parent / 'renderer_research/overlap/freeze.py', log,
        archive, '--lens', '2', '--source', directory / 'draw.bin.source']))
    require(issue['slot'] == 5 and run['ordinal'] == 2, 'wrong linked draw')
    stages = {}
    evidence = dict(issue=issue, log=sha(log.read_bytes()), run=sha((directory / 'run.json').read_bytes()))
    for role, name, profiles in [('producer', 'draw.bin.source', ('vs', 'ps')),
                                  ('lens', 'draw.bin', ('vs', 'gs', 'ps'))]:
        subprocess.run([BUILD / 'Release/vulkan_reflect.exe', directory / name],
                       check=True, stdout=subprocess.PIPE)
        lines = subprocess.check_output([BUILD / 'Release/vulkan_opaque_digest.exe',
                                         directory / name, '--linked'], text=True).splitlines()
        shaders = [line.split() for line in lines[:len(profiles)]]
        require(tuple(row[0] for row in shaders) == profiles, 'wrong shader stages')
        proof = (directory / (name + '.provenance')).read_bytes()
        stages[role] = parse(proof.decode(), hit, [row[2] for row in shaders],
                             [stage + '_5_0' for stage in profiles], base)
        evidence[role] = dict(proof=sha(proof), hashes=lines)
    return run, stages, evidence


def verify(cold, warm, base=ROOT):
    a, left, first = inspect(cold, False, base)
    b, right, second = inspect(warm, True, base)
    require(left == right, 'stage mismatch')
    require(all(a[k] == b[k] for k in ('exe_sha256', 'profile_sha256', 'save_sha256',
            'replay_sha256', 'arguments', 'cache', 'ordinal')), 'different launch inputs')
    for stages in left.values():
        for stage in stages:
            cache = Path(a['cache']) / (stage['name'] + '.' + stage['profile'][:2]) / ('main-' + stage['profile'] + '-8')
            require(sha(cache.read_bytes()[8:]) == stage['dxbc'], 'stale cache payload')
            recompile(stage, base)
    return dict(compiler=sha(COMPILER.read_bytes()), fxc=sha(FXC.read_bytes()), exe=a['exe_sha256'],
                stages=left, cold=first, warm=second)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cold', type=Path)
    parser.add_argument('warm', type=Path)
    parser.add_argument('--candidate', action='store_true')
    args = parser.parse_args()
    evidence = verify(args.cold, args.warm)
    if args.candidate:
        print(json.dumps(evidence, indent=2))
    else:
        require(evidence == json.loads((HERE / 'linked_proof.json').read_text()), 'linked evidence differs')
        print('Verified linked captures, stage identities and FXC rebuilds')

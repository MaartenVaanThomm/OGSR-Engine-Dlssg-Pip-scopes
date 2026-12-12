"""Rebuild and check a matched R4 lens precision pair outside the install."""
import argparse
from contextlib import redirect_stdout
import json
from pathlib import Path
import sys

from linked_bindings import bindings
from translate_opaque import translate
from verify_linked import verify
from verify_proof import BUILD, HERE, require, sha

sys.path.insert(0, str(HERE.parent / 'renderer_research/frozen'))
from lens_precision import SOURCE, variant

ROOT = BUILD.parent
BASE = ROOT / 'precise-shaders'
OUT = ROOT / 'translation-precise'


def check(offset):
    captures = [ROOT / f'precise-{offset}-{mode}' for mode in ('cold', 'warm')]
    for directory in captures:
        run = json.loads((directory / 'run.json').read_text())
        require(run['precise'] and f'-r4_draw_offset {offset} ' in run['arguments'], 'profile mismatch')
    pin = verify(*captures, BASE)
    original = json.loads((HERE / 'linked_proof.json').read_text())
    for key in ('compiler', 'fxc', 'exe'):
        require(pin[key] == original[key], key)
    require(pin['stages']['producer'] == original['stages']['producer'], 'producer permutation')
    for stage, old in zip(pin['stages']['lens'], original['stages']['lens'], strict=True):
        kind = stage['profile'][:2]
        source = (SOURCE / f'3dss_reticle.{kind}').read_bytes()
        require(sha(source) == old['sha256'] and sha(variant(source, kind)) == stage['sha256'], kind)
        for key in ('source', 'name', 'entry', 'profile', 'flags', 'macros', 'includes'):
            require(stage[key] == old[key], key)
    layout = json.loads((HERE / 'linked_bindings.json').read_text())
    modules = {}
    for role, name in [('producer', 'draw.bin.source'), ('lens', 'draw.bin')]:
        with redirect_stdout(sys.stderr):
            translate(pin['stages'][role], OUT / role, BASE)
        first, second = [bindings(d / name, role, OUT) for d in captures]
        require(first == second and first.keys() == layout[role].keys(), role)
        modules[role] = {}
        for stage, item in first.items():
            require(item['slots'] == layout[role][stage]['slots'], stage)
            modules[role][stage] = item['sha256']
    return dict(modules=modules, proof_sha256=sha(json.dumps(pin, sort_keys=True).encode()),
                cold=pin['cold']['issue'], warm=pin['warm']['issue'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('offset', type=int, choices=[101, 217, 273])
    parser.add_argument('--candidate', action='store_true')
    args = parser.parse_args()
    evidence = check(args.offset)
    if args.candidate:
        print(json.dumps(evidence, indent=2))
    else:
        require(evidence == json.loads((HERE / f'precise-{args.offset}.json').read_text()), 'pin mismatch')
        print('Precision pair, cached DXBC, SPIR-V and binding maps verified')

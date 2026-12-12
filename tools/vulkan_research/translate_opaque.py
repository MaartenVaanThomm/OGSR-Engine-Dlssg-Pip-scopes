"""Translate pinned R4 shader stages offline."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = Path('D:/Gry/OGSR-GA-vulkan-research/gamedata/shaders')
OUT = Path('D:/Build/OGSR-vulkan-research/translation')
BIN = Path('C:/VulkanSDK/1.4.363.0/Bin')

def check_source(path, digest, base=ROOT):
    p = (base / path.replace('\\', '/')).resolve()
    if not p.is_relative_to(base.resolve()) or hashlib.sha256(p.read_bytes().removeprefix(b'\xef\xbb\xbf')).hexdigest() != digest:
        raise ValueError(f'pinned source mismatch: {path}')
    return p

def run(cmd, log):
    result = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    log.write_text(result.stdout, encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'{cmd[0]} failed; see {log}')
    return result.stdout

def translate(stages, out, base=ROOT):
    out.mkdir(parents=True, exist_ok=True)
    for stage in stages:
        kind = stage['profile'][:2]
        if kind not in ('vs', 'gs', 'ps') or stage['entry'] != 'main' or stage['flags'] != 8:
            raise ValueError('unexpected pinned shader contract')
        source = check_source(stage['source'], stage['sha256'], base)
        for _, _, path, digest in stage['includes']:
            check_source(path, digest, base)
        output = out / (kind + '.spv')
        output.unlink(missing_ok=True)
        cmd = [BIN / 'dxc.exe', '-spirv', '-fspv-target-env=vulkan1.3', '-fvk-use-dx-layout', '-fvk-auto-shift-bindings', '-T', kind + '_6_0', '-HV', '2018', '-E', 'main', '-Zpr', '-Fo', output]
        shifts = {'b': {'vs': 0, 'ps': 16, 'gs': 128}[kind], 't': 32, 's': 64, 'u': 96}
        for reg, shift in shifts.items():
            cmd += ['-fvk-' + reg + '-shift', str(shift), '0']
        for key, value in stage['macros']:
            cmd += ['-D', key + '=' + value]
        cmd += ['-I', base / 'r3', '-I', base, source]
        run(cmd, out / (kind + '.compile.log'))
        run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', output], out / (kind + '.validate.log'))
        reflection = run([BIN / 'spirv-cross.exe', output, '--reflect'], out / (kind + '.json'))
        json.loads(reflection)
        run([BIN / 'spirv-dis.exe', output], out / (kind + '.spvasm'))
        print(kind, hashlib.sha256(output.read_bytes()).hexdigest())

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--linked', action='store_true')
    args = parser.parse_args()
    if args.linked:
        pin = json.loads((HERE / 'linked_proof.json').read_text(encoding='utf-8'))
        for role in ('producer', 'lens'):
            translate(pin['stages'][role], OUT.parent / 'translation-linked' / role)
    else:
        pin = json.loads((HERE / 'opaque_proof.json').read_text(encoding='utf-8'))
        translate(pin['stages'], OUT)

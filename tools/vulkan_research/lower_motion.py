"""Generate pinned opaque-PS motion arithmetic probes offline; no GPU required."""
import hashlib
from pathlib import Path
import shutil
import subprocess

from translate_opaque import BIN, OUT

ROOT = OUT.parent / 'motion'
VS = OUT.parent / 'translation-fma' / 'vs.spv'
PINS = {
    'ps': 'ab42b27f24c801a9810d3987f66010c7917b6e571d0d67b4dc52c5f999d4ab13',
    'vs': 'fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf',
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f'expected exactly one occurrence: {old}')
    return source.replace(old, new, 1)


def lower(source, variant):
    if variant != 'div-nocontract':
        source = replace_once(source, '%553 = OpFDiv %v2float %549 %552',
            '%motion_rcp0 = OpFDiv %float %float_1 %551\n'
            '        %553 = OpVectorTimesScalar %v2float %549 %motion_rcp0')
        source = replace_once(source, '%558 = OpFDiv %v2float %554 %557',
            '%motion_rcp1 = OpFDiv %float %float_1 %556\n'
            '        %558 = OpVectorTimesScalar %v2float %554 %motion_rcp1')
    if variant == 'rcp-fma':
        source = replace_once(source, '%559 = OpFSub %v2float %553 %558',
            '%motion_neg = OpFNegate %v2float %554\n'
            '        %motion_rcp1v = OpCompositeConstruct %v2float %motion_rcp1 %motion_rcp1\n'
            '        %559 = OpExtInst %v2float %1 Fma %motion_neg %motion_rcp1v %553')
    if variant in ('div-nocontract', 'rcp-nocontract'):
        decorations = ['%553', '%558', '%559']
        if variant == 'rcp-nocontract':
            decorations += ['%motion_rcp0', '%motion_rcp1']
        marker = '               OpDecorate '
        pos = source.find(marker)
        if pos < 0:
            raise ValueError('missing decoration section')
        source = source[:pos] + ''.join(f'               OpDecorate {x} NoContraction\n' for x in decorations) + source[pos:]
    return source


def main():
    ps = OUT / 'ps.spv'
    for key, path in [('ps', ps), ('vs', VS)]:
        if digest(path) != PINS[key]:
            raise ValueError(f'unrecognized {key}: {path}')
    source = subprocess.check_output([str(BIN / 'spirv-dis.exe'), str(ps)], text=True)
    for name in ('div-nocontract', 'rcp-mul', 'rcp-nocontract', 'rcp-fma'):
        dest = ROOT / name
        dest.mkdir(parents=True, exist_ok=True)
        asm = dest / 'ps.spvasm'
        asm.write_text(lower(source, name), encoding='utf-8')
        subprocess.run([str(BIN / 'spirv-as.exe'), '--target-env', 'vulkan1.3', str(asm), '-o', str(dest / 'ps.spv')], check=True)
        subprocess.run([str(BIN / 'spirv-val.exe'), '--target-env', 'vulkan1.3', str(dest / 'ps.spv')], check=True)
        shutil.copyfile(VS, dest / 'vs.spv')
        if digest(dest / 'vs.spv') != PINS['vs']:
            raise ValueError('VS copy mismatch')
        print(f'{name} ps={digest(dest / "ps.spv")} vs={digest(dest / "vs.spv")}')


if __name__ == '__main__':
    main()

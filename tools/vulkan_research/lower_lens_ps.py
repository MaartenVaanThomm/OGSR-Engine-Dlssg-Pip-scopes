"""Diagnostic-only lowering of the pinned lens PS. Keep canonical replay unchanged."""
import json
import re
import subprocess
from translate_opaque import BIN, HERE, OUT
from verify_proof import require, sha


def transform(source, variant):
    if variant == 'coarse':
        source = source.replace('OpCapability Shader', 'OpCapability Shader\nOpCapability DerivativeControl')
        source, count = re.subn(r'\b(OpDPdx|OpDPdy|OpFwidth) ', r'\1Coarse ', source)
        require(count == 14, 'derivative sites')
        return source
    def expand(m):
        dst, arg = m.groups()
        a, b = ('0', '1') if variant == 'xy' else ('1', '0')
        c = ['%float_12_9898005', '%float_78_2330017']
        temp = f'%grain{dst[1:]}'
        return f"""{temp}a = OpCompositeExtract %float {arg} {a}
{temp}b = OpCompositeExtract %float {arg} {b}
{temp}p = OpFMul %float {temp}a {c[int(a)]}
{dst} = OpExtInst %float %1 Fma {temp}b {c[int(b)]} {temp}p"""
    source, count = re.subn(r'(%\d+) = OpDot %float (%\d+) %145\n', lambda m: expand(m)+'\n', source)
    require(count == 26, 'grain dot sites')
    return source


if __name__ == '__main__':
    pin = json.loads((HERE / 'linked_bindings.json').read_text())
    ps = OUT.parent / 'translation-linked/lens/ps.spv'
    require(sha(ps.read_bytes()) == pin['lens']['ps']['sha256'], 'unknown lens')
    source = subprocess.check_output([BIN / 'spirv-dis.exe', ps], text=True)
    for variant in ('coarse', 'xy', 'yx'):
        dest = OUT.parent / 'lens-lowering' / variant
        dest.mkdir(exist_ok=True, parents=True)
        asm, output = dest / 'ps.spvasm', dest / 'ps.spv'
        asm.write_text(transform(source, variant))
        subprocess.run([BIN / 'spirv-as.exe', '--target-env', 'vulkan1.3', asm, '-o', output], check=True)
        subprocess.run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', output], check=True)
        print(variant, sha(output.read_bytes()))

"""Use the terrain ordered FMA diagnostic on the single pinned shadow transform."""
import json
import shutil
import subprocess

from lower_transform import lower
from translate_opaque import BIN, HERE, OUT
from verify_proof import require, sha

source = OUT.parent / 'translation-sun/sun'
dest = OUT.parent / 'sun-fused'
pin = json.loads((HERE / 'sun_proof.json').read_text())
for stage in ('vs', 'ps'):
    require(sha((source / (stage + '.spv')).read_bytes()) == pin['modules'][stage]['sha256'], stage)
dest.mkdir(exist_ok=True)
original = subprocess.check_output([BIN / 'spirv-dis.exe', source / 'vs.spv'], text=True)
asm = dest / 'vs.spvasm'
asm.write_text(lower(original, sun=True), encoding='utf-8')
vs = dest / 'vs.spv'
subprocess.run([BIN / 'spirv-as.exe', '--target-env', 'vulkan1.3', asm, '-o', vs], check=True)
subprocess.run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', vs], check=True)
shutil.copyfile(source / 'ps.spv', dest / 'ps.spv')
print(sha(vs.read_bytes()))

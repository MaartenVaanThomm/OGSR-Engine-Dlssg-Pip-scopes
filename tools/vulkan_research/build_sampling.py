"""Build paired diagnostic pixel shaders without accessing a graphics device."""
import shutil
from pathlib import Path
from translate_opaque import BIN, HERE, OUT, run

source = HERE / 'sampling.hlsl'
fxc = sorted(Path('C:/Program Files (x86)/Windows Kits/10/bin').glob('*/x64/fxc.exe'))[-1]
for mode, name in enumerate(('uv', 'dx', 'dy', 'implicit', 'level', 'gradient', 'coarse-x', 'coarse-y', 'coarse', 'fine', 'grid')):
    folder = OUT.parent / 'sampling' / name
    folder.mkdir(exist_ok=True, parents=True)
    shutil.copyfile(OUT.parent / 'translation-fma/vs.spv', folder / 'vs.spv')
    define = f'MODE={mode}'
    ps = folder / 'ps.spv'
    run([fxc, '/T', 'ps_5_0', '/D', define, '/Fo', folder / 'ps.dxbc',
         '/Fc', folder / 'ps.asm', source], folder / 'fxc.log')
    run([BIN / 'dxc.exe', '-spirv', '-fspv-target-env=vulkan1.3', '-T', 'ps_6_0',
         '-D', define, '-Fo', ps, source], folder / 'dxc.log')
    run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', ps], folder / 'validate.log')
    run([BIN / 'spirv-dis.exe', ps], folder / 'ps.spvasm')

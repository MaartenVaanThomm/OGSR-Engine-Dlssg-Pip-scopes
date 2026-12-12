"""Test ordered fused transforms on the linked lens VS alone."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from lower_transform import lower
from translate_opaque import BIN, HERE, OUT


def main():
    source = OUT.parent / 'translation-linked'
    dest = OUT.parent / 'linked-fma'
    bindings = json.loads((HERE / 'linked_bindings.json').read_text())
    for name, stages in bindings.items():
        (dest / name).mkdir(parents=True, exist_ok=True)
        for stage, record in stages.items():
            path = source / name / (stage + '.spv')
            if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
                raise ValueError(f'unknown shader {path}')
            target = dest / name / path.name
            if (name, stage) != ('lens', 'vs'):
                shutil.copyfile(path, target)
                continue
            asm = target.with_suffix('.spvasm')
            original = subprocess.check_output([BIN / 'spirv-dis.exe', path], text=True)
            asm.write_text(lower(original, lens=True), encoding='utf-8')
            subprocess.run([BIN / 'spirv-as.exe', '--target-env', 'vulkan1.3', asm, '-o', target], check=True)
            subprocess.run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', target], check=True)
            print(hashlib.sha256(target.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()

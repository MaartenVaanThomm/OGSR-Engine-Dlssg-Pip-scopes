"""Check linked shader interfaces and map reflected DXBC slots to SPIR-V bindings."""
import argparse
import json
from pathlib import Path
import re
import subprocess

from verify_proof import BUILD, require, sha
from translate_opaque import BIN, OUT


def bindings(archive, role, directory=OUT.parent / 'translation-linked'):
    lines = subprocess.check_output([BUILD / 'Release/vulkan_reflect.exe', archive], text=True)
    dx = {}
    for line in lines.splitlines():
        header = re.fullmatch(r'(VS|GS|PS) (\S+) type=(\d+) slot=(\d+) count=1 dimension=(\d+)', line)
        if header:
            stage, name, kind, slot, dimension = header.groups()
            require((kind, dimension) in [('0', '0'), ('2', '4'), ('2', '9'), ('3', '0')], line)
            key = (stage.lower(), name, int(kind))
            require(key not in dx, line)
            members = {}
            dx[key] = (int(slot), members, dimension)
        elif line != 'Reflection validation passed':
            var = re.fullmatch(r'  (\S+) offset=(\d+) size=(\d+)', line)
            require(var and key[2] == 0, line)
            members[var[1]] = int(var[2])
    result = {}
    used = set()
    outputs = {}
    for stage in (['vs', 'gs', 'ps'] if role == 'lens' else ['vs', 'ps']):
        root = directory / role
        binary = root / (stage + '.spv')
        subprocess.run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', binary], check=True)
        module = json.loads(subprocess.check_output([BIN / 'spirv-cross.exe', binary, '--reflect']))
        require(module['entryPoints'][0]['mode'] == {'vs':'vert','gs':'geom','ps':'frag'}[stage], stage)
        if stage != 'vs':
            for item in module.get('inputs', []):
                require(outputs.get(item['location']) == (item['type'], item['name'].removeprefix('in.var.')),
                        f'{stage} input mismatch {item}')
        outputs = {item['location']: (item['type'], item['name'].removeprefix('out.var.'))
                   for item in module.get('outputs', [])}
        slots = {}
        for group, kind in [('ubos', 0), ('separate_images', 2), ('separate_samplers', 3)]:
            for item in module.get(group, []):
                name = item['name'].removeprefix('type.')
                slot, members, dimension = dx.pop((stage, name, kind))
                require(item['set'] == 0 and item['binding'] not in used and 'array' not in item, name)
                used.add(item['binding'])
                if kind == 0:
                    offsets = {m['name']:m['offset'] for m in module['types'][item['type']]['members']}
                    require(offsets == members, f'{role}/{stage}/{name} offsets {offsets} vs {members}')
                else:
                    require(item['type'] == {'0':'sampler','4':'texture2D','9':'textureCube'}[dimension], name)
                slots[name] = [kind, slot, item['binding']]
        result[stage] = dict(sha256=sha(binary.read_bytes()), slots=slots)
    require(not dx, f'untranslated {dx}')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    args = parser.parse_args()
    print(json.dumps({role:bindings(args.capture / file, role) for role, file in
                      [('producer','draw.bin.source'), ('lens','draw.bin')]}, indent=2))

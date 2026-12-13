"""Matched FXC and DXC diagnostic variants of the pinned linked lens pixel shader.

Offline only: CPU shader compiles and reflection, no game, GPU or install changes.
Every probe is the real private 3dss_reticle.ps source with (a) an input/resource
"sink" that keeps the original interface alive and (b) one early return placed at a
documented checkpoint. Compiler flags, macros and include roots come from
linked_proof.json. Writes <out>/<name>/{ps.dxbc,ps.spv,...} and <out>/manifest.json.

Author: Claude Sonnet 5.5 (claude-sonnet-5-5)
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

from translate_opaque import BIN, HERE, ROOT, check_source
from verify_proof import FXC

OUT = Path('D:/Build/OGSR-vulkan-research/lens-probes')
SPV_BASE = Path('D:/Build/OGSR-vulkan-research/translation-linked/lens')

# DXC names the Vulkan inputs by semantic; map them back to the vf members.
MEMBER = {'TEXCOORD0': 'tc0', 'POSITION0': 'w_P', 'TANGENT0': 'w_T', 'BINORMAL0': 'w_B',
          'NORMAL0': 'w_N', 'POSITION1': 'v_P', 'TANGENT1': 'v_T', 'BINORMAL1': 'v_B',
          'NORMAL1': 'v_N'}
WIDTH = {'tc0': 2}  # every other member is float3
TRIGGER = 'I.tc0.x > 3.0e38'  # outside the measured mesh UV range

# name -> (anchor line (must be unique), return statement, description).
# anchor None = start of main.
PROBES = {
    'grain': ('    float3 n_tan = normalize(float3(dir * slope, 1.0));',
              'return float4(grain + 0.5, t, outer_alpha, 1);', 'bezel grain, radial distance and alpha'),
    'no_grain': ('    float3 n_tan = normalize(float3(dir * slope, 1.0));',
                 'grain = 0.0;', 'original lens with only the procedural bezel grain neutralised'),
    'housing': ('    float matte_scale = lerp(0.85, 1.05, hard_t)',
                'return float4(ref_col, 1);', 'bezel scene light reference'),
    'bezel_alpha': ('    float2 dir = (tc_mesh - 0.5) / max(r_mesh, 1e-5);',
                    'return float4(outer_alpha, r_mesh, aa, 1);', 'alpha, radius and derivative inside bezel'),
    'white': (None, 'return float4(1, 1, 1, 1);',
              'constant white: pure coverage of the lens geometry'),
    'tc0': (None, 'return float4(I.tc0, 0, 1);',
            'interpolated GS output tc0.xy (before any lens remap)'),
    'lens_tc': ('    float RETICLE_SIZE = s3ds_param_1.x;', 'return float4(lens_tc, 0, 1);',
                'lens_tc.xy after the PiP enlarged-lens remap (bezel early return kept)'),
    'clamp_rect': ('    float RETICLE_SIZE = s3ds_param_1.x;', 'return pip_lens_clamp_rect;',
                   'pip_lens_clamp_rect uniform (u1<u0 means clamp inactive)'),
    'reticle_tc': ('    float4 mark_texture = float4(0, 0, 0, 0);', 'return float4(reticle_tc, 0, 1);',
                   'reticle_tc.xy after rigid/projected mapping and lg correction'),
    'mark_texture': ('    float4 giperon_sfp;', 'return mark_texture;',
                     's_base reticle sample (zero outside [0,1])'),
    'screen_tc': ('    float3 back;', 'return float4(screen_tc, 0, 1);',
                  'hpos.xy * screen_res.zw'),
    'scope_tc': ('    float3 back;', 'return float4(scope_tc, 0, 1);',
                 'actual UV fed to the back-image sampling (zoom, shift, res scale)'),
    'prev_actual': ('    float3 back;', 'return float4(pip_prev_sample(scope_tc).rgb, 1);',
                    's_prev_frame at scope_tc through the real helper (smp_base or clamp path)'),
    'prev_actual0': ('    float3 back;', 'return float4(pip_prev_sample0(scope_tc).rgb, 1);',
                     's_prev_frame at scope_tc, mip 0 (isolates anisotropy/mip selection)'),
    'prev_screen': ('    float3 back;', 'return float4(pip_prev_sample(screen_tc).rgb, 1);',
                    's_prev_frame at screen_tc (no lens remap)'),
    'back': ('    // Reflections', 'return float4(back, 1);',
             'back image after lens glass, lg, LENS_COLOR, thermal/NV (before layers)'),
    'pre_tonemap': ('    // Tonemapping',
                    'return float4(lerp(lerp(back, final_scope_1.rgb, final_scope_1.a), '
                    'final_scope_2.rgb, final_scope_2.a), 1);',
                    'layer composite before tonemap, specular and dirt'),
    'no_bezel': ('    if (bezel_blend > 0.001)', 'return float4(final_scope, 1);',
                 'final colour without the bezel blend'),
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def run(cmd, log):
    result = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding='utf-8', errors='replace')
    log.write_text(result.stdout, encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'{Path(str(cmd[0])).name} failed; see {log}')


def stage_of(pin, profile):
    stage, = (s for s in pin['stages']['lens'] if s['profile'] == profile)
    return stage


def fxc(stage, source, folder, tag, base):
    out = folder / (tag + '.dxbc')
    cmd = [FXC, '/nologo', '/Zpr', '/E', 'main', '/T', stage['profile'], '/I', base / 'r3',
           '/I', base, '/Fo', out, '/Fc', folder / (tag + '.fxc.asm')]
    for key, value in stage['macros']:
        cmd += ['/D', key + '=' + value]
    run(cmd + [source], folder / (tag + '.fxc.log'))
    return out


def dxc(stage, source, folder, tag, base):
    kind = stage['profile'][:2]
    out = folder / (tag + '.spv')
    cmd = [BIN / 'dxc.exe', '-spirv', '-fspv-target-env=vulkan1.3', '-fvk-use-dx-layout',
           '-fvk-auto-shift-bindings', '-T', kind + '_6_0', '-HV', '2018', '-E', 'main', '-Zpr', '-Fo', out]
    shifts = {'b': {'vs': 0, 'ps': 16, 'gs': 128}[kind], 't': 32, 's': 64, 'u': 96}
    for reg, shift in shifts.items():
        cmd += ['-fvk-' + reg + '-shift', str(shift), '0']
    for key, value in stage['macros']:
        cmd += ['-D', key + '=' + value]
    run(cmd + ['-I', base / 'r3', '-I', base, source], folder / (tag + '.dxc.log'))
    run([BIN / 'spirv-val.exe', '--target-env', 'vulkan1.3', out], folder / (tag + '.validate.log'))
    reflection = subprocess.check_output([BIN / 'spirv-cross.exe', out, '--reflect'], text=True)
    (folder / (tag + '.json')).write_text(reflection, encoding='utf-8')
    return out, json.loads(reflection)


# ---- DXBC reflection from the FXC listing ------------------------------------------------

def signature(asm, title):
    """Rows (name, index, mask, register, sysvalue, format, used) of a signature table."""
    lines = asm.splitlines()
    for i, line in enumerate(lines):
        if line.startswith('// ' + title):
            break
    else:
        return []
    rows = []
    for line in lines[i + 1:]:
        if not line.startswith('//'):
            break
        parts = line[2:].split()
        if len(parts) >= 6 and parts[1].isdigit() and re.fullmatch(r'[xyzw]+|', parts[2]):
            rows.append(tuple(parts[:6]) + (parts[6] if len(parts) > 6 else '',))
        elif rows and not parts:
            break
    return rows


def bindings(asm):
    rows = {}
    on = False
    for line in asm.splitlines():
        if line.startswith('// Resource Bindings:'):
            on = True
        elif on and line.startswith('//'):
            parts = line[2:].split()
            if len(parts) >= 6 and parts[0] not in ('Name',) and not parts[0].startswith('-'):
                rows[parts[0]] = (parts[1], parts[2], parts[3], parts[4], parts[5])
        elif on and rows:
            break
    return rows


def cbuffers(asm):
    layout, current = {}, None
    for line in asm.splitlines():
        m = re.match(r'// cbuffer (\S+)', line)
        if m:
            current = layout.setdefault(m.group(1), {})
            continue
        m = re.match(r'//\s+(?:\w+)\s+(\w+)(?:\[\d+\])?;\s+// Offset:\s+(\d+) Size:\s+(\d+)', line)
        if m and current is not None:
            current[m.group(1)] = (int(m.group(2)), int(m.group(3)), '[unused]' in line)
        elif line.startswith('// }'):
            current = None
    return layout


def dx_reflect(folder, tag):
    asm = (folder / (tag + '.fxc.asm')).read_text(encoding='utf-8', errors='replace')
    return dict(inputs=signature(asm, 'Input signature'), outputs=signature(asm, 'Output signature'),
                bindings=bindings(asm), cbuffers=cbuffers(asm))


def key(row):
    return (row[0], row[1])


def dx_compare(probe, base, gs, issues, notes):
    """probe PS vs baseline PS, and PS inputs vs the GS outputs."""
    base_in = {key(r): r for r in base['inputs']}
    gs_out = {key(r): r for r in gs['outputs']}
    probe_in = {key(r): r for r in probe['inputs']}
    for k, row in probe_in.items():
        want = base_in.get(k)
        if want is None:
            issues.append(f'dxbc input {k} absent from the original PS')
        elif want[:6] != row[:6]:
            issues.append(f'dxbc input {k} differs: {row[:6]} vs {want[:6]}')
        out = gs_out.get(k)
        if out is None:
            issues.append(f'dxbc input {k} has no GS output')
        elif (out[3], out[5]) != (row[3], row[5]) or not set(row[2]) <= set(out[2]):
            issues.append(f'dxbc input {k} incompatible with GS output {out[:6]}')
    notes['dxbc_dropped_inputs'] = sorted(' '.join(k) for k in base_in if k not in probe_in)
    notes['dxbc_unused_inputs'] = sorted(' '.join(key(r)) for r in probe['inputs'] if r[6] == '' and r[0] != 'SV_Position')
    for name, row in probe['bindings'].items():
        if base['bindings'].get(name) != row:
            issues.append(f'dxbc binding {name} differs: {row} vs {base["bindings"].get(name)}')
    notes['dxbc_dropped_bindings'] = sorted(set(base['bindings']) - set(probe['bindings']))
    for cb, members in probe['cbuffers'].items():
        for name, (offset, size, _) in members.items():
            if base['cbuffers'].get(cb, {}).get(name, (None,))[:2] != (offset, size):
                issues.append(f'dxbc cbuffer {cb}.{name} layout differs')


def vk_compare(probe, base, gs, issues, notes):
    base_in = {i['location']: i for i in base['inputs']}
    gs_out = {i['location']: i for i in gs['outputs']}
    probe_in = {i['location']: i for i in probe['inputs']}
    for loc, item in probe_in.items():
        want, out = base_in.get(loc), gs_out.get(loc)
        if want is None or (want['type'], want['name']) != (item['type'], item['name']):
            issues.append(f'spirv input location {loc} {item["name"]} differs from the original PS')
        if out is None or out['type'] != item['type'] or out['name'].split('.')[-1] != item['name'].split('.')[-1]:
            issues.append(f'spirv input location {loc} {item["name"]} incompatible with GS output')
    notes['spirv_dropped_inputs'] = sorted(f'{l} {i["name"]}' for l, i in base_in.items() if l not in probe_in)
    notes['spirv_gs_outputs_unconsumed'] = sorted(f'{l} {i["name"]}' for l, i in gs_out.items() if l not in probe_in)
    seen = set()
    for group in ('ubos', 'separate_images', 'separate_samplers'):
        theirs = {r['name']: r for r in base.get(group, [])}
        for item in probe.get(group, []):
            seen.add(item['name'])
            want = theirs.get(item['name'])
            if want is None or (want['set'], want['binding']) != (item['set'], item['binding']) or (
                    group != 'ubos' and want['type'] != item['type']):
                issues.append(f'spirv {group} {item["name"]} differs from the original PS')
            if group == 'ubos':
                if want and want.get('block_size') != item.get('block_size'):
                    issues.append(f'spirv ubo {item["name"]} block size differs')
                if want and probe['types'][item['type']]['members'] != base['types'][want['type']]['members']:
                    issues.append(f'spirv ubo {item["name"]} member offsets differ')
    expected = {r['name'] for g in ('ubos', 'separate_images', 'separate_samplers') for r in base.get(g, [])}
    notes['spirv_dropped_bindings'] = sorted(expected - seen)


# ---- source patching ---------------------------------------------------------------------

def sink(inputs, base_vk):
    """HLSL that references every member in `inputs` and every original resource, never executed."""
    terms = []
    for member in inputs:
        terms.append(f'float4(I.{member}, 0, 0)' if WIDTH.get(member, 3) == 2 else f'float4(I.{member}, 0)')
    samplers = [s['name'] for s in base_vk.get('separate_samplers', [])]
    for n, tex in enumerate(i['name'] for i in base_vk.get('separate_images', [])):
        terms.append(f'{tex}.SampleLevel({samplers[n % len(samplers)]}, I.tc0, 0)')
    for ubo in base_vk.get('ubos', []):
        for member in base_vk['types'][ubo['type']]['members']:
            if member['type'] == 'vec4':
                terms.append(member['name'])
                break
    return terms


def patch(raw, anchor, ret, terms):
    text = raw.decode('utf-8')
    nl = '\r\n' if '\r\n' in text else '\n'
    main = re.search(r'float4 main\(vf I\) : SV_Target\r?\n\{\r?\n', text)
    if main is None:
        raise ValueError('lens PS main() not found')
    guard = '    if (' + TRIGGER + ')' + nl + '        return ' + ' + '.join(terms) + ';' + nl
    # (the guard is inserted at the start of main; the probe return at its own anchor)
    if anchor is None:
        text = text[:main.end()] + guard + '    ' + ret + nl + text[main.end():]
    else:
        if text.count(anchor) != 1:
            raise ValueError(f'anchor not unique ({text.count(anchor)}): {anchor.strip()}')
        text = text[:main.end()] + guard + text[main.end():]
        text = text.replace(anchor, '    ' + ret + nl + anchor)
    return text.encode('utf-8')


def main_(args):
    pin = json.loads((HERE / 'linked_proof.json').read_text(encoding='utf-8'))
    base = ROOT
    ps, gs = stage_of(pin, 'ps_5_0'), stage_of(pin, 'gs_5_0')
    for stage in (ps, gs):
        check_source(stage['source'], stage['sha256'], base)
        for _, _, path, digest in stage['includes']:
            check_source(path, digest, base)
    names = list(PROBES) if not args.probe else args.probe
    for name in names:
        if name not in PROBES:
            raise SystemExit('unknown probe ' + name)
    if args.list:
        for name, (_, _, text) in PROBES.items():
            print(f'{name}\t{text}')
        return 0
    out = args.out
    ref = out / '_reference'
    ref.mkdir(parents=True, exist_ok=True)
    raw = (base / ps['source']).read_bytes()

    # Reference: the unmodified PS and GS through the identical pipeline.
    original = ref / '3dss_reticle.ps'
    original.write_bytes(raw)
    gs_src = ref / '3dss_reticle.gs'
    gs_src.write_bytes((base / gs['source']).read_bytes())
    ps_dxbc = fxc(ps, original, ref, 'ps', base)
    gs_dxbc = fxc(gs, gs_src, ref, 'gs', base)
    ps_spv, ps_vk = dxc(ps, original, ref, 'ps', base)
    gs_spv, gs_vk = dxc(gs, gs_src, ref, 'gs', base)
    control = dict(
        ps_dxbc=sha(ps_dxbc.read_bytes()), ps_dxbc_pinned=ps['dxbc'],
        gs_dxbc=sha(gs_dxbc.read_bytes()), gs_dxbc_pinned=gs['dxbc'],
        ps_spv=sha(ps_spv.read_bytes()), gs_spv=sha(gs_spv.read_bytes()))
    control['dxbc_reproduces_pin'] = control['ps_dxbc'] == ps['dxbc'] and control['gs_dxbc'] == gs['dxbc']
    old = {}
    for stage, spv in (('ps', ps_spv), ('gs', gs_spv)):
        existing = SPV_BASE / (stage + '.spv')
        if existing.exists():
            old[stage] = sha(existing.read_bytes()) == sha(spv.read_bytes())
    control['spv_equals_translation_linked'] = old
    base_dx = dx_reflect(ref, 'ps')
    gs_dx = dx_reflect(ref, 'gs')
    dx_inputs = [MEMBER[(r[0] if r[0] != 'SV_Position' else '') + r[1]] for r in base_dx['inputs']
                 if r[0] in ('TEXCOORD', 'POSITION', 'TANGENT', 'BINORMAL', 'NORMAL')]
    vk_inputs = [MEMBER[i['name'].split('.')[-1]] for i in ps_vk['inputs']]
    print('reference PS inputs  dxbc:', dx_inputs, ' spirv:', vk_inputs)
    print('control:', json.dumps(control))
    if old != {'ps': True, 'gs': True}:
        raise SystemExit('baseline SPIR-V differs from linked translation')
    if not control['dxbc_reproduces_pin']:
        raise SystemExit('baseline FXC rebuild does not match linked_proof.json')

    manifest = dict(control=control, flags=dict(fxc='/Zpr /E main /T ps_5_0 (flags 8)',
                    dxc='-T ps_6_0 -HV 2018 -Zpr -fvk-use-dx-layout -fvk-auto-shift-bindings'),
                    reference=dict(dxbc_inputs=base_dx['inputs'], dxbc_gs_outputs=gs_dx['outputs'],
                                   spirv_inputs=[(i['location'], i['name'], i['type']) for i in ps_vk['inputs']],
                                   spirv_gs_outputs=[(i['location'], i['name'], i['type']) for i in gs_vk['outputs']],
                                   spirv_bindings={g: [(r['name'], r['set'], r['binding']) for r in ps_vk.get(g, [])]
                                                   for g in ('ubos', 'separate_images', 'separate_samplers')}),
                    probes={})
    failed = False
    for name in names:
        anchor, ret, text = PROBES[name]
        folder = out / name
        folder.mkdir(parents=True, exist_ok=True)
        entry = dict(description=text, issues=[], notes={})
        sources = {}
        for api, inputs in (('fxc', dx_inputs), ('dxc', vk_inputs)):
            data = patch(raw, anchor, ret, sink(inputs, ps_vk))
            path = folder / (api + '.ps.hlsl')
            path.write_bytes(data)
            sources[api] = path
        dxbc = fxc(ps, sources['fxc'], folder, 'ps', base)
        spv, vk = dxc(ps, sources['dxc'], folder, 'ps', base)
        dx = dx_reflect(folder, 'ps')
        dx_compare(dx, base_dx, gs_dx, entry['issues'], entry['notes'])
        vk_compare(vk, ps_vk, gs_vk, entry['issues'], entry['notes'])
        for k, dropped in entry['notes'].items():
            if 'dropped' in k and dropped:
                entry['issues'].append(f'{k}: {dropped}')
        entry.update(ps_dxbc=sha(dxbc.read_bytes()), ps_spv=sha(spv.read_bytes()),
                     dxbc_inputs=[' '.join(r[:6]) for r in dx['inputs']],
                     spirv_inputs=[(i['location'], i['name'], i['type']) for i in vk['inputs']],
                     spirv_bindings={g: [(r['name'], r['set'], r['binding']) for r in vk.get(g, [])]
                                     for g in ('ubos', 'separate_images', 'separate_samplers')})
        (folder / 'interface.json').write_text(json.dumps(entry, indent=1), encoding='utf-8')
        manifest['probes'][name] = entry
        flag = 'OK ' if not entry['issues'] else 'BAD'
        failed |= bool(entry['issues'])
        print(flag, name, entry['notes'] if entry['notes'].get('dxbc_dropped_inputs') or
              entry['notes'].get('spirv_dropped_inputs') or entry['notes'].get('dxbc_dropped_bindings') or
              entry['notes'].get('spirv_dropped_bindings') else '', *entry['issues'])
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=1), encoding='utf-8')
    return 1 if failed else 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=OUT)
    parser.add_argument('--probe', action='append', help='only these probes (repeatable)')
    parser.add_argument('--list', action='store_true')
    sys.exit(main_(parser.parse_args()))

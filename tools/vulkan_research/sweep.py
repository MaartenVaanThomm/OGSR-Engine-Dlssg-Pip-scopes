"""Compile a fixed slice of R4. Use only on trusted shader sources in a fresh output directory."""
import argparse
import concurrent.futures
import json
from pathlib import Path
import subprocess

STAGES = ['vs', 'hs', 'ds', 'gs', 'ps']
DEFINES = ['SKIN_0=1', 'SM_5=1', 'GBUFFER_OPTIMIZATION=1', 'SMAP_size=2048']


def run(args):
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode(errors='replace').replace('\r\n', '\n')


def compile_one(job):
    source, mode, root, fxc, base = job
    stage = source.suffix[1:]
    label = '__'.join(source.relative_to(base).parts)
    defines = DEFINES + (['TESS_PN=1'] if stage in ('hs', 'ds') else [])
    out = root / mode / (label + ('.cso' if mode == 'fxc' else '.spv'))
    if mode == 'fxc':
        args = [fxc, '/nologo', '/T', stage + '_5_0', '/E', 'main', '/Zpr', '/Fo', out]
        args += ['/D' + x for x in defines]
    else:
        args = ['dxc', '-spirv', '-fspv-target-env=vulkan1.2', '-T', stage + '_6_0',
                '-HV', mode, '-E', 'main', '-Zpr', '-Fo', out, '-fvk-use-dx-layout',
                '-fvk-auto-shift-bindings']
        for index, kind in enumerate('btsu'):
            args += ['-fvk-' + kind + '-shift', str(256 * STAGES.index(stage) + 64 * index), '0']
        args += ['-D' + x for x in defines]
    inc = '/I' if mode == 'fxc' else '-I'
    rc, log = run([*args, inc, base, inc, base.parent, source])
    status = 'compile' if rc else 'ok'
    if not rc and mode != 'fxc':
        rc, detail = run(['spirv-val', '--target-env', 'vulkan1.2', '--scalar-block-layout', out])
        log += detail
        if rc:
            status = 'validation'
        elif mode == '2018':
            rc, detail = run(['spirv-cross', out, '--reflect'])
            if rc:
                raise RuntimeError(detail)
            out.with_suffix('.json').write_text(detail, encoding='utf-8')
            rc, detail = run(['spirv-val', '--target-env', 'vulkan1.2', out])
            if rc:
                status = 'scalar-only'
                log += detail
    out.with_suffix('.log').write_text(log, encoding='utf-8')
    return mode, label, status


def audit(folder):
    modules = {p.stem: json.loads(p.read_text(encoding='utf-8')) for p in folder.glob('*.json')}
    for index, key in enumerate(('ubos', 'separate_images', 'separate_samplers')):
        peak_count = peak_slot = 0
        for name, module in modules.items():
            first = STAGES.index(name.split('.')[-1]) * 256 + index * 64
            items = module.get(key, [])
            slots = [item['binding'] - first for item in items]
            if (any(item['set'] != 0 or 'array' in item for item in items)
                    or len(slots) != len(set(slots)) or any(s < 0 or s >= 64 for s in slots)):
                raise ValueError(f'Check descriptor policy for {name} {key}')
            peak_count = max(peak_count, len(items))
            peak_slot = max([peak_slot] + slots)
        print(key, 'peak count', peak_count, 'peak relative slot', peak_slot)
    for name, module in sorted(modules.items()):
        if not name.startswith('3dss_'):
            continue
        for block in module.get('ubos', []):
            for member in module['types'][block['type']]['members']:
                if member['name'] == 's3ds_pip_params':
                    print(name, 's3ds_pip_params binding', block['binding'], 'offset', member['offset'])
    # Compare named user varyings only. Ignore the GS input's outer primitive array.
    for chain in [
        ['3dss_base.vs', '3dss_base.gs', '3dss_base.ps'],
        ['3dss_base.vs', '3dss_base.gs', '3dss_zwrite.ps'],
        ['3dss_reticle.vs', '3dss_reticle.gs', '3dss_reticle.ps'],
        ['3dss_reticle.vs', '3dss_reticle.gs', '3dss_reticle_pso.ps'],
        ['3dss_reticle.vs', '3dss_reticle_susat.gs', '3dss_reticle_susat.ps'],
        ['model_def_lplanes.vs', '3dss_lplanes.ps'],
    ]:
        if not all(name in modules for name in chain):
            print('Missing stage', chain)
            continue
        for a, b in zip(chain, chain[1:]):
            outputs = {v['location']: v for v in modules[a].get('outputs', [])}
            for v in modules[b].get('inputs', []):
                out = outputs.get(v['location'])
                if (not out or out['type'] != v['type']
                        or out['name'].removeprefix('out.var.') != v['name'].removeprefix('in.var.')):
                    print('Check interface', a, b, out, v)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--r4', action='store_true', help='include common R4 feature macros')
    parser.add_argument('--fxc', default='fxc')
    opts = parser.parse_args()
    if opts.r4:
        DEFINES.extend(x + '=1' for x in ('FP16_FILTER', 'FP16_BLEND', 'USE_HWSMAP', 'USE_HWSMAP_PCF',
                                          'USE_BRANCHING', 'USE_VTF', 'USE_SOFT_WATER', 'USE_SOFT_PARTICLES'))
    files = sorted(p for p in opts.source.rglob('*') if p.suffix[1:] in STAGES)
    if not files:
        parser.error('expected the r3 shader directory')
    results = {}
    jobs = []
    for mode in ['fxc', '2021', '2018']:
        (opts.output / mode).mkdir(parents=True)
        results[mode] = {}
        jobs.extend((p, mode, opts.output, opts.fxc, opts.source) for p in files)
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        for mode, name, status in pool.map(compile_one, jobs):
            results[mode][name] = status
    (opts.output / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
    for stage in STAGES + ['all']:
        names = ['__'.join(p.relative_to(opts.source).parts) for p in files if stage == 'all' or p.suffix == '.' + stage]
        passed = [{n for n in names if group[n] in ('ok', 'scalar-only')} for group in results.values()]
        a, b, c = passed
        print(stage, 'total', len(names), 'fxc', len(a), '2021', len(b), '2018', len(c),
              'fxc+2018', len(a & c), 'fxc only vs 2018', sorted(a - c))
    print('scalar-only', [k for k, v in results['2018'].items() if v == 'scalar-only'])
    audit(opts.output / '2018')


if __name__ == '__main__':
    main()

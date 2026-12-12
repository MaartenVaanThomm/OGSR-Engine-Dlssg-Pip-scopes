"""Run the standalone renderer correctness replays serially."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
FIXTURE = ROOT / 'tools/renderer_research/fixture/example.fixture'


def sha256(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def validate(backend, mode, repeat, stdout, stderr, exit_code):
    errors = []
    adapter = None
    debug = False
    if exit_code != 0:
        errors.append('nonzero exit or timeout')
    if backend == 'reference11':
        headers = re.findall(r'^Adapter: D3D11 WARP; debug layer: enabled\r?$', stdout, re.M)
        if len(headers) == 1:
            adapter, debug = 'D3D11 WARP', True
        success = f'Validation passed for {repeat} repetitions'
        expected = [f'frame {frame} pass {p} skip 2: unsupported_material'
                    for _ in range(repeat) for frame in range(2) for p in range(3)]
    else:
        headers = re.findall(r'^Adapter: (.+) \((WARP|hardware)\); debug layer enabled; repeats: (\d+)\r?$', stdout, re.M)
        if len(headers) == 1:
            adapter, actual_mode, count = headers[0]
            debug = True
            if actual_mode != mode or int(count) != repeat:
                errors.append('adapter mode or repeat mismatch')
        success = f'PASS: {repeat} repetitions, 2 frames each; full pass readbacks compared'
        expected = [f'frame {frame} pass {p} skip draw 2: unsupported_material'
                    for frame in range(2) for p in range(3)]
    if adapter is None:
        errors.append('missing or ambiguous adapter/debug header')
    lines = stdout.splitlines()
    if len(headers) != 1 or lines != ['Adapter: D3D11 WARP; debug layer: enabled' if backend == 'reference11' else
                                     f'Adapter: {adapter} ({mode}); debug layer enabled; repeats: {repeat}',
                                     *expected, success]:
        errors.append('ordered transcript mismatch')
    # The replay prefixes identify warnings even when their descriptions contain
    # words such as "error" or "failed". Unknown diagnostics fail closed.
    warning = (r'D3D11 debug warning: .+' if backend == 'reference11'
               else r'D3D12 severity 2: .+')
    if any(not re.fullmatch(warning, line) for line in stderr.splitlines()):
        errors.append('failure diagnostic')
    return adapter, debug, errors


def run(build, output, repeat, hardware=False, timeout=300):
    # Refuse reuse, including an empty pre-existing directory.
    output.mkdir(parents=True, exist_ok=False)
    manifest = {'version': 1, 'result': 'failed', 'revision': None,
                'dirty': None, 'fixture': {'path': str(FIXTURE), 'sha256': None},
                'runs': [], 'errors': []}
    try:
        def git(*args):
            return subprocess.run(['git', '-C', str(ROOT), *args], check=True,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout.decode('utf-8', 'replace').strip()
        manifest['revision'] = git('rev-parse', 'HEAD')
        manifest['dirty'] = bool(git('status', '--porcelain', '--untracked-files=all'))
        manifest['fixture']['sha256'] = sha256(FIXTURE)
        specs = [('reference11', 'WARP'), ('native12', 'WARP')]
        if hardware:
            specs.append(('native12', 'hardware'))
        for backend, mode in specs:
            exe = build / backend / 'Release' / f'{backend}_replay.exe'
            name = f'{backend}_{mode.lower()}'
            command = [str(exe), '--fixture', str(FIXTURE), '--' + mode.lower(), '--repeat', str(repeat)]
            item = {'backend': backend, 'mode': mode, 'command': command,
                    'executable': {'path': str(exe), 'sha256': None}, 'adapter': None,
                    'debug_enabled': False, 'repeats': repeat, 'exit_code': None,
                    'stdout': name + '.stdout.log', 'stderr': name + '.stderr.log',
                    'result': 'failed', 'errors': []}
            manifest['runs'].append(item)
            out, err = b'', b''
            try:
                item['executable']['sha256'] = sha256(exe)
                completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
                out, err, item['exit_code'] = completed.stdout, completed.stderr, completed.returncode
            except subprocess.TimeoutExpired as e:
                out, err = e.stdout or b'', e.stderr or b''
                item['errors'].append('timeout')
            except OSError as e:
                item['errors'].append(str(e))
            for filename, data in ((item['stdout'], out), (item['stderr'], err)):
                with (output / filename).open('xb') as log:
                    log.write(data)
            adapter, debug, errors = validate(backend, mode, repeat, out.decode('utf-8', 'replace'),
                                               err.decode('utf-8', 'replace'), item['exit_code'])
            item.update(adapter=adapter, debug_enabled=debug)
            item['errors'].extend(errors)
            if not item['errors']:
                item['result'] = 'passed'
        if all(item['result'] == 'passed' for item in manifest['runs']):
            manifest['result'] = 'passed'
    except (OSError, subprocess.SubprocessError) as e:
        manifest['errors'].append(str(e))
    finally:
        with (output / 'manifest.json').open('x', encoding='utf-8', newline='\n') as f:
            json.dump(manifest, f, indent=2)
            f.write('\n')
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--repeat', type=int, default=32)
    parser.add_argument('--hardware', action='store_true')
    parser.add_argument('--timeout', type=int, default=300, help='seconds per replay')
    args = parser.parse_args(argv)
    if not 1 <= args.repeat <= 10000 or args.timeout < 1:
        parser.error('repeat must be 1..10000 and timeout must be positive')
    try:
        result = run(args.build.resolve(), args.output.resolve(), args.repeat, args.hardware, args.timeout)
    except OSError as e:
        print(f'Cannot create or write output: {e}', file=sys.stderr)
        return 1
    print(f"{result['result']}: {args.output / 'manifest.json'}")
    return 0 if result['result'] == 'passed' else 1


if __name__ == '__main__':
    sys.exit(main())

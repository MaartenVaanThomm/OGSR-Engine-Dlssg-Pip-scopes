import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import run


def output(backend, mode='WARP', repeat=2):
    if backend == 'reference11':
        header = 'Adapter: D3D11 WARP; debug layer: enabled'
        skips = [f'frame {f} pass {p} skip 2: unsupported_material'
                 for _ in range(repeat) for f in range(2) for p in range(3)]
        end = f'Validation passed for {repeat} repetitions'
    else:
        header = f'Adapter: Example GPU ({mode}); debug layer enabled; repeats: {repeat}'
        skips = [f'frame {f} pass {p} skip draw 2: unsupported_material'
                 for f in range(2) for p in range(3)]
        end = f'PASS: {repeat} repetitions, 2 frames each; full pass readbacks compared'
    return '\n'.join([header, *skips, end]) + '\n'


class ValidationTests(unittest.TestCase):
    def test_raw_crlf_transcripts_keep_strict_order(self):
        for backend in ('reference11', 'native12'):
            raw = output(backend).replace('\n', '\r\n').encode('utf-8')
            transcript = raw.decode('utf-8')
            with self.subTest(backend=backend):
                self.assertEqual(run.validate(backend, 'WARP', 2, transcript, '', 0)[2], [])
                lines = transcript.splitlines()
                lines[1], lines[2] = lines[2], lines[1]
                self.assertIn('ordered transcript mismatch',
                              run.validate(backend, 'WARP', 2, '\r\n'.join(lines), '', 0)[2])

    def test_order_and_duplicate_transcripts(self):
        for backend in ('reference11', 'native12'):
            lines = output(backend).splitlines()
            reordered = lines.copy()
            reordered[1], reordered[2] = reordered[2], reordered[1]
            for transcript in ('\n'.join(reordered), '\n'.join(lines + lines),
                               '\n'.join(lines[1:] + lines[:1])):
                with self.subTest(backend=backend, transcript=transcript):
                    self.assertTrue(run.validate(backend, 'WARP', 2, transcript, '', 0)[2])
        lines = output('reference11').splitlines()
        lines[6], lines[7] = lines[7], lines[6]
        self.assertTrue(run.validate('reference11', 'WARP', 2, '\n'.join(lines), '', 0)[2])

    def test_debug_severities_and_warnings(self):
        for backend, diagnostic in [('native12', 'D3D12 severity 0: corruption'),
                                    ('native12', 'D3D12 severity 1: broken'),
                                    ('reference11', 'D3D11 debug error: broken')]:
            with self.subTest(diagnostic=diagnostic):
                self.assertTrue(run.validate(backend, 'WARP', 2, output(backend), diagnostic, 0)[2])
        for backend, warning in [('native12', 'D3D12 severity 2: error handling failed safely'),
                                 ('reference11', 'D3D11 debug warning: error handling failed safely')]:
            with self.subTest(warning=warning):
                self.assertEqual(run.validate(backend, 'WARP', 2, output(backend), warning, 0)[2], [])
                self.assertTrue(run.validate(backend, 'WARP', 2, output(backend), warning + '\nFAIL: broken', 0)[2])

    def test_valid_formats_and_hardware(self):
        for backend, mode in [('reference11', 'WARP'), ('native12', 'WARP'), ('native12', 'hardware')]:
            adapter, debug, errors = run.validate(backend, mode, 2, output(backend, mode), '', 0)
            self.assertTrue(adapter)
            self.assertTrue(debug)
            self.assertEqual(errors, [])

    def test_rejections(self):
        good = output('native12')
        cases = [(good, '', 1), (good.replace('(WARP)', '(hardware)'), '', 0),
                 (good.replace('debug layer enabled', 'debug disabled'), '', 0),
                 (good.replace('PASS:', 'MISSING:'), '', 0),
                 (good.replace('frame 0 pass 0 skip draw 2: unsupported_material\n', ''), '', 0),
                 (good, 'debug error: broken', 0), (good, '', None)]
        for stdout, stderr, code in cases:
            with self.subTest(stdout=stdout, stderr=stderr, code=code):
                self.assertTrue(run.validate('native12', 'WARP', 2, stdout, stderr, code)[2])
        self.assertTrue(run.validate('reference11', 'WARP', 2, output('reference11').replace('frame 0 pass 0 skip 2: unsupported_material\n', '', 1), '', 0)[2])


class RunTests(unittest.TestCase):
    def test_serial_manifest_and_missing_executable(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            build = root / 'build'
            for backend in ('reference11', 'native12'):
                exe = build / backend / 'Release' / f'{backend}_replay.exe'
                exe.parent.mkdir(parents=True)
                exe.write_bytes(backend.encode())
            calls = []
            real = subprocess.run

            def invoke(cmd, **kwargs):
                if cmd[0] == 'git':
                    return real(cmd, **kwargs)
                backend = Path(cmd[0]).stem.split('_')[0]
                mode = 'hardware' if '--hardware' in cmd else 'WARP'
                calls.append((backend, mode))
                return subprocess.CompletedProcess(cmd, 0, output(backend, mode).encode(), b'')

            with patch.object(run.subprocess, 'run', side_effect=invoke):
                result = run.run(build, root / 'result', 2, True)
            self.assertEqual(result['result'], 'passed')
            self.assertEqual(calls, [('reference11', 'WARP'), ('native12', 'WARP'), ('native12', 'hardware')])
            saved = json.loads((root / 'result/manifest.json').read_text())
            self.assertTrue(saved['revision'])
            self.assertEqual(len(saved['fixture']['sha256']), 64)
            self.assertTrue(all(x['executable']['sha256'] and x['debug_enabled'] for x in saved['runs']))
            with self.assertRaises(FileExistsError):
                run.run(build, root / 'result', 2)
            (build / 'native12/Release/native12_replay.exe').unlink()
            with patch.object(run.subprocess, 'run', side_effect=invoke):
                failed = run.run(build, root / 'missing', 2)
            self.assertEqual(failed['result'], 'failed')
            self.assertTrue(failed['runs'][1]['errors'])

    def test_timeout_preserves_partial_logs(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for backend in ('reference11', 'native12'):
                exe = root / 'build' / backend / 'Release' / f'{backend}_replay.exe'
                exe.parent.mkdir(parents=True)
                exe.write_bytes(b'exe')
            real = subprocess.run
            def invoke(cmd, **kwargs):
                if cmd[0] == 'git':
                    return real(cmd, **kwargs)
                raise subprocess.TimeoutExpired(cmd, 1, output=b'partial', stderr=b'error')
            with patch.object(run.subprocess, 'run', side_effect=invoke):
                result = run.run(root / 'build', root / 'out', 2, timeout=1)
            self.assertEqual(result['result'], 'failed')
            self.assertIn('timeout', result['runs'][0]['errors'])
            self.assertEqual((root / 'out/reference11_warp.stdout.log').read_bytes(), b'partial')


if __name__ == '__main__':
    unittest.main()

import hashlib
import json
from pathlib import Path
import tempfile
import unittest
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fixture_report
import scope_cases as cases
import scope_inventory as inventory


class Fixtures(unittest.TestCase):
    def setUp(self):
        self.pair = dict(host='wpn_ak74', scope='wpn_addon_scope_pso', runtime_host='replacement',
                         runtime_scope='wpn_addon_scope_pso', enabled_hint='true')
        self.data = dict(pairs=[self.pair], detachable=['wpn_addon_scope_pso', 'orphan'], inventory_sha256='abc')
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        script = cases.scenario(self.pair, 'calibration').encode()
        (self.folder/'scenario.imr').write_bytes(script)
        (self.folder/'game.log').write_text('scope_fixture: spawned wpn_ak74 2 wpn_addon_scope_pso 3\n'
                                            'scope_fixture: equipped replacement 4\n')
        self.meta = dict(scenario_sha256=hashlib.sha256(script).hexdigest(), exit_reason='done')
        self.expected = inventory.requested_fixture(self.folder, self.data, self.meta)
        self.m = dict(host_id='replacement', scope_id=self.pair['scope'], level='l01_escape', active_id='4',
                      god_mode='1', zoomed='1', zoom='1', weather='default_swtc_etalon', env_seconds='43200',
                      rain_density='0', pip='1', opt_mask='0000000', dynamic_zoom='1', pip_fov='42')
        self.m.update(zip(('actor_x','actor_y','actor_z','cam_yaw','cam_pitch'), map(str,cases.CALIBRATION)))
        self.b = dict(seg_name='still', snap_ok='1', pip='1', aimed='1', pip_ran='1', counted='1')

    def observe(self, m=None, b=None, count=100):
        motion, bench = [], []
        for i in range(451):
            motion.append(self.m | (m or {}) | dict(frame=str(i)))
            bench.append(self.b | (b or {}) | dict(replay_frame=str(i), last_sample=str(int(i==450)),
                play_frame=str(i), flash='0', counted=str(int(250 <= i < 250 + count)),
                marker={250:'seg:still', 350:'seg_end'}.get(i, '')))
        return inventory.observe(motion, bench, 'Off', self.data['pairs'], self.expected)

    def test_require_setup(self):
        self.assertEqual(self.observe()['aimed_passes'], 100)
        for key, value in dict(host_id='wpn_ak74', scope_id='fallback', active_id='2', god_mode='0', zoomed='0',
                               actor_x='0', cam_pitch='0', env_seconds='43201', weather='x', rain_density='nan',
                               pip='0').items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.observe({key:value})
        with self.assertRaises(ValueError):
            self.observe(count=99)

    def test_rain_control(self):
        self.expected.update(condition='rain', render='control')
        b = dict(aimed='0', pip_ran='0')
        m = dict(pip='0', rain_density='0.8')
        self.assertEqual(self.observe(m,b)['aimed_passes'], 0)
        with self.assertRaises(ValueError):
            self.observe(m | dict(rain_density='0'), b)
        with self.assertRaises(ValueError):
            self.observe(m, b | dict(pip_ran='1'))

    def test_source_evidence(self):
        (self.folder/'game.log').write_text('scope_fixture: spawned wrong 2 wpn_addon_scope_pso 3\n'
                                            'scope_fixture: equipped replacement 4\n')
        with self.assertRaises(ValueError):
            inventory.requested_fixture(self.folder, self.data, self.meta)

    def test_aliases_and_orphan(self):
        self.data['pairs'].append(self.pair | dict(host='replacement'))
        self.assertEqual(cases.representatives(self.data), [self.pair])
        cases.generate(self.data, self.folder/'cases', True)
        self.assertEqual(len(list((self.folder/'cases').glob('*.imr'))), len(cases.SCENES)+1)
        self.assertIn('orphan', (self.folder/'cases/plan.json').read_text())

    def test_self_replacement(self):
        self.pair.update(host='replacement', has_respawn=True)
        for name in ['game.log', 'scenario.imr']:
            path = self.folder/name
            path.write_bytes(path.read_bytes().replace(b'wpn_ak74', b'replacement'))
        self.meta['scenario_sha256'] = hashlib.sha256((self.folder/'scenario.imr').read_bytes()).hexdigest()
        self.assertTrue(inventory.requested_fixture(self.folder, self.data, self.meta)['respawned'])
        self.pair['has_respawn'] = False
        with self.assertRaises(ValueError):
            inventory.requested_fixture(self.folder, self.data, self.meta)

    def test_audit_missing_duplicate_and_drift(self):
        (self.folder/'plan.json').write_text(json.dumps(dict(cases=['x'], inventory_sha256='abc', unpaired=[])))
        def failure(*roots):
            return fixture_report.audit(self.folder, roots)['failures']['x']
        self.assertEqual(failure(self.folder), 'missing')
        run = self.folder/'x'
        run.mkdir()
        self.assertEqual(failure(self.folder, self.folder), 'ambiguous archives')
        (run/'meta.json').write_text(json.dumps(dict(exe_sha256='a', save_sha256='b', profile_sha256='c',
            optimization_mode='Off', install_warnings=[], exit_reason='done', timing_only=True)))
        (run/'scenario.imr').write_bytes(b'changed')
        (self.folder/'x.imr').write_bytes(b'original')
        self.assertEqual(failure(self.folder), 'Different scenario')
        (run/'scenario.imr').write_bytes(b'original')
        (run/'resolved.inventory').write_bytes(b'changed')
        self.assertEqual(failure(self.folder), 'Different inventory')


if __name__ == '__main__':
    unittest.main()

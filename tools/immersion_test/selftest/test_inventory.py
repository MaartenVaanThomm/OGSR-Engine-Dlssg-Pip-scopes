import csv
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_inventory as inventory


def section(name, status='', default='', others='', respawns='', cls='W_SCOPE'):
    return {'section': name, 'class': cls, 'scope_status': status, 'scope_name': default,
            'scope_names': others, 'respawns': respawns, '3dss_enabled': 'true',
            'scope_dynamic_zoom': 'true,4'}


ROWS = [section('base', '2', 'one', 'two,one,missing', 'two=variant', 'HOST'),
        section('variant', '2', 'two', cls='HOST'), section('builtin', '1', cls='HOST'),
        section('one'), section('two'), section('orphan')]


class InventoryTests(unittest.TestCase):
    def test_ga_class_and_hint(self):
        data = inventory.manifest([section('base', '2', 'one', cls='HOST') | {'3dss_enabled': ''},
                                   section('one', cls='WP_SCOPE'), section('unused', cls='WP_SCOPE')])
        self.assertEqual(data['detachable'], ['one', 'unused'])
        self.assertEqual(data['issues'], [['unreferenced', 'unused']])
        self.assertEqual(data['pairs'][0]['enabled_hint'], 'true')

    def test_still_window(self):
        m = self.m | dict(pip_fov='48')
        b = self.b | dict(seg_name='still')
        for motion, bench in [({'actor_x':'1.01'}, {}), ({'cam_pitch':'1'}, {}),
                              ({'pip_fov':'47'}, {}), ({}, {'pip':'0'}), ({}, {'aimed':'0'})]:
            with self.subTest(motion=motion, bench=bench), self.assertRaises(ValueError):
                inventory.observe([m, m | dict(frame='1') | motion], [b, b | dict(replay_frame='1') | bench],
                                  'Off', inventory.manifest(ROWS)['pairs'])

    def test_inventory(self):
        data = inventory.manifest(ROWS)
        self.assertEqual(len(data['pairs']), 5)
        self.assertEqual(data['detachable'], ['one', 'orphan', 'two'])
        self.assertIn(['duplicate_reference', 'base', 'one'], data['issues'])
        self.assertIn(['missing_section', 'base', 'missing'], data['issues'])
        self.assertIn(['unreferenced', 'orphan'], data['issues'])
        self.assertEqual(next(p for p in data['pairs'] if p['built_in'])['runtime_scope'], 'builtin')
        with self.assertRaises(ValueError):
            inventory.manifest(ROWS + ROWS)

    def test_unproven_alias(self):
        data = inventory.manifest([section('base', '2', 'one', 'two', cls='HOST'), *ROWS[-3:]])
        self.assertIn(['verify_identity', 'base', 'two', 'base', 'one'], data['issues'])

    def setUp(self):
        self.m = dict(frame='0', opt_mask='0000000', actor_x='1', actor_y='2', actor_z='3',
                      cam_yaw='0', cam_pitch='0', level='map', weather='dry', god_mode='0',
                      host_id='variant', scope_id='two', dynamic_zoom='1')
        self.b = dict(replay_frame='0', counted='1', aimed='1', pip='1', pip_ran='1', snap_ok='1')

    def test_invalid_state(self):
        for change in (dict(actor_x='nan'), dict(opt_mask='1111111'), dict(scope_id='one'), dict(level='')):
            with self.subTest(change=change), self.assertRaises(ValueError):
                inventory.observe([self.m | change], [self.b], 'Off', inventory.manifest(ROWS)['pairs'])
        with self.assertRaises(ValueError):
            inventory.observe([self.m], [self.b | dict(pip_ran='0')], 'Off', inventory.manifest(ROWS)['pairs'])

    def test_files_and_pair(self):
        with tempfile.TemporaryDirectory() as root:
            a, b = [Path(root)/side for side in 'AB']
            for folder in (a, b):
                folder.mkdir()
                (folder/'meta.json').write_text('{"optimization_mode":"Off"}')
                for file, rows in [('resolved.inventory', ROWS), ('x.csv', [self.m]), ('x.bench.csv', [self.b])]:
                    with (folder/file).open('w', newline='') as stream:
                        writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
                        writer.writeheader()
                        writer.writerows(rows)
                inventory.generate(folder)
            inventory.check_pair(a, b)
            path = b/'fixture.json'
            fixture = json.loads(path.read_text())
            self.assertEqual(fixture['possible_sources'], [['base','two'], ['variant','two']])
            path.write_text(json.dumps(fixture | dict(weather='rain')))
            with self.assertRaisesRegex(ValueError, 'weather'):
                inventory.check_pair(a, b)


if __name__ == '__main__':
    unittest.main()

import copy
import json
from pathlib import Path
import subprocess
import sys
import unittest

from analyze import analyze

HERE = Path(__file__).resolve().parent


def example():
    return json.loads((HERE / 'example.json').read_text(encoding='utf-8-sig'))


class OverlapTests(unittest.TestCase):
    def test_duplicates_fallbacks_and_unmatched(self):
        data = example()
        original = copy.deepcopy(data)
        result = analyze(data)
        counts = result['pairs'][0]
        self.assertEqual((counts['unique_object_intersection'], counts['exact_multiset_matches'],
                          counts['main_eligible_unmatched'], counts['pip_eligible_unmatched']), (1, 1, 1, 0))
        self.assertEqual(counts['fallback_counts'], {'main': {'unsupported': 1}, 'pip': {'unsupported': 1}})
        self.assertEqual(data, original)

    def test_pair_boundaries_and_sums(self):
        data = example()
        other = copy.deepcopy(data['pairs'][0])
        other['frame_id'] = 1
        other['main']['records'][0]['object_id'] = 99
        other['main']['records'][1]['object_id'] = 99
        data['pairs'].append(other)
        result = analyze(data)
        self.assertEqual(result['pairs'][1]['exact_multiset_matches'], 0)
        self.assertEqual(result['totals']['exact_multiset_matches'], 1)
        self.assertEqual(result['totals']['fallback_counts']['main'], {'unsupported': 2})

    def test_empty(self):
        self.assertEqual(analyze({'pairs': []})['totals']['exact_multiset_matches'], 0)
        data = example()
        data['pairs'][0]['main'].update(expected_submitted=0, records=[])
        self.assertEqual(analyze(data)['pairs'][0]['unique_object_intersection'], 0)

    def test_reject_bad_inputs(self):
        mutations = [
            lambda d: d.update(extra=1),
            lambda d: d.pop('pairs'),
            lambda d: d['pairs'][0].pop('pip'),
            lambda d: d['pairs'][0]['main'].pop('records'),
            lambda d: d['pairs'][0]['main'].update(expected_submitted=2),
            lambda d: d['pairs'][0]['pip'].update(expected_submitted=3),
            lambda d: d['pairs'][0].update(frame_id=True),
            lambda d: d['pairs'][0]['main']['records'][0].update(mesh_id=-1),
            lambda d: d['pairs'][0]['main']['records'][0].update(object_id=1.0),
            lambda d: d['pairs'][0]['main']['records'][0].update(material_id=False),
            lambda d: d['pairs'][0]['main']['records'][0].pop('fallback_reason'),
            lambda d: d['pairs'][0]['main']['records'][0].update(fallback_reason=' '),
            lambda d: d['pairs'][0]['main']['records'][0].update(extra=1),
            lambda d: d['pairs'][0].update(pass_family=''),
            lambda d: d['pairs'].append(copy.deepcopy(d['pairs'][0])),
            lambda d: d['pairs'][0]['pip'].update(view_id=d['pairs'][0]['main']['view_id']),
        ]
        for mutate in mutations:
            data = example()
            mutate(data)
            with self.subTest(mutation=mutate), self.assertRaises(ValueError):
                analyze(data)

    def test_reuse_across_pairs(self):
        data = example()
        second = copy.deepcopy(data['pairs'][0])
        second['pair_id'] = 1
        second['pip']['view_id'] = 2
        data['pairs'].append(second)
        with self.assertRaises(ValueError):
            analyze(data)
        second['pass_family'] = 'another'
        self.assertEqual(len(analyze(data)['pairs']), 2)

    def test_cli_and_duplicate_json_key(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'input.json'
            path.write_text('{"pairs": [], "pairs": []}', encoding='utf-8')
            result = subprocess.run([sys.executable, str(HERE / 'analyze.py'), str(path)],
                                    capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('duplicate JSON key', result.stderr)
        result = subprocess.run([sys.executable, str(HERE / 'analyze.py'), str(HERE / 'example.json')],
                                capture_output=True, text=True, check=True)
        self.assertEqual(json.loads(result.stdout)['totals']['exact_multiset_matches'], 1)


if __name__ == '__main__':
    unittest.main()

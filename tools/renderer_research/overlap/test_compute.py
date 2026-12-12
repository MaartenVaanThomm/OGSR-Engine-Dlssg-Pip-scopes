import copy
import unittest

import compute


class ComputeTest(unittest.TestCase):
    def setUp(self):
        self.data = compute.controls()
        # Hand labels for each six-plane sweep. The other camera is four
        # units away so none of these boxes intersects both frusta.
        self.lines = ['R5MASK 1 1 257']
        for i in range(60):
            bit = int(i % 5 in (1, 2, 4))
            self.lines.append(f'{9001-i} {bit if i<30 else 0} {bit if i>=30 else 0}')

        for i in range(60, 257):
            self.lines.append(f'{9001-i} {int(64 <= i < 128)} {int(128 <= i < 192 or i == 256)}')
        for group in range(5):
            for column, view in enumerate(compute.VIEWS, 1):
                ids = [s.split()[0] for s in self.lines[1+64*group:min(258, 65+64*group)]
                       if s.split()[column] == '1']
                self.lines.append(' '.join(['BIN', str(group), view, str(len(ids)), *ids]))

    def test_planes(self):
        result = compute.classify(self.data, None, '\n'.join(self.lines))
        for view in compute.VIEWS:
            self.assertEqual(result[view]['visible'], 82 + int(view == 'main'))

    def test_exchanged_cameras(self):
        with self.assertRaises(ValueError):
            compute.swapped('\n'.join(self.lines))
        lines = self.lines[:1]
        for line in self.lines[1:258]:
            leaf, pip, main = line.split()
            lines.append(f'{leaf} {main} {pip}')
        for i in range(258, len(self.lines), 2):
            lines.append(self.lines[i+1].replace('main', 'pip'))
            lines.append(self.lines[i].replace('pip', 'main'))
        compute.swapped('\n'.join(lines))
        with self.assertRaises(ValueError):
            compute.swapped('\n'.join(lines[:-1]))

    def test_mutations(self):
        for index, replacement in [(0, 'R5MASK 1 2 257'), (2, '9000 0 1'),
                                   (2, '9000 2 0'), (2, self.lines[1]), (2, '9000 1 0 0'),
                                   (-1, 'BIN 4 main 0'), (258, self.lines[259])]:
            lines = self.lines.copy()
            lines[index] = replacement
            with self.assertRaises(ValueError):
                compute.classify(self.data, None, '\n'.join(lines))
        for lines in (self.lines[:-1], self.lines + ['1 1 1']):
            with self.assertRaises(ValueError):
                compute.classify(self.data, None, '\n'.join(lines))

    def test_duplicate_slots_history_and_exception(self):
        draw = dict(snapshot=dict(object=9000), matrices=dict(Vold=[1]))
        slots = [draw, dict(fallback='tree'), copy.deepcopy(draw), dict(snapshot=dict(object=9001))]
        ref = {}
        for name in compute.VIEWS:
            self.data['views'][name]['scopes'] = [dict(scope=['opaque', name, 'static'], slots=slots)]
            visible = [int(s.split()[0]) for s in self.lines[1:258]
                       if s.split()[1 + compute.VIEWS.index(name)] == '1']
            submitted = [9000, 9001]
            ref[name] = dict(visible=visible, submitted=submitted,
                             extra=sorted(set(visible) - set(submitted)),
                             rejected_submissions=sorted(set(submitted) - set(visible)))
        result = compute.classify(self.data, ref, '\n'.join(self.lines))
        self.assertEqual(result['pip']['exceptions'], [['static', 3, 9001]])
        self.assertEqual(result['pip']['selected'], 2)
        self.assertEqual(result['main']['selected'], 0)
        self.assertEqual(result['main']['fallback'], 1)
        slots[2]['matrices']['Vold'] = [2]
        changed = compute.classify(self.data, ref, '\n'.join(self.lines))
        self.assertNotEqual(result['pip']['routes_sha256'], changed['pip']['routes_sha256'])
        ref['pip']['submitted'].pop()
        with self.assertRaises(ValueError):
            compute.classify(self.data, ref, '\n'.join(self.lines))

    def test_indirect(self):
        pix = [line.replace('BIN', 'PIX') for line in self.lines[-10:]]
        full = self.lines + pix
        compute.classify(self.data, None, compute.pixels('\n'.join(full), 257))
        for bad in [full[:-1], full + pix[:1], self.lines + pix[::-1],
                    full[:-1] + ['PIX 4 main 1 1']]:
            with self.assertRaises(ValueError):
                compute.pixels('\n'.join(bad), 257)

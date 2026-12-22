#!/usr/bin/env python3
"""vis_compare.py tests. SYNTHETIC lines.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.
"""

import unittest

import vis_compare


def log(play=100, static="5:aa", dynamic="2:bb", lights="3:cc", sun="1111", local=("local@1,2,3",), neg=0):
    p = "[22.12.26 01:00:00.000] [1] "
    out = [p + "R5VIS view play=%d frame=%d view=main static=%s dynamic=%s lights=%s particles=4 neg=%d"
           % (play, play + 7, static, dynamic, lights, neg),
           p + "R5VIS shadow play=%d view=main id=sun0 n=9 h=%s" % (play, sun),
           p + "R5VIS shadow play=%d view=main id=other n=1 h=9999" % play]
    out += [p + "R5VIS shadow play=%d view=main id=%s n=4 h=2222" % (play, name) for name in local]
    return "\n".join(out) + "\n"


def run(a, b, **kw):
    return vis_compare.compare(vis_compare.parse(a)[0], vis_compare.parse(b)[0], **kw)


class ItemsTest(unittest.TestCase):
    def lines(self, *names, counts="s=1:aa d=2:bb"):
        p = "[22.12.26 01:00:00.000] [1] "
        out = [p + "R5VIS view play=1 frame=8 view=main static=1:a dynamic=0:b lights=0:c particles=0 neg=0",
               p + "R5VIS shadow play=1 view=main id=sun0 n=3 h=ff " + counts]
        out += [p + "R5VIS item play=1 view=main graph=sun0 kind=dynamic id=%s obj=7 name=x y" % n for n in names]
        return "\n".join(out)

    def test_named_difference(self):
        report = vis_compare.compare_items(vis_compare.items(self.lines("aa", "bb", "bb")),
                                           vis_compare.items(self.lines("bb", "cc")))
        self.assertEqual(len(report), 1)
        self.assertEqual((report[0]["r4"], report[0]["hybrid"]), (3, 2))
        self.assertEqual([r.split()[1] for r in report[0]["r4_only"]], ["id=aa", "id=bb"])
        self.assertEqual([r.split()[1] for r in report[0]["hybrid_only"]], ["id=cc"])

    def test_static_dynamic_counts_reported(self):
        report = run(self.lines(), self.lines(counts="s=1:aa d=1:cc"))
        self.assertIn("d=2:bb", report["differences"][0]["r4"]["sun0"][0])

    def test_items_difference_or_absence_fails_the_run(self):
        import io
        import os
        import tempfile
        from contextlib import redirect_stdout
        folder = tempfile.mkdtemp()

        def verdict(a, b):
            paths = []
            for name, text in (("a.log", a), ("b.log", b)):
                paths.append(os.path.join(folder, name))
                with open(paths[-1], "w") as f:
                    f.write(text)
            with redirect_stdout(io.StringIO()):
                return vis_compare.main(["--r4", paths[0], "--hybrid", paths[1], "--items",
                                         os.path.join(folder, "items.json")])

        self.assertEqual(verdict(self.lines("aa"), self.lines("aa")), 0)
        # equal digest lines, different listed visuals
        self.assertEqual(verdict(self.lines("aa"), self.lines("bb")), 1)
        self.assertEqual(verdict(self.lines(), self.lines()), 1)


class CompareTest(unittest.TestCase):
    def test_equal(self):
        self.assertEqual(run(log(), log())["errors"], [])

    def test_each_field_difference_reported(self):
        for field, change in (("static", {"static": "4:ab"}), ("dynamic", {"dynamic": "2:bc"}),
                              ("lights", {"lights": "3:cd"}), ("sun", {"sun": "1112"})):
            report = run(log(), log(**change))
            self.assertEqual([d["field"] for d in report["differences"]], [field])
            self.assertTrue(report["errors"])

    def test_hybrid_may_shadow_more_local_lights_but_not_fewer(self):
        more = ("local@1,2,3", "local@4,5,6")
        self.assertEqual(run(log(), log(local=more))["errors"], [])
        self.assertTrue(run(log(local=more), log())["errors"])

    def test_particle_count_difference_fails(self):
        report = run(log(), log().replace("particles=4", "particles=5"))
        self.assertEqual([d["field"] for d in report["differences"]], ["particles"])

    def test_sun_order_across_cascades_ignored_within_cascade_kept(self):
        p = "[22.12.26 01:00:00.000] [1] R5VIS shadow play=100 view=main id=%s n=1 h=%s\n"
        head = log().splitlines(True)[0]  # the view line only
        first, second, third = p % ("sun0", "aa"), p % ("sun1", "bb"), p % ("sun1", "cc")
        self.assertEqual(run(head + first + second + third, head + second + third + first)["errors"], [])
        self.assertTrue(run(head + first + second + third, head + first + third + second)["errors"])

    def test_exact_keeps_local_order(self):
        ordered = ("local@1,2,3", "local@4,5,6")
        swapped = log(local=tuple(reversed(ordered)))
        self.assertEqual(run(log(local=ordered), swapped)["errors"], [])
        self.assertTrue(run(log(local=ordered), swapped, exact=True)["errors"])

    def test_same_renderer_needs_every_view_on_both_sides(self):
        two = log(play=1) + log(play=2)
        self.assertEqual(run(two, log(play=1))["errors"], [])
        self.assertTrue(run(two, log(play=1), same_renderer=True)["errors"])

    def test_known_gap_reported_apart_from_unexpected(self):
        report = run(log(), log(sun="1112", static="4:ab"))
        self.assertEqual(report["known_inherited"], {"sun": 1})
        self.assertEqual(report["unexpected"], {"static": 1})
        self.assertTrue(report["errors"])

    def test_exact_rejects_extra_local_graphs(self):
        more = ("local@1,2,3", "local@4,5,6")
        self.assertTrue(run(log(), log(local=more), exact=True)["errors"])
        self.assertEqual(run(log(), log(), exact=True)["errors"], [])

    def test_no_common_view_fails(self):
        self.assertTrue(run(log(play=1), log(play=2))["errors"])
        self.assertTrue(run("", "")["errors"])
        self.assertTrue(run(log(), log(), min_views=2)["errors"])

    def test_negative_run_is_flagged_and_differs(self):
        views, negative = vis_compare.parse(log(static="4:ff", neg=1))
        self.assertTrue(negative)
        self.assertTrue(vis_compare.compare(vis_compare.parse(log())[0], views)["errors"])


if __name__ == "__main__":
    unittest.main()

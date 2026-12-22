#!/usr/bin/env python3
"""caster_account.py, vis_repeat.py and the missing-view and dropped-caster
rejections of vis_compare.py. SYNTHETIC lines.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.
"""

import contextlib
import io
import os
import shutil
import tempfile
import unittest

import caster_account as ca
import vis_compare
import vis_repeat

P = "[22.12.26 01:00:00.000] [1] "
LOCAL = "local@1.00,2.00,3.00"


def walk(reached=1, w="1.0,2.0,3.0", extra=""):
    return " @ ctx=1 sector=2 reached=%d nfr=1 traversed=1 dist=5.00 W=%s%s" % (reached, w, extra)


def item(graph, obj, reached=1, w="1.0,2.0,3.0", extra="", play=1):
    return (P + "R5VIS item play=%d view=main graph=%s kind=dynamic id=%016x obj=%d name=n%d shader=s"
            % (play, graph, obj, obj, obj) + walk(reached, w, extra))


def reject(graph, obj, why, reached=1, play=1, w="1.0,2.0,3.0"):
    return (P + "R5VIS item play=%d view=main graph=%s kind=reject why=%s obj=%d name=n%d owner=o"
            % (play, graph, why, obj, obj) + walk(reached, w))


def shadow(label, objs, statics="0:aa", extra=(), face=None, play=1):
    out = [P + "R5VIS shadow play=%d view=main id=%s n=%d h=%x s=%s d=%d:%x"
           % (play, label, len(objs), sum(objs), statics, len(objs), sum(objs))]
    if face:
        out.append(P + "R5VIS face play=%d view=main id=%s seq=0 face=%s type=1 dir=0.00,0.00,1.00 ctx=1 "
                   "walk=1 start=2 query=3 sectors=4 sfresh=0" % (play, label, face))
    out += [item(label, o, play=play) if isinstance(o, int) else o for o in ()]
    out += [item(label, o, play=play) for o in objs]
    return out + list(extra)


def log(*graphs, play=1):
    out = [P + "R5VIS view play=%d frame=8 view=main static=0:aa dynamic=0:bb lights=0:cc particles=0 neg=0" % play]
    for g in graphs:
        out += g
    return "\n".join(out) + "\n"


def account(a, b):
    return ca.account(ca.parse(a), ca.parse(b))


class AccountTest(unittest.TestCase):
    def classes(self, a, b):
        rows, _, errors = account(a, b)
        self.assertEqual(errors, [])
        return [(r["side"], r["class"], r["obj"]) for r in rows]

    def run_main(self, a, b):
        root = tempfile.mkdtemp(prefix="caster-account-")
        self.addCleanup(shutil.rmtree, root)
        paths = []
        for name, text in (("a", a), ("b", b)):
            paths.append(os.path.join(root, name))
            with open(paths[-1], "w", encoding="utf-8") as f:
                f.write(text)
        with contextlib.redirect_stdout(io.StringIO()):
            return ca.main(["--a", paths[0], "--b", paths[1]])

    def test_equal(self):
        text = log(shadow("sun0", [5, 7]))
        self.assertEqual(self.run_main(text, text), 0)

    def test_dropped_caster_is_unexplained_and_fails(self):
        a, b = log(shadow("sun0", [5, 7])), log(shadow("sun0", [5]))
        self.assertEqual(self.classes(a, b), [("a_only", "no_record", "7")])
        self.assertEqual(self.run_main(a, b), 1)

    def test_dropped_caster_fails_vis_compare(self):
        a, b = log(shadow("sun0", [5, 7])), log(shadow("sun0", [5]))
        report = vis_compare.compare(vis_compare.parse(a)[0], vis_compare.parse(b)[0])
        self.assertIn("differences: sun=1", report["errors"])
        self.assertEqual(len(vis_compare.compare_items(vis_compare.items(a), vis_compare.items(b))), 1)

    def test_classes_follow_reached(self):
        for mine, theirs, name in ((0, 0, "unreached_both"), (0, 1, "lister_unreached"),
                                   (1, 0, "rejecter_unreached"), (1, 1, "reached_both")):
            a = log(shadow("sun0", [], extra=[item("sun0", 7, mine)]))
            b = log(shadow("sun0", [], extra=[reject("sun0", 7, "outside_frustum", theirs)]))
            # The d= count is written for the listed items.
            a = a.replace("d=0:0", "d=1:7")
            self.assertEqual(self.classes(a, b), [("a_only", name, "7")])

    def test_item_count_mismatch_is_invalid(self):
        a = log(shadow("sun0", [5]))
        b = "\n".join(l for l in a.splitlines() if "R5VIS item" not in l or "obj=5" not in l)
        rows, _, errors = account(a, b + "\n" + item("sun0", 5) + "\n" + item("sun0", 6))
        self.assertTrue(any("item lines for count" in e for e in errors))

    def test_missing_view_is_invalid_and_fails_vis_compare(self):
        a = log(shadow("sun0", [5])) + log(shadow("sun0", [5], play=2), play=2)
        b = log(shadow("sun0", [5]))
        self.assertEqual(self.run_main(a, b), 2)
        r4, hybrid = vis_compare.parse(a)[0], vis_compare.parse(b)[0]
        errors = vis_compare.compare(r4, hybrid, expect_views=1)["errors"]
        self.assertEqual(errors, ["1 views present on one side only"])
        errors = vis_compare.compare(hybrid, hybrid, expect_views=2)["errors"]
        self.assertEqual(errors, ["1 common views, expected 2"])

    def test_missing_r4_local_graph_fails(self):
        a, b = log(shadow(LOCAL, [5], "0:a"), shadow(LOCAL, [6], "0:b")), log(shadow(LOCAL, [5], "0:a"))
        self.assertEqual(self.classes(a, b), [("a_only", "unpaired_graph", "6")])
        self.assertEqual(self.run_main(a, b), 1)

    def test_faces_pair_by_id_not_order(self):
        one, two = "00000000000000a1", "00000000000000a2"
        a = log(shadow(LOCAL, [5], face=one), shadow(LOCAL, [6], face=two))
        b = log(shadow(LOCAL, [6], face=two), shadow(LOCAL, [5], face=one))
        self.assertEqual(self.classes(a, b), [])
        swapped = log(shadow(LOCAL, [6], face=one), shadow(LOCAL, [5], face=two))
        self.assertEqual(len(self.classes(a, swapped)), 4)

    def test_omit_is_named_and_still_fails(self):
        omit = P + ("R5VIS omit play=1 view=main graph=sun0 face=- id=%016x obj=7 skipped=1 why=omitted" % 7)
        a, b = log(shadow("sun0", [5, 7])), log(shadow("sun0", [5], extra=[omit]))
        self.assertEqual(self.classes(a, b), [("a_only", "omitted_omitted", "7")])
        self.assertEqual(self.run_main(a, b), 1)

    def test_new_suffix_and_no_visual(self):
        a = log(shadow("sun0", [], extra=[item("sun0", 7, extra=" walk=3 cur=1 face=-")])).replace("d=0:0", "d=1:7")
        b = log(shadow("sun0", [], extra=[reject("sun0", 7, "no_visual")]))
        rows, notes, errors = account(a, b)
        self.assertEqual([(r["class"], r["walk"]["cur"]) for r in rows], [("no_visual", "1")])
        self.assertEqual(ca.summarize(rows, notes)["cur_as_written"], {"a_only no_visual cur=1": 1})
        self.assertEqual(len(vis_compare.items(a)[(1, "main", "sun0")]), 1)
        self.assertNotIn("cur=", next(iter(vis_compare.items(a)[(1, "main", "sun0")])))

    def test_walk_order(self):
        text = log(shadow("sun0", [], extra=[item("sun0", 7, w="1.0,0.0,0.0"), item("sun0", 8)]),
                   shadow("sun1", [], extra=[item("sun1", 7, w="2.0,0.0,0.0"), item("sun1", 8)]))
        found = ca.walk_order(ca.parse(text))
        self.assertEqual([(f["obj"], f["seen"]) for f in found],
                         [("7", {"1.0,0.0,0.0": ["sun0"], "2.0,0.0,0.0": ["sun1"]})])


class RepeatTest(unittest.TestCase):
    def test_classes(self):
        def view(dynamic, particles):
            text = P + ("R5VIS view play=1 frame=8 view=main static=0:aa dynamic=%s lights=0:cc particles=%d neg=0"
                        % (dynamic, particles))
            return vis_compare.parse(text)[0]
        rows, errors = vis_repeat.classify([view("3:a", 69), view("3:a", 71)], [view("5:b", 71), view("5:b", 71)])
        self.assertEqual(errors, [])
        self.assertEqual({r["field"]: r["class"] for r in rows},
                         {"dynamic": "renderer_split", "particles": "r4_varies"})

    def test_missing_view_is_an_error(self):
        one = vis_compare.parse(log())[0]
        rows, errors = vis_repeat.classify([one, {}], [one, one])
        self.assertEqual(errors, ["log 1 lacks 1 views"])


if __name__ == "__main__":
    unittest.main()

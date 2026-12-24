#!/usr/bin/env python3
"""vis_r4_repeat.py tests: what the one exception covers and what it refuses.
SYNTHETIC run directories.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.
"""

import contextlib
import io
import json
import os
import shutil
import tempfile
import unittest

import vis_r4_repeat as vr

PLAYS = (0, 1, 2)
TAIL = "-r5_vis_ids 1 -immersion_replay b.imr -start server(all) client(localhost)"
R4_ARGS = "-ltx p.ltx -nodlssg -r4 -r4_attach_dump_frames 1 -r4_attach_dump_dir {d} " + TAIL
HY_ARGS = "-ltx p.ltx -nodlssg -r5_native -level_live -level_live_dir {d} " + TAIL
HASHES = {"xrEngine.exe": "aa", "b.imr": "bb", "p.ltx": "cc", "all.sav": "dd", "vis_prefetch.ltx": "ee"}


class Run:
    """The content of one synthetic run; tests change it before writing."""

    def __init__(self, renderer):
        self.renderer, self.args = renderer, R4_ARGS if renderer == "r4" else HY_ARGS
        self.hashes, self.exit, self.route = dict(HASHES), "0", "play_frame\n-1\n0\n1\n2\n"
        self.fields = {p: {"static": "1:aa", "dynamic": "3:d3", "lights": "1:11", "particles": "69"} for p in PLAYS}
        self.sun = {p: "0:s0" for p in PLAYS}
        self.local = {p: ["0:l0"] for p in PLAYS}
        self.drop, self.extra = (), []

    def log(self, args, pid):
        p = "[22.12.26 01:00:00.000] [%d] " % pid
        out = [p + 'CommandLine: ["D:\\x\\xrEngine.exe" %s]' % args]
        if self.renderer == "hybrid":
            mode = getattr(self, "mode", "hybrid")
            out.append(p + "R5NATIVE active=renderer_r5_native api=d3d12 mode=%s" % mode)
        sfresh = 1 if "-r5_sfresh" in args else 0
        for play in PLAYS:
            f = self.fields[play]
            out.append(p + "R5VIS view play=%d frame=%d view=main static=%s dynamic=%s lights=%s particles=%s neg=0"
                       % (play, play + 7, f["static"], f["dynamic"], f["lights"], f["particles"]))
            if play == 1:
                for kind, text in (("static", f["static"]), ("dynamic", f["dynamic"])):
                    out += [p + "R5VIS item play=1 view=main graph=view kind=%s id=%d obj=%d" % (kind, i, i)
                            for i in range(int(text.split(":")[0]))]
            graphs = [("sun0", self.sun[play])] + [("local@1.00,2.00,3.00", v) for v in self.local[play]]
            for seq, (label, value) in enumerate(graphs):
                n, digest = value.split(":")
                out.append(p + "R5VIS shadow play=%d view=main id=%s n=%s h=%s s=0:a d=%s:%s"
                           % (play, label, n, digest.strip("sl") or "0", n, digest.strip("sl") or "0"))
                out.append(p + "R5VIS face play=%d view=main id=%s seq=%d face=- type=0 dir=0,0,0 ctx=0 walk=1 "
                           "start=0 query=0 sectors=0 sfresh=%d" % (play, label, seq, sfresh))
        return "\n".join(l for l in out + self.extra if not any(d in l for d in self.drop)) + "\n"


class RepeatTest(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp(prefix="vis-r4-repeat-")
        self.addCleanup(shutil.rmtree, self.root)
        self.a, self.b, self.h = Run("r4"), Run("r4"), Run("hybrid")
        self.count = 0

    def write(self, run):
        self.count += 1
        d = os.path.join(self.root, "r%d" % self.count)
        os.mkdir(d)
        args = run.args.format(d="D:\\m2r\\r%d\\a" % self.count)
        files = {"game.log": run.log(args, self.count), "args.txt": args + "\r\n", "exit.txt": run.exit + "\r\n",
                 "hashes.json": json.dumps([{"Path": "D:\\m\\" + k, "Hash": v} for k, v in run.hashes.items()]),
                 "x.route.csv": run.route}
        for name, text in files.items():
            if text is not None:
                with open(os.path.join(d, name), "w", encoding="utf-8", newline="") as f:
                    f.write(text)
        return d

    def judge(self, *r4):
        dirs = [self.write(r) for r in r4 or (self.a, self.b)]
        return vr.evaluate(dirs, self.write(self.h), expect_views=3)

    def rejected(self, needle, *r4):
        report = self.judge(*r4)
        self.assertEqual(report["verdict"], "REJECTED", report)
        self.assertTrue(any(needle in r for r in report["rejected"]), report["rejected"])
        self.assertEqual(report["covered"], {})

    def different(self, field):
        report = self.judge()
        self.assertEqual((report["verdict"], report["rejected"]), ("DIFFERENT", []))
        self.assertIn(field, report["uncovered"])

    # native cutover (-r5_native_only)
    def native(self):
        self.h.args = HY_ARGS.replace("-r5_native", "-r5_native_only -r5_native")
        self.h.mode = "native"

    def test_native_only_run_is_accepted_with_the_same_rule(self):
        self.native()
        self.assertEqual(self.judge()["verdict"], "EQUAL")
        self.h.fields[2]["particles"] = "70"
        self.different("particles")

    def test_native_only_flag_must_match_the_log_mode(self):
        self.native()
        self.h.mode = "hybrid"
        self.rejected("R5NATIVE mode disagree")

    def test_native_log_needs_the_flag(self):
        self.h.mode = "native"
        self.rejected("R5NATIVE mode disagree")

    def test_native_only_flag_on_r4_is_refused(self):
        self.a.args = self.b.args = R4_ARGS.replace("-r4 ", "-r4 -r5_native_only ")
        self.rejected("is not an R4 run")

    def test_native_only_does_not_admit_other_flags(self):
        self.native()
        self.h.args = self.h.args.replace("-nodlssg", "-nodlssg -r5_somethingelse")
        self.rejected("other shared flags")

    # accepted
    def test_equal_and_capture_directory_may_differ(self):
        self.assertEqual(self.judge()["verdict"], "EQUAL")

    def test_dynamic_observed_in_r4_is_covered_and_named(self):
        self.b.fields[1]["dynamic"] = "5:d5"
        self.h.fields[1]["dynamic"] = "5:d5"
        # the item rows follow the count, so they stay consistent
        report = self.judge()
        self.assertEqual((report["verdict"], report["covered"]), ("EQUAL_WITH_R4_REPEAT", {"dynamic": 1}))
        row = report["rows"][0]
        self.assertEqual([os.path.basename(p) for p in row["covered_by"]], ["r2"])
        self.assertEqual([os.path.basename(p) for p in row["differs_from"]], ["r1"])
        self.assertEqual(sorted(v[0] for v in row["r4"].values()), ["3:d3", "5:d5"])

    def test_particles_observed_in_r4_is_covered(self):
        self.a.fields[2]["particles"] = "71"
        self.h.fields[2]["particles"] = "71"
        self.assertEqual(self.judge()["covered"], {"particles": 1})

    # refused differences
    def test_outlier(self):
        self.b.fields[1]["dynamic"] = "5:d5"
        self.h.fields[1]["dynamic"] = "4:d4"
        self.different("dynamic")

    def test_no_r4_variation(self):
        self.h.fields[2]["particles"] = "70"
        self.different("particles")

    def test_count_and_digest_are_one_value(self):
        self.b.fields[1]["dynamic"] = "5:d5"
        self.h.fields[1]["dynamic"] = "5:d3"
        self.different("dynamic")

    def test_value_observed_at_another_view(self):
        self.b.fields[0]["particles"] = "71"
        self.h.fields[2]["particles"] = "71"
        self.different("particles")

    def test_static_light_and_caster_stay_exact_even_if_r4_varies(self):
        for field in ("static", "lights", "sun", "local"):
            with self.subTest(field=field):
                self.a, self.b, self.h = Run("r4"), Run("r4"), Run("hybrid")
                if field in ("static", "lights"):
                    self.b.fields[2][field] = self.h.fields[2][field] = "1:ff"
                elif field == "sun":
                    self.b.sun[2] = self.h.sun[2] = "0:s9"
                else:
                    self.b.local[2] = self.h.local[2] = ["0:l9"]
                self.different(field)

    # refused inputs
    def test_one_r4_run(self):
        self.rejected("at least two", self.a)

    def test_same_directory_twice(self):
        d, h = self.write(self.a), self.write(self.h)
        report = vr.evaluate([d, d], h, expect_views=3)
        self.assertTrue(any("not distinct" in r for r in report["rejected"]))

    def test_copied_run(self):
        d = self.write(self.a)
        copy = d + "-copy"
        shutil.copytree(d, copy)
        report = vr.evaluate([d, copy], self.write(self.h), expect_views=3)
        self.assertTrue(any("not distinct" in r for r in report["rejected"]))

    def test_missing_inputs(self):
        for name in ("args.txt", "hashes.json", "exit.txt", "game.log"):
            with self.subTest(name=name):
                dirs = [self.write(self.a), self.write(self.b)]
                os.remove(os.path.join(dirs[1], name))
                with self.assertRaises(vr.Rejected):
                    vr.evaluate(dirs, self.write(self.h), expect_views=3)
        dirs = [self.write(self.a), self.write(self.b)]
        os.remove(os.path.join(dirs[1], "x.route.csv"))
        report = vr.evaluate(dirs, self.write(self.h), expect_views=3)
        self.assertEqual(report["verdict"], "REJECTED")

    def test_main_returns_2_for_a_missing_directory(self):
        with contextlib.redirect_stdout(io.StringIO()):
            code = vr.main(["--r4", self.write(self.a), os.path.join(self.root, "none"),
                            "--hybrid", self.write(self.h), "--expect-views", "3"])
        self.assertEqual(code, 2)

    def test_failed_exit(self):
        self.h.exit = "-1"
        self.rejected("exit.txt")

    def test_other_build(self):
        self.h.hashes["xrEngine.exe"] = "ff"
        self.rejected("other build or inputs")

    def test_other_profile(self):
        self.b.hashes["p.ltx"] = "ff"
        self.rejected("p.ltx")

    def test_other_route(self):
        self.b.route = "play_frame\n0\n1\n2\n"
        self.rejected("route SHA-256")

    def test_other_capture_frames(self):
        self.b.args = R4_ARGS.replace("dump_frames 1", "dump_frames 2")
        self.rejected("other flags")

    def test_other_shared_flag(self):
        self.h.args = HY_ARGS.replace("-nodlssg ", "")
        self.rejected("other shared flags")

    def test_args_not_of_this_log(self):
        d = self.write(self.b)
        with open(os.path.join(d, "args.txt"), "w", encoding="utf-8") as f:
            f.write("-ltx p.ltx -r4")
        report = vr.evaluate([self.write(self.a), d], self.write(self.h), expect_views=3)
        self.assertTrue(any("CommandLine" in r for r in report["rejected"]))

    def test_sfresh_is_never_pooled_with_normal(self):
        self.h.args = HY_ARGS + " -r5_sfresh"
        self.rejected("never pooled")

    def test_all_sfresh_is_accepted(self):
        for run in (self.a, self.b, self.h):
            run.args += " -r5_sfresh"
        report = self.judge()
        self.assertEqual((report["verdict"], report["sfresh"]), ("EQUAL", True))

    def test_negative_controls(self):
        self.h.args = HY_ARGS + " -r5_somit sun1:1a"
        self.rejected("negative control")
        self.h = Run("hybrid")
        self.h.extra = ["x R5VIS omit play=0 view=main graph=sun0 face=- id=1a obj=1 skipped=1 why=omitted"]
        self.rejected("negative control")

    def test_missing_view(self):
        self.h.drop = ("R5VIS view play=2 ", "play=2 view=main id=")
        self.rejected("main views")

    def test_every_run_short_of_a_view(self):
        for run in (self.a, self.b, self.h):
            run.drop = ("play=2 ",)
        self.rejected("expected 3")

    def test_duplicate_view(self):
        self.b.extra = ["[x] [2] R5VIS view play=0 frame=7 view=main static=1:aa dynamic=3:d3 lights=1:11 "
                        "particles=69 neg=0"]
        self.rejected("more than one view row")

    def test_missing_shadow_or_face_row(self):
        for needle in ("R5VIS shadow play=0 view=main id=sun0", "R5VIS face play=0 view=main id=sun0"):
            with self.subTest(needle=needle):
                self.h = Run("hybrid")
                self.h.drop = (needle,)
                self.rejected("face rows are missing")

    def test_truncated_row(self):
        self.h.extra = ["x R5VIS view play=0 frame=7 view=main static=1:aa"]
        self.rejected("do not parse")

    def test_missing_item_row(self):
        self.h.drop = ("kind=dynamic id=2 ",)
        self.rejected("item rows for count")


if __name__ == "__main__":
    unittest.main()

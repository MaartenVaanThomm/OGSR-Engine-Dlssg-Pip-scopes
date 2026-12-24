#!/usr/bin/env python3
"""Tests for level_life.py. Author: Mistral Large 4; Muse Ember 1.0 (T3 Code)

OGSR-only profiles by GPT-6.3 Astra (Codex).

Synthetic logs shaped like the real engine emitters (timestamp prefix,
LEVELCAT/LEVELTEX cycle markers, LEVELLIFE life rows, R5RESIZE, R5AA,
R5NATIVE end). Run:
py -3 -m unittest discover -s tools/renderer_research/level_life -p "test_*.py"
"""

from __future__ import annotations

import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

import level_life


def log(*messages: str) -> list[str]:
    return [f"[13.12.26 20:17:43.010] [5088] {m}" for m in messages]


def life(kind: str, gen: int, *, fence: int, completed: int | None = None,
         arena: tuple[int, int] = (0, 0), stale: int | None = None,
         cordon: bool = True, targets: int = 0) -> str:
    if stale is None:
        stale = 0 if gen <= 1 else 1
    if completed is None:
        completed = fence
    if kind in ("load", "resize") and cordon and gen != 0:
        buffers, geo, textures, tex, heaps = 50, 88171692, 403, 244023348, 2
    else:
        buffers = geo = textures = tex = heaps = 0
    return (
        f"LEVELLIFE {kind} gen={gen} buffers={buffers} geoBytes={geo} "
        f"textures={textures} texBytes={tex} heaps={heaps} targets={targets} "
        f"fence={fence} completed={completed} arenaBytes={arena[0]} "
        f"arenaDesc={arena[1]} stale={stale}"
    )


def cycle(gen: int, fence: int, resizes=(), arena=(4096, 64)) -> list[str]:
    """One full valid cycle. fence is the load fence; each resize/unload
    strictly increases it. Returns (lines, next_fence)."""
    lines = [
        f"LEVELCAT begin native=1",
        f"LEVELCAT ready shaders=549 visuals=16513",
        f"LEVELTEX begin native=1 shaders=549 textures=403 aniso=16 bias=-0.5",
        f"LEVELTEX ready 403 3782 244023348",
        life("load", gen, fence=fence),
    ]
    cur = fence
    for w, h in resizes:
        cur += 1
        lines.append(life("resize", gen, fence=cur))
        lines.append(f"R5RESIZE {w} {h}")
        lines.append(f"LEVELIVE view 10 4294967295 main 15 {gen} 2560 1440 600 "
                     f"abf235dd817e24bf 3f4cf69d 00000000 be9e485b be9e3778 "
                     f"00000000 3fbf90c5 00000000 00000000 3e853177 00000000 "
                     f"3f73926d 3f737871 431cbb86 41b6e7d6 42b94cc7 42b99f69")
    lines.append(f"LEVELIVE view 10 4294967295 main 15 {gen} 2560 1440 600 "
                 f"abf235dd817e24bf 3f4cf69d 00000000 be9e485b be9e3778 "
                 f"00000000 3fbf90c5 00000000 00000000 3e853177 00000000 "
                 f"3f73926d 3f737871 431cbb86 41b6e7d6 42b94cc7 42b99f69")
    cur += 1
    lines.append(life("unload", gen, fence=cur, arena=arena))
    lines.append("LEVELCAT unload")
    lines.append("LEVELTEX unload 403")
    return lines, cur + 1


def valid_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
              arena=(4096, 64)) -> list[str]:
    lines = [
        "R5NATIVE requested=renderer_r5_native",
        "R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1",
        "R5NATIVE first_present=1",
        # Mandatory startup pair: LEVELLIFE resize gen=0 all zero + R5RESIZE.
        life("resize", 0, fence=1, completed=1),
        "R5RESIZE 2560 1440",
    ]
    fence = 1
    for g in range(1, cycles + 1):
        c_lines, fence = cycle(g, fence, resizes=resizes if g == 2 else (),
                               arena=arena)
        lines += c_lines
    lines.append("R5AA taa=0 other=0")
    # Shutdown repeats the final unload's arena high-water, like the engine.
    lines.append(life("shutdown", cycles, fence=fence, arena=arena))
    lines.append(f"R5NATIVE end presents=2686 retired=2686")
    return log(*lines)


def run_tool(lines: list[str], cycles: int, resizes: str | None) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


class ValidRunTests(unittest.TestCase):
    def test_valid_three_cycles_with_resizes(self):
        code, report = run_tool(valid_log(), 3, "1280x720,2560x1440")
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["presents"], 2686)
        self.assertEqual(
            report["high_water"],
            {"1": {"arenaBytes": 4096, "arenaDesc": 64},
             "2": {"arenaBytes": 4096, "arenaDesc": 64},
             "3": {"arenaBytes": 4096, "arenaDesc": 64}},
        )

    def test_valid_without_resizes_flag(self):
        lines = valid_log(cycles=2, resizes=())
        code, report = run_tool(lines, 2, None)
        self.assertEqual(code, 0, report["errors"])

    def test_raw_lines_without_prefix(self):
        lines = [m.split("] ", 2)[2] for m in valid_log(1, resizes=())]
        code, report = run_tool(lines, 1, None)
        self.assertEqual(code, 0, report["errors"])


class NegativeTests(unittest.TestCase):
    def assert_fails(self, lines, cycles=3, resizes="1280x720,2560x1440", needle=None):
        code, report = run_tool(lines, cycles, resizes)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        if needle is not None:
            self.assertTrue(any(needle in e for e in report["errors"]),
                            f"missing {needle!r} in {report['errors']}")

    def test_missing_levellife_fails(self):
        lines = [m for m in valid_log() if not m.split("] ", 2)[2].startswith("LEVELLIFE")]
        self.assert_fails(lines, needle="life_generations")

    def test_wrong_gen_sequence(self):
        lines = valid_log()
        lines = [m.replace("gen=2", "gen=5") if "LEVELLIFE" in m else m for m in lines]
        self.assert_fails(lines, needle="sequential")

    def test_gen1_stale_one(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE") and "gen=1 " in msg:
                msg = msg.replace("stale=0", "stale=1")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="gen1_stale")

    def test_later_gen_stale_zero(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE") and "gen=3 " in msg:
                msg = msg.replace("stale=1", "stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="later_gen_stale")

    def test_cordon_mismatch(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE load"):
                msg = msg.replace("buffers=50", "buffers=49")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="cordon_mismatch")

    def test_unload_not_zero(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload"):
                msg = msg.replace("textures=0", "textures=403")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="unload_not_zero")

    def test_targets_not_zero(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE shutdown"):
                msg = msg.replace("targets=0", "targets=2")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="targets_not_zero")

    def test_fence_not_strict_at_unload(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=2"):
                # keep the same fence as the preceding resize
                msg = msg.replace("fence=6", "fence=5").replace("completed=6", "completed=5")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="strictly_increasing")

    def test_fence_uint64max(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE shutdown"):
                msg = msg.replace("fence=9", "fence=18446744073709551615")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="uint64max")

    def test_completed_below_fence(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE load gen=2"):
                msg = msg.replace("completed=3", "completed=2")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="completed_lt_fence")

    def test_load_arena_nonzero(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE load gen=1"):
                msg = msg.replace("arenaBytes=0", "arenaBytes=128")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="load_arena_not_zero")

    def test_unload_arena_over_limit(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = msg.replace("arenaBytes=4096", "arenaBytes=8388609")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="arenaBytes_out_of_range")

    def test_permanent_arena_growth(self):
        lines = valid_log()
        arenas = {1: (1024, 16), 2: (2048, 32), 3: (4096, 64)}
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            for g, (ab, ad) in arenas.items():
                if msg.startswith(f"LEVELLIFE unload gen={g}"):
                    msg = msg.replace("arenaBytes=4096", f"arenaBytes={ab}")
                    msg = msg.replace("arenaDesc=64", f"arenaDesc={ad}")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="permanent_arena_bytes_growth")

    def test_resize_count_mismatch(self):
        self.assert_fails(valid_log(), resizes="1280x720", needle="in_level_r5resize_count")

    def test_resize_dimension_mismatch(self):
        self.assert_fails(valid_log(), resizes="1280x720,1920x1080", needle="r5resize line")

    def test_resize_without_flag(self):
        code, report = run_tool(valid_log(), 3, None)
        self.assertEqual(code, 1)
        self.assertTrue(any("in_level_r5resize_count" in e for e in report["errors"]))

    def test_missing_startup_pair(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE resize gen=0") or msg == "R5RESIZE 2560 1440":
                continue
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="startup R5RESIZE")

    def test_duplicate_startup_pair(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE resize gen=0"))
        msgs[i:i + 2] = [msgs[i], msgs[i + 1], msgs[i], msgs[i + 1]]
        self.assert_fails(log(*msgs), needle="startup R5RESIZE")

    def test_populated_startup_pair(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE resize gen=0"):
                msg = msg.replace("buffers=0", "buffers=50")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="startup_resize_gen0_not_zero")

    def test_startup_pair_zero_fence(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE resize gen=0"):
                msg = msg.replace("fence=1", "fence=0").replace("completed=1", "completed=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="startup_resize_fence_zero")

    def test_r5resize_without_preceding_life(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("R5RESIZE 1280 720"):
                continue  # drop the life resize before it too
            if msg.startswith("LEVELLIFE resize gen=2"):
                continue
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        # now R5RESIZE 1280x720 lacks the adjacent life resize but count changed
        self.assert_fails(out, needle="in_level_r5resize_count")

    def test_shutdown_before_r5aa(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i_aa = next(i for i, m in enumerate(msgs) if m.startswith("R5AA"))
        i_sd = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE shutdown"))
        msgs[i_aa], msgs[i_sd] = msgs[i_sd], msgs[i_aa]
        self.assert_fails(log(*msgs), needle="must follow R5AA")

    def test_two_shutdowns(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i_sd = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE shutdown"))
        msgs.insert(i_sd + 1, msgs[i_sd])
        self.assert_fails(log(*msgs), needle="exactly one LEVELLIFE shutdown")

    def test_missing_main_view(self):
        lines = valid_log()
        out = [m for m in lines if "LEVELIVE view" not in m]
        self.assert_fails(out, needle="no LEVELIVE main view")

    def test_view_gen_mismatch(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELIVE view") and " main 15 2 " in msg:
                msg = msg.replace(" main 15 2 ", " main 15 9 ")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="generation 9")

    def test_levelive_error_line(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        msgs.insert(5, "LEVELIVE error boom")
        self.assert_fails(log(*msgs), needle="levelive_error")

    def test_malformed_life_line(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE load gen=1"):
                msg = msg.replace("stale=0", "stale=2x")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="malformed_levellife")

    def test_r5native_end_unequal_retired(self):
        # Regression: CANON_UINT_RE's inner group used to be capturing, so the
        # retired field read back presents and this mutation passed silently.
        lines = valid_log()
        out = [m.replace("presents=2686 retired=2686", "presents=2686 retired=1") for m in lines]
        self.assert_fails(out, needle="presents=2686 != retired=1")

    def test_r5native_end_low_presents(self):
        lines = valid_log()
        out = [m.replace("presents=2686 retired=2686", "presents=3 retired=3") for m in lines]
        self.assert_fails(out, needle="not > 3")

    def test_missing_r5native_end(self):
        lines = [m for m in valid_log() if "R5NATIVE end" not in m]
        self.assert_fails(lines, needle="missing R5NATIVE end")

    def test_missing_log_file(self):
        buf = io.StringIO()
        with redirect_stdout(buf):
            code = level_life.main(["--log", "no/such/file.log", "--cycles", "1"])
        self.assertEqual(code, 2)


class HardeningTests(unittest.TestCase):
    """Regressions for the N5 lifetime hardening: noise lines, strict
    lifecycle sequence, resize pairing, shutdown tail, monotone completed,
    per-era arena bounds, absurd --cycles bound."""

    def assert_fails(self, lines, cycles=3, resizes="1280x720,2560x1440", needle=None):
        code, report = run_tool(lines, cycles, resizes)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        if needle is not None:
            self.assertTrue(any(needle in e for e in report["errors"]),
                            f"missing {needle!r} in {report['errors']}")

    def test_noise_lines_accepted(self):
        msgs = [m.split("] ", 2)[2] for m in valid_log()]
        msgs.insert(6, "LEVELCAT buffer n v 0 65535 32 dfc6fdaaeecb7397 7dd3684ffd738f37 7dd3684ffd738f37")
        msgs.insert(7, "LEVELTEX image 0 glow\\glow_04 BC3 256 256 9 87408 dc84f98cc6353423 dc84f98cc6353423")
        msgs.insert(8, "LEVELIVE present 29 4294967295 45 9de6187e7d00ea04 0 - import=0")
        code, report = run_tool(log(*msgs), 3, "1280x720,2560x1440")
        self.assertEqual(code, 0, report["errors"])

    def test_window_mode_doubled_r5resize(self):
        # One vid_restart per pair of identical R5RESIZE lines.
        lines = [
            "R5NATIVE requested=renderer_r5_native",
            life("resize", 0, fence=1, completed=1),
            "R5RESIZE 2560 1440",
        ]
        fence = 1
        for g in range(1, 3):
            c_lines, fence = cycle(g, fence, resizes=((1280, 720), (2560, 1440)) if g == 2 else ())
            if g == 2:
                # duplicate each in-level R5RESIZE line (window mode vid_restart)
                dup = []
                for m in c_lines:
                    dup.append(m)
                    if m.startswith("R5RESIZE "):
                        dup.append(m)
                c_lines = dup
            lines += c_lines
        lines.append("R5AA taa=0 other=0")
        lines.append(life("shutdown", 2, fence=fence, arena=(4096, 64)))
        lines.append("R5NATIVE end presents=2686 retired=2686")
        code, report = run_tool(log(*lines), 2, "1280x720,1280x720,2560x1440,2560x1440")
        self.assertEqual(code, 0, report["errors"])

    def test_orphan_life_resize(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE resize gen=2"))
        del msgs[i]  # R5RESIZE left without its life resize
        self.assert_fails(log(*msgs), needle="orphan_r5resize")

    def test_extra_life_resize_without_r5resize(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE resize gen=2"))
        msgs.insert(i + 2, msgs[i])  # duplicate life resize, no extra R5RESIZE
        self.assert_fails(log(*msgs), needle="orphan_life_resize")

    def test_extra_r5resize_orphan(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("R5RESIZE 1280 720"))
        msgs.insert(i + 1, msgs[i].replace("1280 720", "1920 1080"))  # not identical
        self.assert_fails(log(*msgs), needle="orphan_r5resize")

    def test_startup_wrong_dims(self):
        lines = [m.replace("R5RESIZE 2560 1440", "R5RESIZE 1920 1080")
                 if m.split("] ", 2)[2] == "R5RESIZE 2560 1440" else m for m in valid_log()]
        # only the startup one (first occurrence)
        self.assert_fails(lines, needle="startup_r5resize_dims")

    def test_view_outside_loaded_interval(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("LEVELCAT begin"))
        msgs.insert(i, "LEVELIVE view 10 4294967295 main 15 1 2560 1440 600 "
                       "abf235dd817e24bf 3f4cf69d 00000000 be9e485b be9e3778 "
                       "00000000 3fbf90c5 00000000 00000000 3e853177 00000000 "
                       "3f73926d 3f737871 431cbb86 41b6e7d6 42b94cc7 42b99f69")
        self.assert_fails(log(*msgs), needle="sequence")

    def test_out_of_order_markers(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i = next(i for i, m in enumerate(msgs) if m.startswith("LEVELCAT ready"))
        j = next(i for i, m in enumerate(msgs) if m.startswith("LEVELTEX begin"))
        msgs[i], msgs[j] = msgs[j], msgs[i]  # swap ready/begin of cycle 1
        self.assert_fails(log(*msgs), needle="sequence")

    def test_shutdown_wrong_gen(self):
        lines = valid_log()
        out = [m.replace("LEVELLIFE shutdown gen=3", "LEVELLIFE shutdown gen=2")
               if "LEVELLIFE shutdown" in m else m for m in lines]
        self.assert_fails(out, needle="shutdown_gen_mismatch")

    def test_shutdown_arena_mismatch(self):
        lines = valid_log()
        out = [m.replace("arenaBytes=4096 arenaDesc=64", "arenaBytes=2048 arenaDesc=32")
               if "LEVELLIFE shutdown" in m else m for m in lines]
        self.assert_fails(out, needle="shutdown_arena_mismatch")

    def test_shutdown_after_native_end(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        i_sd = next(i for i, m in enumerate(msgs) if m.startswith("LEVELLIFE shutdown"))
        i_ne = next(i for i, m in enumerate(msgs) if m.startswith("R5NATIVE end"))
        msgs[i_sd], msgs[i_ne] = msgs[i_ne], msgs[i_sd]
        self.assert_fails(log(*msgs), needle="sequence")

    def test_completed_decreases(self):
        lines = valid_log()
        out = []
        for m in lines:
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE load gen=2"):
                msg = msg.replace("completed=3", "completed=1")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_fails(out, needle="completed_not_monotone")

    def test_absurd_cycles_bounded(self):
        with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
            f.write("R5NATIVE end presents=4 retired=4\n")
            path = f.name
        buf = io.StringIO()
        with redirect_stdout(buf):
            code = level_life.main(["--log", path, "--cycles", "1000000000000"])
        report = json.loads(buf.getvalue())
        self.assertEqual(code, 1)
        self.assertTrue(any("exceeds the hard bound" in e for e in report["errors"]),
                        report["errors"])

    def test_unknown_levelcat_subcommand_still_fails(self):
        lines = valid_log()
        msgs = [m.split("] ", 2)[2] for m in lines]
        msgs.insert(6, "LEVELCAT frobnicate 1 2 3")
        self.assert_fails(log(*msgs), needle="unknown_levelcat_line")


def gloss_life_line(line: str) -> str:
    """Map one log line with a LEVELLIFE load/resize row onto the gloss cordon."""
    if "] LEVELLIFE load " in line or "] LEVELLIFE resize " in line:
        line = line.replace("textures=403", "textures=704")
        line = line.replace("texBytes=244023348", "texBytes=551347240")
    return line


def valid_gloss_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
                    arena=(4096, 64)) -> list[str]:
    """Gloss-profile log: same shape as valid_log with the gloss cordon on
    every active load/resize row. LEVELTEX marker lines are untouched."""
    out = []
    for m in valid_log(cycles=cycles, resizes=resizes, arena=arena):
        out.append(gloss_life_line(m))
    return out


def run_tool_gloss(lines: list[str], cycles: int, resizes: str | None,
                   gloss: bool) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    if gloss:
        argv += ["--gloss"]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


class GlossTests(unittest.TestCase):
    """N7 M1 --gloss profile: explicit opt-in only, no auto-detection."""

    def assert_gloss_fails(self, lines, cycles=3,
                           resizes="1280x720,2560x1440", gloss=True,
                           needle="cordon_mismatch"):
        code, report = run_tool_gloss(lines, cycles, resizes, gloss)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any(needle in e for e in report["errors"]),
                        f"missing {needle!r} in {report['errors']}")

    def test_gloss_valid_single_cycle(self):
        code, report = run_tool_gloss(valid_gloss_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertTrue(report["gloss"])
        self.assertEqual(report["profile"], "gloss")

    def test_gloss_valid_multi_cycle_with_resizes(self):
        code, report = run_tool_gloss(valid_gloss_log(), 3,
                                      "1280x720,2560x1440", True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "gloss")

    def test_gloss_valid_resize_cordon(self):
        # An in-level resize row carries the gloss counts too (valid_log
        # attaches resizes to gen 2, so this needs two cycles).
        lines = valid_gloss_log(cycles=2, resizes=((800, 600),))
        code, report = run_tool_gloss(lines, 2, "800x600", True)
        self.assertEqual(code, 0, report["errors"])

    def test_gloss_log_without_flag_fails(self):
        # Wrong profile, gloss -> default direction.
        self.assert_gloss_fails(valid_gloss_log(), gloss=False)

    def test_default_log_with_gloss_flag_fails(self):
        # Wrong profile, default -> gloss direction.
        self.assert_gloss_fails(valid_log(), gloss=True)

    def test_gloss_bytes_off_by_one(self):
        lines = [m.replace("texBytes=551347240", "texBytes=551347239")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_gloss_log(cycles=1, resizes=())]
        self.assert_gloss_fails(lines, cycles=1, resizes=None)

    def test_gloss_missing_texture(self):
        lines = [m.replace("textures=704", "textures=703")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_gloss_log(cycles=1, resizes=())]
        self.assert_gloss_fails(lines, cycles=1, resizes=None)

    def test_gloss_mixed_cycles_fail(self):
        # Gen 1 on the gloss cordon, gen 2 on the default cordon: neither
        # explicit profile accepts the mix.
        msgs = [m.split("] ", 2)[2] for m in valid_gloss_log(cycles=2,
                                                             resizes=())]
        out = []
        for msg in msgs:
            if msg.startswith("LEVELLIFE load gen=2"):
                msg = msg.replace("textures=704", "textures=403")
                msg = msg.replace("texBytes=551347240", "texBytes=244023348")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_gloss_fails(out, cycles=2, resizes=None, gloss=True)
        self.assert_gloss_fails(out, cycles=2, resizes=None, gloss=False)

    def test_gloss_unload_must_stay_empty(self):
        # Cleanup failure: an unload carrying gloss counts fails in gloss
        # mode too; empty at unload/shutdown is unchanged.
        out = []
        for m in valid_gloss_log(cycles=1, resizes=()):
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = ("LEVELLIFE unload gen=1 buffers=50 geoBytes=88171692 "
                       "textures=704 texBytes=551347240 heaps=2 targets=0 "
                       "fence=2 completed=2 arenaBytes=4096 arenaDesc=64 stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_gloss_fails(out, cycles=1, resizes=None, gloss=True,
                                needle="unload_not_zero")

    def test_gloss_cli_flag_reports_profile(self):
        code, report = run_tool_gloss(valid_gloss_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "gloss")
        code, report = run_tool_gloss(valid_log(cycles=1, resizes=()),
                                      1, None, False)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")


def detail_life_line(line: str) -> str:
    """Map one log line with a LEVELLIFE load/resize row onto the detail cordon."""
    if "] LEVELLIFE load " in line or "] LEVELLIFE resize " in line:
        line = line.replace("textures=403", "textures=792")
        line = line.replace("texBytes=244023348", "texBytes=601506576")
    return line


def parallax_life_line(line: str) -> str:
    """Map one log line with a LEVELLIFE load/resize row onto the parallax cordon."""
    if "] LEVELLIFE load " in line or "] LEVELLIFE resize " in line:
        line = line.replace("textures=403", "textures=1035")
        line = line.replace("texBytes=244023348", "texBytes=821343872")
    return line


def wind_life_line(line: str) -> str:
    """Map one log line with a LEVELLIFE load/resize row onto the wind cordon."""
    if "] LEVELLIFE load " in line or "] LEVELLIFE resize " in line:
        line = line.replace("textures=403", "textures=1036")
        line = line.replace("texBytes=244023348", "texBytes=821693396")
    return line


def valid_detail_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
                     arena=(4096, 64)) -> list[str]:
    """Detail-profile log: same shape as valid_log with the detail cordon on
    every active load/resize row. LEVELTEX marker lines are untouched."""
    out = []
    for m in valid_log(cycles=cycles, resizes=resizes, arena=arena):
        out.append(detail_life_line(m))
    return out


def valid_parallax_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
                       arena=(4096, 64)) -> list[str]:
    """Parallax-profile log: same shape as valid_log with the parallax cordon on
    every active load/resize row. LEVELTEX marker lines are untouched."""
    out = []
    for m in valid_log(cycles=cycles, resizes=resizes, arena=arena):
        out.append(parallax_life_line(m))
    return out


def valid_wind_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
                   arena=(4096, 64)) -> list[str]:
    """Wind-profile log: same shape as valid_log with the wind cordon on
    every active load/resize row. LEVELTEX marker lines are untouched."""
    out = []
    for m in valid_log(cycles=cycles, resizes=resizes, arena=arena):
        out.append(wind_life_line(m))
    return out


def run_tool_detail(lines: list[str], cycles: int, resizes: str | None,
                    gloss: bool = False, detail: bool = False) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    if gloss:
        argv += ["--gloss"]
    if detail:
        argv += ["--detail"]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


def run_tool_parallax(lines: list[str], cycles: int, resizes: str | None,
                      parallax: bool) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    if parallax:
        argv += ["--parallax"]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


def run_tool_wind(lines: list[str], cycles: int, resizes: str | None,
                  wind: bool) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    if wind:
        argv += ["--wind"]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


class DetailTests(unittest.TestCase):
    """--detail profile: explicit opt-in only, no auto-detection."""

    def assert_detail_fails(self, lines, cycles=3,
                            resizes="1280x720,2560x1440", gloss=False,
                            detail=True, needle="cordon_mismatch"):
        code, report = run_tool_detail(lines, cycles, resizes, gloss, detail)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any(needle in e for e in report["errors"]),
                        f"missing {needle!r} in {report['errors']}")

    def test_detail_valid_single_cycle(self):
        code, report = run_tool_detail(valid_detail_log(cycles=1, resizes=()),
                                       1, None, detail=True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertTrue(report["detail"])
        self.assertEqual(report["profile"], "detail")

    def test_detail_valid_multi_cycle_with_resizes(self):
        code, report = run_tool_detail(valid_detail_log(), 3,
                                       "1280x720,2560x1440", detail=True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "detail")

    def test_detail_valid_resize_cordon(self):
        # An in-level resize row carries the detail counts too (valid_log
        # attaches resizes to gen 2, so this needs two cycles).
        lines = valid_detail_log(cycles=2, resizes=((800, 600),))
        code, report = run_tool_detail(lines, 2, "800x600", detail=True)
        self.assertEqual(code, 0, report["errors"])

    def test_detail_log_without_flag_fails(self):
        # Wrong profile, detail -> default direction.
        self.assert_detail_fails(valid_detail_log(), gloss=False, detail=False)

    def test_default_log_with_detail_flag_fails(self):
        # Wrong profile, default -> detail direction.
        self.assert_detail_fails(valid_log(), gloss=False, detail=True)

    def test_gloss_detail_cross_profiles_fail(self):
        # A gloss log validated with --detail fails, and a detail log
        # validated with --gloss fails: no auto-detection either way.
        self.assert_detail_fails(valid_gloss_log(), gloss=False, detail=True)
        code, report = run_tool_detail(valid_detail_log(cycles=1, resizes=()),
                                       1, None, gloss=True, detail=False)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_conflicting_profile_flags_fail_usage(self):
        # --gloss and --detail are mutually exclusive: argparse exits 2.
        with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
            f.write("placeholder\n")
            path = f.name
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--gloss", "--detail"])
        self.assertEqual(cm.exception.code, 2)

    def test_detail_bytes_off_by_one(self):
        lines = [m.replace("texBytes=601506576", "texBytes=601506575")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_detail_log(cycles=1, resizes=())]
        self.assert_detail_fails(lines, cycles=1, resizes=None)

    def test_detail_missing_texture(self):
        lines = [m.replace("textures=792", "textures=791")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_detail_log(cycles=1, resizes=())]
        self.assert_detail_fails(lines, cycles=1, resizes=None)

    def test_detail_unload_must_stay_empty(self):
        # Cleanup failure: an unload carrying detail counts fails in detail
        # mode too; empty at unload/shutdown is unchanged.
        out = []
        for m in valid_detail_log(cycles=1, resizes=()):
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = ("LEVELLIFE unload gen=1 buffers=50 geoBytes=88171692 "
                       "textures=792 texBytes=601506576 heaps=2 targets=0 "
                       "fence=2 completed=2 arenaBytes=4096 arenaDesc=64 stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_detail_fails(out, cycles=1, resizes=None,
                                 detail=True, needle="unload_not_zero")

    def test_detail_cli_flag_reports_profile(self):
        code, report = run_tool_detail(valid_detail_log(cycles=1, resizes=()),
                                       1, None, detail=True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "detail")
        code, report = run_tool_detail(valid_log(cycles=1, resizes=()),
                                       1, None)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")


class ParallaxTests(unittest.TestCase):
    """--parallax profile: explicit opt-in only, no auto-detection."""

    def assert_parallax_fails(self, lines, cycles=3,
                              resizes="1280x720,2560x1440", parallax=True,
                              needle="cordon_mismatch"):
        code, report = run_tool_parallax(lines, cycles, resizes, parallax)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any(needle in e for e in report["errors"]),
                        f"missing {needle!r} in {report['errors']}")

    def test_parallax_valid_single_cycle(self):
        code, report = run_tool_parallax(valid_parallax_log(cycles=1, resizes=()),
                                         1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertTrue(report["parallax"])
        self.assertEqual(report["profile"], "parallax")

    def test_parallax_valid_multi_cycle_with_resizes(self):
        code, report = run_tool_parallax(valid_parallax_log(), 3,
                                         "1280x720,2560x1440", True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "parallax")

    def test_parallax_valid_resize_cordon(self):
        # An in-level resize row carries the parallax counts too.
        lines = valid_parallax_log(cycles=2, resizes=((800, 600),))
        code, report = run_tool_parallax(lines, 2, "800x600", True)
        self.assertEqual(code, 0, report["errors"])

    def test_parallax_log_without_flag_fails(self):
        # Wrong profile, parallax -> default direction.
        self.assert_parallax_fails(valid_parallax_log(), parallax=False)

    def test_default_log_with_parallax_flag_fails(self):
        # Wrong profile, default -> parallax direction.
        self.assert_parallax_fails(valid_log(), parallax=True)

    def test_parallax_gloss_cross_profiles_fail(self):
        # A parallax log validated with --gloss fails, and a gloss log
        # validated with --parallax fails: no auto-detection either way.
        self.assert_parallax_fails(valid_gloss_log(), parallax=True)
        code, report = run_tool_gloss(valid_parallax_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_parallax_detail_cross_profiles_fail(self):
        # A parallax log validated with --detail fails, and a detail log
        # validated with --parallax fails: no auto-detection either way.
        self.assert_parallax_fails(valid_detail_log(), parallax=True)
        code, report = run_tool_detail(valid_parallax_log(cycles=1, resizes=()),
                                       1, None, detail=True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_conflicting_profile_flags_fail_usage(self):
        # --parallax and --gloss are mutually exclusive: argparse exits 2.
        with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
            f.write("placeholder\n")
            path = f.name
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--parallax", "--gloss"])
        self.assertEqual(cm.exception.code, 2)
        # --parallax and --detail are mutually exclusive: argparse exits 2.
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--parallax", "--detail"])
        self.assertEqual(cm.exception.code, 2)

    def test_parallax_bytes_off_by_one(self):
        lines = [m.replace("texBytes=821343872", "texBytes=821343871")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_parallax_log(cycles=1, resizes=())]
        self.assert_parallax_fails(lines, cycles=1, resizes=None)

    def test_parallax_missing_texture(self):
        lines = [m.replace("textures=1035", "textures=1034")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_parallax_log(cycles=1, resizes=())]
        self.assert_parallax_fails(lines, cycles=1, resizes=None)

    def test_parallax_mixed_cycles_fail(self):
        # Gen 1 on the parallax cordon, gen 2 on the default cordon: neither
        # explicit profile accepts the mix.
        msgs = [m.split("] ", 2)[2] for m in valid_parallax_log(cycles=2,
                                                                 resizes=())]
        out = []
        for msg in msgs:
            if msg.startswith("LEVELLIFE load gen=2"):
                msg = msg.replace("textures=1035", "textures=403")
                msg = msg.replace("texBytes=821343872", "texBytes=244023348")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_parallax_fails(out, cycles=2, resizes=None, parallax=True)
        self.assert_parallax_fails(out, cycles=2, resizes=None, parallax=False)

    def test_parallax_unload_must_stay_empty(self):
        # Cleanup failure: an unload carrying parallax counts fails in parallax
        # mode too; empty at unload/shutdown is unchanged.
        out = []
        for m in valid_parallax_log(cycles=1, resizes=()):
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = ("LEVELLIFE unload gen=1 buffers=50 geoBytes=88171692 "
                       "textures=1035 texBytes=821343872 heaps=2 targets=0 "
                       "fence=2 completed=2 arenaBytes=4096 arenaDesc=64 stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_parallax_fails(out, cycles=1, resizes=None, parallax=True,
                                   needle="unload_not_zero")

    def test_parallax_cli_flag_reports_profile(self):
        code, report = run_tool_parallax(valid_parallax_log(cycles=1, resizes=()),
                                         1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "parallax")
        code, report = run_tool_parallax(valid_log(cycles=1, resizes=()),
                                         1, None, False)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")


class WindTests(unittest.TestCase):
    """--wind profile: explicit opt-in only, no auto-detection."""

    def assert_wind_fails(self, lines, cycles=3,
                          resizes="1280x720,2560x1440", wind=True,
                          needle="cordon_mismatch"):
        code, report = run_tool_wind(lines, cycles, resizes, wind)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any(needle in e for e in report["errors"]),
                        f"missing {needle!r} in {report['errors']}")

    def test_wind_valid_single_cycle(self):
        code, report = run_tool_wind(valid_wind_log(cycles=1, resizes=()),
                                     1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertTrue(report["wind"])
        self.assertEqual(report["profile"], "wind")

    def test_wind_valid_multi_cycle_with_resizes(self):
        code, report = run_tool_wind(valid_wind_log(), 3,
                                     "1280x720,2560x1440", True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "wind")

    def test_wind_valid_resize_cordon(self):
        # An in-level resize row carries the wind counts too (valid_log
        # attaches resizes to gen 2, so this needs two cycles).
        lines = valid_wind_log(cycles=2, resizes=((800, 600),))
        code, report = run_tool_wind(lines, 2, "800x600", True)
        self.assertEqual(code, 0, report["errors"])

    def test_wind_log_without_flag_fails(self):
        # Wrong profile, wind -> default direction.
        self.assert_wind_fails(valid_wind_log(), wind=False)

    def test_default_log_with_wind_flag_fails(self):
        # Wrong profile, default -> wind direction.
        self.assert_wind_fails(valid_log(), wind=True)

    def test_wind_parallax_cross_profiles_fail(self):
        # A wind log validated with --parallax fails, and a parallax log
        # validated with --wind fails: no auto-detection either way.
        self.assert_wind_fails(valid_parallax_log(), wind=True)
        code, report = run_tool_parallax(valid_wind_log(cycles=1, resizes=()),
                                         1, None, True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_wind_detail_cross_profiles_fail(self):
        # A wind log validated with --detail fails, and a detail log
        # validated with --wind fails: no auto-detection either way.
        self.assert_wind_fails(valid_detail_log(), wind=True)
        code, report = run_tool_detail(valid_wind_log(cycles=1, resizes=()),
                                       1, None, detail=True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_wind_gloss_cross_profiles_fail(self):
        # A wind log validated with --gloss fails, and a gloss log
        # validated with --wind fails: no auto-detection either way.
        self.assert_wind_fails(valid_gloss_log(), wind=True)
        code, report = run_tool_gloss(valid_wind_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("cordon_mismatch" in e for e in report["errors"]),
                        report["errors"])

    def test_conflicting_profile_flags_fail_usage(self):
        # --wind and --parallax are mutually exclusive: argparse exits 2.
        with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
            f.write("placeholder\n")
            path = f.name
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--wind", "--parallax"])
        self.assertEqual(cm.exception.code, 2)
        # --wind and --detail are mutually exclusive: argparse exits 2.
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--wind", "--detail"])
        self.assertEqual(cm.exception.code, 2)
        # --wind and --gloss are mutually exclusive: argparse exits 2.
        with self.assertRaises(SystemExit) as cm:
            level_life.main(["--log", path, "--cycles", "1",
                             "--wind", "--gloss"])
        self.assertEqual(cm.exception.code, 2)

    def test_wind_bytes_off_by_one(self):
        lines = [m.replace("texBytes=821693396", "texBytes=821693395")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_wind_log(cycles=1, resizes=())]
        self.assert_wind_fails(lines, cycles=1, resizes=None)

    def test_wind_missing_texture(self):
        lines = [m.replace("textures=1036", "textures=1035")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_wind_log(cycles=1, resizes=())]
        self.assert_wind_fails(lines, cycles=1, resizes=None)

    def test_wind_mixed_cycles_fail(self):
        # Gen 1 on the wind cordon, gen 2 on the default cordon: neither
        # explicit profile accepts the mix.
        msgs = [m.split("] ", 2)[2] for m in valid_wind_log(cycles=2,
                                                             resizes=())]
        out = []
        for msg in msgs:
            if msg.startswith("LEVELLIFE load gen=2"):
                msg = msg.replace("textures=1036", "textures=403")
                msg = msg.replace("texBytes=821693396", "texBytes=244023348")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_wind_fails(out, cycles=2, resizes=None, wind=True)
        self.assert_wind_fails(out, cycles=2, resizes=None, wind=False)

    def test_wind_unload_must_stay_empty(self):
        # Cleanup failure: an unload carrying wind counts fails in wind
        # mode too; empty at unload/shutdown is unchanged.
        out = []
        for m in valid_wind_log(cycles=1, resizes=()):
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = ("LEVELLIFE unload gen=1 buffers=50 geoBytes=88171692 "
                       "textures=1036 texBytes=821693396 heaps=2 targets=0 "
                       "fence=2 completed=2 arenaBytes=4096 arenaDesc=64 stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_wind_fails(out, cycles=1, resizes=None, wind=True,
                               needle="unload_not_zero")

    def test_wind_cli_flag_reports_profile(self):
        code, report = run_tool_wind(valid_wind_log(cycles=1, resizes=()),
                                     1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "wind")
        code, report = run_tool_wind(valid_log(cycles=1, resizes=()),
                                     1, None, False)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")


def local_life_line(line: str) -> str:
    """Map one log line with a LEVELLIFE load/resize row onto the wind inventory."""
    if "] LEVELLIFE load " in line or "] LEVELLIFE resize " in line or \
       line.startswith("LEVELLIFE load ") or line.startswith("LEVELLIFE resize "):
        line = line.replace("textures=403", "textures=1036")
        line = line.replace("texBytes=244023348", "texBytes=821693396")
    return line


def valid_local_log(cycles: int = 3, resizes=((1280, 720), (2560, 1440)),
                    arena=(4096, 64), view="main") -> list[str]:
    """Local-profile log: wind inventory on every active load/resize row
    plus one well-formed LEVELLOCAL evidence line inside the loaded era.
    LEVELTEX marker lines are untouched."""
    msgs = [local_life_line(m.split("] ", 2)[2])
            for m in valid_log(cycles=cycles, resizes=resizes, arena=arena)]
    out = []
    for msg in msgs:
        out.append(msg)
        if msg.startswith("LEVELLIFE load gen=1"):
            out.append(
                f"LEVELLOCAL 1000 2000 {view} 12 abf235dd817e24bf"
            )
    return log(*out)


def run_tool_local(lines: list[str], cycles: int, resizes: str | None,
                   local: bool) -> tuple[int, dict]:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    argv = ["--log", path, "--cycles", str(cycles)]
    if resizes is not None:
        argv += ["--resizes", resizes]
    if local:
        argv += ["--local"]
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = level_life.main(argv)
    return code, json.loads(buf.getvalue())


class OgsrLocalTests(unittest.TestCase):
    def test_ogsr_atmosphere_load_and_resize(self):
        lines = [line.replace("buffers=50", "buffers=41").replace("geoBytes=88171692", "geoBytes=70026386")
                 .replace("textures=403", "textures=312").replace("texBytes=244023348", "texBytes=98682496")
                 for line in valid_log(cycles=2, resizes=((1280, 720),))]
        report = level_life.validate(level_life.parse_log(lines), 2, [(1280, 720)], ogsr=True)
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "ogsr")
        self.assertEqual(level_life.validate(level_life.parse_log(lines), 2, [(1280, 720)])["status"], "fail")

    def test_isolated_profile(self):
        ga = valid_local_log(cycles=1, resizes=())
        ogsr = [line.replace("buffers=50", "buffers=41").replace("geoBytes=88171692", "geoBytes=70026386")
                .replace("textures=1036", "textures=666").replace("texBytes=821693396", "texBytes=318425772")
                for line in ga]
        def check(lines, ogsr_local):
            return level_life.validate(level_life.parse_log(lines), 1, [], local=not ogsr_local, ogsr_local=ogsr_local)
        self.assertEqual(check(ogsr, True)["status"], "pass")
        self.assertEqual(check(ogsr, True)["profile"], "ogsr-local")
        without_terrain = [line.replace("textures=666", "textures=661")
                           .replace("texBytes=318425772", "texBytes=303046604") for line in ogsr]
        self.assertEqual(check(without_terrain, True)["status"], "fail")
        self.assertEqual(check(ogsr, False)["status"], "fail")
        self.assertEqual(check(ga, True)["status"], "fail")
        self.assertEqual(check([line for line in ogsr if "LEVELLOCAL " not in line], True)["status"], "fail")


class LocalTests(unittest.TestCase):
    """--local profile: exact wind inventory, 16 MiB arena bound, and
    at least one well-formed LEVELLOCAL evidence line. No auto-detection."""

    def assert_local_fails(self, lines, cycles=3,
                           resizes="1280x720,2560x1440", local=True,
                           needle="cordon_mismatch"):
        code, report = run_tool_local(lines, cycles, resizes, local)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any(needle in e for e in report["errors"]),
                        f"missing {needle!r} in {report['errors']}")

    def test_local_valid_single_cycle(self):
        code, report = run_tool_local(valid_local_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertTrue(report["local"])
        self.assertEqual(report["profile"], "local")

    def test_local_valid_multi_cycle_with_resizes(self):
        code, report = run_tool_local(valid_local_log(), 3,
                                      "1280x720,2560x1440", True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["profile"], "local")

    def test_local_valid_resize_cordon(self):
        lines = valid_local_log(cycles=2, resizes=((800, 600),))
        code, report = run_tool_local(lines, 2, "800x600", True)
        self.assertEqual(code, 0, report["errors"])

    def test_local_valid_pip_path(self):
        # The pip path is accepted as evidence, not only main.
        code, report = run_tool_local(
            valid_local_log(cycles=1, resizes=(), view="pip"), 1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "local")

    def test_local_n_bounds_0_and_64(self):
        for n in (0, 64, 80):
            lines = [m.replace("main 12 ", f"main {n} ") if "LEVELLOCAL" in m else m
                     for m in valid_local_log(cycles=1, resizes=())]
            code, report = run_tool_local(lines, 1, None, True)
            self.assertEqual(code, 0, report["errors"])

    def test_local_log_without_flag_fails(self):
        # Wrong profile, local -> default direction (wind inventory).
        self.assert_local_fails(valid_local_log(), local=False)

    def test_wind_inventory_without_local_flag_fails(self):
        # Wrong profile: a wind log has the right inventory but no
        # LEVELLOCAL evidence, so neither flag accepts it via the other.
        self.assert_local_fails(valid_wind_log(), local=True,
                                needle="missing_local_evidence")

    def test_default_log_with_local_flag_fails(self):
        # Wrong profile, default -> local direction.
        self.assert_local_fails(valid_log(), local=True)

    def test_local_wind_cross_profiles_fail(self):
        # A local log validated with --wind fails on the arena bound it
        # describes, not the inventory; a wind log validated with --local
        # fails on missing evidence. No auto-detection either way.
        code, report = run_tool_wind(
            valid_local_log(cycles=1, resizes=(), arena=(8388609, 256)),
            1, None, True)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "fail")
        self.assertTrue(any("arenaBytes" in e for e in report["errors"]),
                        report["errors"])
        self.assert_local_fails(valid_wind_log(cycles=1, resizes=()),
                                cycles=1, resizes=None, local=True,
                                needle="missing_local_evidence")

    def test_local_detail_gloss_cross_profiles_fail(self):
        self.assert_local_fails(valid_detail_log(), local=True)
        self.assert_local_fails(valid_gloss_log(), local=True)
        self.assert_local_fails(valid_parallax_log(), local=True)

    def test_conflicting_profile_flags_fail_usage(self):
        with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
            f.write("placeholder\n")
            path = f.name
        for other in ("--wind", "--parallax", "--detail", "--gloss"):
            with self.assertRaises(SystemExit) as cm:
                level_life.main(["--log", path, "--cycles", "1",
                                 "--local", other])
            self.assertEqual(cm.exception.code, 2)

    def test_local_bytes_off_by_one(self):
        lines = [m.replace("texBytes=821693396", "texBytes=821693395")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_local_log(cycles=1, resizes=())]
        self.assert_local_fails(lines, cycles=1, resizes=None)

    def test_local_missing_texture(self):
        lines = [m.replace("textures=1036", "textures=1035")
                 if "LEVELLIFE load gen=1" in m else m
                 for m in valid_local_log(cycles=1, resizes=())]
        self.assert_local_fails(lines, cycles=1, resizes=None)

    def test_local_unload_must_stay_empty(self):
        out = []
        for m in valid_local_log(cycles=1, resizes=()):
            msg = m.split("] ", 2)[2]
            if msg.startswith("LEVELLIFE unload gen=1"):
                msg = ("LEVELLIFE unload gen=1 buffers=50 geoBytes=88171692 "
                       "textures=1036 texBytes=821693396 heaps=2 targets=0 "
                       "fence=2 completed=2 arenaBytes=4096 arenaDesc=64 stale=0")
            out.append(f"[13.12.26 20:17:43.010] [5088] {msg}")
        self.assert_local_fails(out, cycles=1, resizes=None, local=True,
                                needle="unload_not_zero")

    def test_local_cli_flag_reports_profile(self):
        code, report = run_tool_local(valid_local_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "local")
        code, report = run_tool_local(valid_log(cycles=1, resizes=()),
                                      1, None, False)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")

    def test_local_no_evidence_fails(self):
        # Wind inventory, correct everywhere, but no LEVELLOCAL line.
        lines = [local_life_line(m) for m in valid_log(cycles=1, resizes=())]
        lines = [m for m in lines if "LEVELLOCAL" not in m]
        self.assert_local_fails(lines, cycles=1, resizes=None, local=True,
                                needle="missing_local_evidence")

    def test_local_vol_mat_not_evidence(self):
        # LEVELLOCALVOL / LEVELLOCALMAT are different metrics and do
        # not satisfy the evidence requirement.
        msgs = [m.split("] ", 2)[2] for m in valid_local_log(cycles=1, resizes=())]
        msgs = [m for m in msgs if not m.startswith("LEVELLOCAL ")]
        msgs.append("LEVELLOCALVOL 1 2 main 3 abf235dd817e24bf")
        msgs.append("LEVELLOCALMAT 1 2 main 3 abf235dd817e24bf")
        self.assert_local_fails(log(*msgs), cycles=1, resizes=None,
                                local=True, needle="missing_local_evidence")

    def test_local_malformed_evidence_fails(self):
        variants = [
            "LEVELLOCAL 01 2000 main 12 abf235dd817e24bf",  # leading zero dev
            "LEVELLOCAL 1000 2x main 12 abf235dd817e24bf",  # non-decimal play
            "LEVELLOCAL 1000 2000 main 81 abf235dd817e24bf",  # n above 80
            "LEVELLOCAL 1000 2000 main 12 ABF235DD817E24BF",  # uppercase hash
            "LEVELLOCAL 1000 2000 main 12 abf235dd817e24b",  # short hash
            "LEVELLOCAL 1000 2000 main 12 abf235dd817e24bf0",  # long hash
            "LEVELLOCAL 1000 2000 side 12 abf235dd817e24bf",  # bad path
        ]
        for bad in variants:
            with self.subTest(bad=bad):
                msgs = [m.split("] ", 2)[2] for m in valid_local_log(cycles=1, resizes=())]
                msgs = [bad if m.startswith("LEVELLOCAL ") else m for m in msgs]
                self.assert_local_fails(log(*msgs), cycles=1, resizes=None,
                                        local=True, needle="malformed_levellocal")

    def test_local_two_cookie_rows(self):
        head = "LEVELLOCAL 1000 2000 main 80 abf235dd817e24bf"
        cookie2, low, high = "0123456789abcdef", "8000000000000000", "0000000000008001"

        def with_row(row):
            msgs = [m.split("] ", 2)[2] for m in valid_local_log(cycles=1, resizes=())]
            return log(*[row if m.startswith("LEVELLOCAL ") else m for m in msgs])

        for row in (f"{head} {cookie2} {low}", f"{head} {cookie2} {low} {high}",
                    f"{head} {cookie2} {'0' * 16} {high}"):
            with self.subTest(row=row):
                code, report = run_tool_local(with_row(row), 1, None, True)
                self.assertEqual(code, 0, report["errors"])
        for row in (f"{head} {cookie2}", f"{head} {cookie2} {low} {'0' * 16}",
                    f"{head} {cookie2} {low[1:]}", f"{head} {cookie2} {low} {high} {high}",
                    f"{head} {cookie2} {low} {high[1:]}"):
            with self.subTest(row=row):
                self.assert_local_fails(with_row(row), cycles=1, resizes=None,
                                        local=True, needle="malformed_levellocal")

    def test_local_arena_bound_16mib(self):
        # Both bounds: 16 MiB exactly passes under --local...
        lines = valid_local_log(cycles=1, resizes=(), arena=(16777216, 256))
        code, report = run_tool_local(lines, 1, None, True)
        self.assertEqual(code, 0, report["errors"])
        # ...while 16 MiB + 1 fails, also on the running high-water check.
        lines = valid_local_log(cycles=1, resizes=(), arena=(16777217, 256))
        self.assert_local_fails(lines, cycles=1, resizes=None, local=True,
                                needle="arenaBytes")

    def test_local_arena_over_8mib_passes_but_wind_over_8mib_fails(self):
        # Above 8 MiB and within 16 MiB: accepted only by --local.
        lines = valid_local_log(cycles=1, resizes=(), arena=(8388609, 64))
        code, report = run_tool_local(lines, 1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assert_local_fails(lines, cycles=1, resizes=None, local=False,
                                needle="arenaBytes")
        code, report = run_tool_wind(
            valid_wind_log(cycles=1, resizes=(), arena=(8388609, 64)),
            1, None, True)
        self.assertEqual(code, 1)
        self.assertTrue(any("arenaBytes" in e for e in report["errors"]),
                        report["errors"])

    def test_wind_arena_bound_8mib_preserved(self):
        # The old 8 MiB bound still holds for --wind (both paths).
        code, report = run_tool_wind(
            valid_wind_log(cycles=1, resizes=(), arena=(8388608, 256)),
            1, None, True)
        self.assertEqual(code, 0, report["errors"])
        lines = valid_wind_log(cycles=1, resizes=(), arena=(8388609, 256))
        code, report = run_tool_wind(lines, 1, None, True)
        self.assertEqual(code, 1)
        self.assertTrue(any("arenaBytes" in e for e in report["errors"]),
                        report["errors"])

    def test_old_profiles_still_pass(self):
        # Old default CLI stays stable with the local code present.
        code, report = run_tool(valid_log(cycles=1, resizes=()), 1, None)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "default")
        code, report = run_tool_wind(valid_wind_log(cycles=1, resizes=()),
                                     1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "wind")
        code, report = run_tool_detail(valid_detail_log(cycles=1, resizes=()),
                                       1, None, detail=True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "detail")
        code, report = run_tool_gloss(valid_gloss_log(cycles=1, resizes=()),
                                      1, None, True)
        self.assertEqual(code, 0, report["errors"])
        self.assertEqual(report["profile"], "gloss")


if __name__ == "__main__":
    unittest.main()

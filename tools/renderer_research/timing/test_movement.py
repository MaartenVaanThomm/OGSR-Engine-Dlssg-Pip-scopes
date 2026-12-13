"""Always-on CPU tests for movement.validate (no game, GPU or video needed)."""
import csv
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import movement

N = movement.ROWS_PER_SEGMENT  # 400

BENCH_COLS = ["seg", "attempt", "pip", "t_ms", "frame_ms", "pip_cpu_ms",
              "aimed", "counted", "pip_fov", "aim_k", "snap_ok", "pip_ran",
              "replay_frame", "play_frame", "seg_name", "marker", "flash",
              "zoomed", "last_sample"]
MOTION_COLS = ["frame", "t_ms", "dt", "zoom", "z", "pip", "in_dx", "in_dy",
               "cam_yaw", "cam_pitch", "actions", "marker"]


def frame_ms_at(k):
    return 10.0 + (k % 5) * 0.37


def build_model(n=N, lead=50, tail=50):
    """Assemble an OK run: (bench_rows, motion_rows, log_lines)."""
    bench, motion = [], []
    t_out, t_in = 0.0, 0.0
    replay, play = 0, 0
    markers = {}  # label -> replay frame

    def add_bench(seg, seg_name, marker, counted, flash, fm, t,
                  zoomed, aimed, pip_ran):
        nonlocal play
        bench.append({"seg": seg, "attempt": "0", "pip": "1",
                      "t_ms": f"{t:.4f}", "frame_ms": f"{fm:.4f}",
                      "pip_cpu_ms": "0.0000", "aimed": aimed,
                      "counted": counted, "pip_fov": "0.0000",
                      "aim_k": "0.0000", "snap_ok": "1", "pip_ran": pip_ran,
                      "replay_frame": str(len(bench)),
                      "play_frame": "-1" if flash else str(play),
                      "seg_name": seg_name, "marker": marker,
                      "flash": "1" if flash else "0", "zoomed": zoomed,
                      "last_sample": "0"})
        if not flash:
            play += 1

    def add_motion(dt, zoom, pip, actions, marker):
        motion.append({"frame": str(len(motion)),
                       "t_ms": f"{len(motion) * 10.0:.4f}", "dt": dt,
                       "zoom": zoom, "z": zoom, "pip": pip,
                       "in_dx": "0", "in_dy": "0", "cam_yaw": "0.0",
                       "cam_pitch": "0.0", "actions": actions,
                       "marker": marker})

    def uncounted(count, seg="-1", zoomed="0", aimed="0", pip_ran="0"):
        nonlocal t_out
        for _ in range(count):
            fm = frame_ms_at(replay_un[0])
            add_bench(seg, "", "", "0", False, fm, t_out, zoomed, aimed,
                      pip_ran)
            add_motion("0.01", "0.000000", "0", "", "")
            t_out += fm
            replay_un[0] += 1

    replay_un = [0]
    for _ in range(3):  # flash rows
        fm = 12.5
        add_bench("-1", "", "", "0", True, fm, t_out, "0", "0", "0")
        add_motion("0.02", "0.000000", "0", "", "")
        t_out += fm
    uncounted(5)

    seg_ids = {"off": "0", "zoom": "1", "walk": "2"}
    spans = {}
    for name in movement.SEGMENTS:
        t_in = 0.0
        markers[f"seg:{name}"] = len(bench)
        first = len(bench)
        for k in range(n):
            if name == "zoom":
                if k < lead:
                    z, a, r, act, mz, mp = "0", "0", "0", "", "0.000000", "0"
                elif k < n - tail:
                    z, a, r, act, mz, mp = ("1", "1", "1", "wpn_zoom",
                                            "1.000000", "1")
                else:
                    z, a, r, act, mz, mp = "0", "0", "0", "", "0.000000", "0"
            elif name == "walk":
                z, a, r, act, mz, mp = "0", "0", "0", "forward", "0.000000", "0"
            else:
                z, a, r, act, mz, mp = "0", "0", "0", "", "0.000000", "0"
            marker = f"seg:{name}" if k == 0 else ""
            add_bench(seg_ids[name], name, marker, "1", False,
                      frame_ms_at(first + k), t_in, z, a, r)
            add_motion("0.01", mz, mp, act, marker)
            t_in += frame_ms_at(first + k)
        spans[name] = (first, len(bench) - 1)
        markers["seg_end"] = len(bench)  # last writer wins; fixed below
        add_bench("-1", "", "seg_end", "0", False, 11.0, t_out,
                  "0", "0", "0")
        add_motion("0.01", "0.000000", "0", "", "seg_end")
        t_out += 11.0
        markers[f"seg_end@{name}"] = markers.pop("seg_end")
        if name != "walk":
            uncounted(3)
    uncounted(2)
    bench[-1]["last_sample"] = "1"
    return bench, motion, markers, spans


def write_run(tmp, bench, motion, markers, broken_log=None):
    tmp = Path(tmp)
    csv_path = tmp / "move_20261213_010000.bench.csv"
    with csv_path.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=BENCH_COLS)
        writer.writeheader()
        writer.writerows(bench)
    if motion is not None:
        with tmp.joinpath(csv_path.name[:-len(".bench.csv")] + ".csv").open(
                "w", encoding="utf-8", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=MOTION_COLS)
            writer.writeheader()
            writer.writerows(motion)
    lines = ["[pip_bench] replay started tag=movement fixed_dt=0.010000 "
             "csv=e:\\run\\move.bench.csv"]
    # real marker frames, in expected order
    order = [("seg:off", markers["seg:off"]),
             ("seg_end", markers["seg_end@off"]),
             ("seg:zoom", markers["seg:zoom"]),
             ("seg_end", markers["seg_end@zoom"]),
             ("seg:walk", markers["seg:walk"]),
             ("seg_end", markers["seg_end@walk"])]
    lines += [f"immersion_replay: marker {lab} frame={fr}"
              for lab, fr in order]
    for i, name in enumerate(movement.SEGMENTS):
        lines.append(f"[pip_bench] replay seg{i} {name} frames={N} "
                     f"discarded=0 aimed_pct=100.0")
    lines.append(f"[pip_bench] replay finished reason=replay_done completed=1 "
                 f"csv_ok=1 rows={len(bench)} counted={3 * N}")
    lines.append(f"immersion_replay: done frames={len(bench)} csv=e:\\run\\m.csv")
    log_path = tmp / "game.log"
    log_path.write_text("\n".join(broken_log(lines) if broken_log else lines),
                        encoding="utf-8")
    return log_path, csv_path


class MovementTests(unittest.TestCase):
    def setUp(self):
        import tempfile
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.tmp = Path(self._tmp.name)

    def ok_paths(self, **kw):
        bench, motion, markers, spans = build_model(**kw)
        return write_run(self.tmp, bench, motion, markers), bench, motion

    def test_ok(self):
        (log, csv), bench, _ = self.ok_paths()
        times = movement.validate(str(log), str(csv))  # str paths accepted
        self.assertEqual(set(times), {"off", "zoom", "walk"})
        for name in movement.SEGMENTS:
            self.assertEqual(len(times[name]), N)
        want = [frame_ms_at(8 + k) for k in range(N)]  # 3 flash + 5 pre
        self.assertEqual(times["off"], want)

    def test_ok_without_motion(self):
        bench, motion, markers, _ = build_model()
        log, csv = write_run(self.tmp, bench, None, markers)
        self.assertEqual(len(movement.validate(log, csv)["walk"]), N)

    def test_marker_order(self):
        bench, motion, markers, _ = build_model()
        for row in bench:  # swap the zoom/walk segment labels wholesale
            if row["seg_name"] == "zoom":
                row.update(seg_name="walk", seg="2")
                if row["marker"] == "seg:zoom":
                    row["marker"] = "seg:walk"
            elif row["seg_name"] == "walk":
                row.update(seg_name="zoom", seg="1")
                if row["marker"] == "seg:walk":
                    row["marker"] = "seg:zoom"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_missing_seg_end(self):
        bench, motion, markers, _ = build_model()
        for row in bench:
            if row["marker"] == "seg_end":
                row["marker"] = ""
                break
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_short_segment(self):
        bench, motion, markers, spans = build_model()
        first, last = spans["zoom"]
        del bench[first + 10]
        del motion[first + 10]  # keep motion aligned: only the count is wrong
        # renumber replay/play frames so only the count is wrong
        for i, row in enumerate(bench):
            row["replay_frame"] = str(i)
        play = 0
        for row in bench:
            if row["flash"] == "1":
                row["play_frame"] = "-1"
            else:
                row["play_frame"] = str(play)
                play += 1
        for i, row in enumerate(motion):
            row["frame"] = str(i)
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_frame_ms_zero_and_negative(self):
        for bad in ("0", "-3.5"):
            bench, motion, markers, _ = build_model()
            bench[8]["frame_ms"] = bad  # counted row of 'off'
            log, csv = write_run(self.tmp, bench, motion, markers)
            with self.assertRaisesRegex(ValueError, "frame_ms"):
                movement.validate(log, csv)

    def test_frame_ms_bad_on_uncounted_row(self):
        bench, motion, markers, _ = build_model()
        bench[3]["frame_ms"] = "nan"  # flash row: "entire" still applies
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "frame_ms"):
            movement.validate(log, csv)

    def test_replay_frame_gap(self):
        bench, motion, markers, _ = build_model()
        bench[500]["replay_frame"] = "501"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_play_frame_gap(self):
        bench, motion, markers, _ = build_model()
        bench[600]["play_frame"] = "9999"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_last_sample_wrong(self):
        bench, motion, markers, _ = build_model()
        bench[-1]["last_sample"] = "0"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_flash_counted(self):
        bench, motion, markers, _ = build_model()
        bench[0]["counted"] = "1"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_off_zoomed(self):
        bench, motion, markers, _ = build_model()
        bench[8].update(zoomed="1", aimed="1", pip_ran="1")
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_walk_zoomed(self):
        bench, motion, markers, spans = build_model()
        first, _ = spans["walk"]
        bench[first + 3]["zoomed"] = "1"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_zoom_no_pass(self):
        (log, csv), _, _ = self.ok_paths()
        bench, motion, markers, spans = build_model()
        first, last = spans["zoom"]
        for row in bench[first:last + 1]:
            row.update(zoomed="0", aimed="0", pip_ran="0")
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "PiP pass"):
            movement.validate(log, csv)

    def test_zoom_no_return(self):
        bench, motion, markers, spans = build_model(lead=50, tail=50)
        first, last = spans["zoom"]
        for row in bench[first + 50:last + 1]:  # keep the lead-in, drop the way back
            row.update(zoomed="1", aimed="1", pip_ran="1")
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "return"):
            movement.validate(log, csv)

    def test_zoom_no_leadin(self):
        bench, motion, markers, spans = build_model()
        first, last = spans["zoom"]
        for row in bench[first:last + 1]:
            row.update(zoomed="1", aimed="1", pip_ran="1")
        for row in bench[first:first + 1]:
            row.update(zoomed="1", aimed="0", pip_ran="0")
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_fixed_dt_wrong_or_repeated(self):
        bench, motion, markers, _ = build_model()
        log, csv = write_run(self.tmp, bench, None, markers)
        original = log.read_text()
        for bad in [original.replace("0.010000","0.020000"),
                    original.splitlines()[0] + "\n" + original]:
            log.write_text(bad)
            with self.assertRaisesRegex(ValueError, "fixed_dt"):
                movement.validate(log, csv)

    def test_fixed_dt_missing(self):
        bench, motion, markers, _ = build_model()
        log, csv = write_run(self.tmp, bench, motion, markers,
                             broken_log=lambda lines: lines[1:])
        with self.assertRaisesRegex(ValueError, "fixed_dt"):
            movement.validate(log, csv)

    def test_fixed_dt_unstable(self):
        bench, motion, markers, _ = build_model()

        def break_log(lines):
            return [lines[0].replace("0.010000", "0.020000")] + lines

        log, csv = write_run(self.tmp, bench, motion, markers,
                             broken_log=break_log)
        with self.assertRaisesRegex(ValueError, "fixed_dt"):
            movement.validate(log, csv)

    def test_log_marker_frame_mismatch(self):
        bench, motion, markers, _ = build_model()

        def break_log(lines):
            return [l.replace(f"frame={markers['seg:zoom']}",
                              f"frame={markers['seg:zoom'] + 1}")
                    if "seg:zoom" in l else l for l in lines]

        log, csv = write_run(self.tmp, bench, motion, markers,
                             broken_log=break_log)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_completion_required(self):
        bench, motion, markers, _ = build_model()
        log, csv = write_run(self.tmp, bench, motion, markers)
        original = log.read_text()
        for bad in [original.replace("completed=1", "completed=0"),
                    original.replace("csv_ok=1", "csv_ok=0"),
                    original.replace("done frames=", "lost frames="),
                    original.replace("replay seg2", "lost seg2"),
                    original + "\n" + original.splitlines()[-1]]:
            log.write_text(bad)
            with self.assertRaises(ValueError):
                movement.validate(log, csv)

    def test_finished_count_mismatch(self):
        bench, motion, markers, _ = build_model()

        def break_log(lines):
            return [l.replace("counted=1200", "counted=1199") for l in lines]

        log, csv = write_run(self.tmp, bench, motion, markers,
                             broken_log=break_log)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_motion_dt_unstable(self):
        bench, motion, markers, _ = build_model()
        motion[100]["dt"] = "0.05"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "dt"):
            movement.validate(log, csv)

    def test_motion_dt_disagrees_with_log(self):
        bench, motion, markers, _ = build_model()
        for i, row in enumerate(motion):
            if row["dt"] == "0.01":
                row["dt"] = "0.02"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "fixed_dt"):
            movement.validate(log, csv)

    def test_motion_actions(self):
        bench, motion, markers, spans = build_model()
        first, last = spans["walk"]
        for row in motion[first:last + 1]:
            row["actions"] = ""
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaisesRegex(ValueError, "locomotion"):
            movement.validate(log, csv)

    def test_motion_zoom_held_in_off(self):
        bench, motion, markers, spans = build_model()
        first, _ = spans["off"]
        motion[first + 5]["actions"] = "wpn_zoom"
        motion[first + 5]["zoom"] = "1.000000"
        motion[first + 5]["pip"] = "1"
        log, csv = write_run(self.tmp, bench, motion, markers)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)

    def test_replay_error_line(self):
        bench, motion, markers, _ = build_model()

        def break_log(lines):
            return lines + ["immersion_replay: error something broke"]

        log, csv = write_run(self.tmp, bench, motion, markers,
                             broken_log=break_log)
        with self.assertRaises(ValueError):
            movement.validate(log, csv)


if __name__ == "__main__":
    unittest.main()

"""CPU-only validation for movement-benchmark IMR replays.

Alternate-IMR layout: three segments ``off``, ``zoom`` and ``walk`` in that
order, 400 counted frames each, every segment closed by a ``seg_end`` marker::

    seg:off -> seg_end -> seg:zoom -> seg_end -> seg:walk -> seg_end

Same raise-on-violation contract as
``tools/immersion_test/timing.py::validate_csv``: any malformed row, marker,
frame order, timing value or semantic breaks raises ``ValueError`` naming the
offending file and row. Success returns ``{"off": [...], "zoom": [...],
"walk": [...]}`` with the 400 real ``frame_ms`` values per segment.

API (for the series analyzer / runner coordinator)::

    from movement import validate, SEGMENTS, ROWS_PER_SEGMENT, EXPECTED_MARKERS
    times = validate(log_path, csv_path)   # str or os.PathLike -> dict[str, list[float]]

Inputs are the game log (``immersion_replay:`` / ``[pip_bench]`` lines, see
``tools/immersion_test/CONTRACT.md``) and the sibling ``.bench.csv`` written
by ``cmd pip_bench replay``. When the motion CSV (same stem without
``.bench``) sits beside the bench CSV, its ``dt``/``actions``/``zoom``/``pip``
columns are validated too ("actual input semantics as available"); when it is
absent those checks are skipped. No game, GPU, video or third-party packages
are needed; stdlib only.
"""

import csv
import math
import re
from pathlib import Path

__all__ = ["SEGMENTS", "ROWS_PER_SEGMENT", "EXPECTED_MARKERS", "validate"]

#: Segments in file order; also the keys of the dict returned by validate().
SEGMENTS = ("off", "zoom", "walk")
#: Counted bench rows required per segment.
ROWS_PER_SEGMENT = 400
#: Exact ``seg:``/``seg_end`` marker sequence in file order (CSV and log).
EXPECTED_MARKERS = ("seg:off", "seg_end", "seg:zoom", "seg_end", "seg:walk", "seg_end")

_REQUIRED_COLUMNS = ("replay_frame", "play_frame", "seg", "seg_name", "marker",
                     "counted", "flash", "frame_ms", "t_ms", "zoomed",
                     "aimed", "pip", "pip_ran", "last_sample")
_FLAG_COLUMNS = ("counted", "flash", "zoomed", "aimed", "pip", "pip_ran")
_LOCOMOTION = ("forward", "back", "lstrafe", "rstrafe")

_STARTED_RE = re.compile(r"\[pip_bench\]\s+replay\s+started\b(.*)")
_FIXED_DT_RE = re.compile(r"fixed_dt=([0-9.eE+-]+)")
_MARKER_RE = re.compile(r"immersion_replay:\s*marker\s+(\S+)\s+frame=(\d+)")
_FINISHED_RE = re.compile(r"\[pip_bench\]\s+replay\s+finished\b(.*)")
_DONE_RE = re.compile(r"immersion_replay:\s*done\s+frames=(\d+)")
_SEG_SUMMARY_RE = re.compile(r"\[pip_bench\]\s+replay\s+seg(\d+)\s+(\S+)\s+frames=(\d+)")
_ROWS_RE = re.compile(r"rows=(\d+)")
_COUNTED_RE = re.compile(r"counted=(\d+)")
_ERROR_RE = re.compile(r"immersion_replay:\s*error\b")


def _number(text):
    """Finite float of *text*, else None (NaN/inf/garbage rejected)."""
    try:
        value = float(text)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def _read_log_markers(log_path, log_text):
    started_dt = []
    for line in log_text.splitlines():
        if "[pip_bench]" in line and "replay started" in line:
            for match in _FIXED_DT_RE.finditer(line):
                try:
                    started_dt.append(float(match.group(1)))
                except ValueError:
                    raise ValueError(f"{log_path}: unreadable fixed_dt "
                                     f"'{match.group(1)}'") from None
    if not started_dt:
        raise ValueError(f"{log_path}: no '[pip_bench] replay started … "
                         f"fixed_dt=…' line found")
    if any(not math.isfinite(v) or v <= 0 for v in started_dt):
        raise ValueError(f"{log_path}: fixed_dt must be a positive real number")
    if any(v != started_dt[0] for v in started_dt[1:]):
        raise ValueError(f"{log_path}: unstable fixed_dt {started_dt}")
    markers = [(m.group(1), int(m.group(2)))
               for m in _MARKER_RE.finditer(log_text)]
    seg_markers = [entry for entry in markers
                   if entry[0] == "seg_end" or entry[0].startswith("seg:")]
    if [label for label, _ in seg_markers] != list(EXPECTED_MARKERS):
        raise ValueError(f"{log_path}: expected segment markers "
                         f"{list(EXPECTED_MARKERS)}, found "
                         f"{[label for label, _ in seg_markers]}")
    return started_dt[0], seg_markers


def _check_log_completion(log_path, csv_path, log_text, n_rows, n_counted):
    for match in _FINISHED_RE.finditer(log_text):
        tail = match.group(1)
        rows = _ROWS_RE.search(tail)
        counted = _COUNTED_RE.search(tail)
        if rows and int(rows.group(1)) != n_rows:
            raise ValueError(f"{log_path}: replay finished rows={rows.group(1)} "
                             f"but {csv_path} has {n_rows} rows")
        if counted and int(counted.group(1)) != n_counted:
            raise ValueError(f"{log_path}: replay finished counted={counted.group(1)} "
                             f"but CSV has {n_counted} counted rows")
    for match in _DONE_RE.finditer(log_text):
        if int(match.group(1)) != n_rows:
            raise ValueError(f"{log_path}: replay done frames={match.group(1)} "
                             f"but CSV has {n_rows} rows")
    summaries = [(int(m.group(1)), m.group(2), int(m.group(3)))
                 for m in _SEG_SUMMARY_RE.finditer(log_text)]
    if summaries:
        expected = [(i, name, ROWS_PER_SEGMENT)
                    for i, name in enumerate(SEGMENTS)]
        if summaries != expected:
            raise ValueError(f"{log_path}: expected per-segment summaries "
                             f"{expected}, found {summaries}")


def validate(log_path, csv_path):
    """Validate one movement-benchmark run; return per-segment frame times.

    Raises ``ValueError`` on any contract violation. Returns
    ``{"off": [...], "zoom": [...], "walk": [...]}`` with ``frame_ms`` floats
    of the 400 counted rows of each segment, in file order.
    """
    log_path = Path(log_path)
    csv_path = Path(csv_path)
    log_text = log_path.read_bytes().decode("utf-8-sig", errors="replace")
    if _ERROR_RE.search(log_text):
        raise ValueError(f"{log_path}: replay reported an error")
    fixed_dt, log_seg_markers = _read_log_markers(log_path, log_text)

    with csv_path.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    header = set(rows[0].keys()) if rows else set()
    missing = [c for c in _REQUIRED_COLUMNS if c not in header]
    if missing:
        raise ValueError(f"{csv_path}: bench CSV lacks column(s) "
                         f"{', '.join(missing)}")
    if not rows:
        raise ValueError(f"{csv_path}: bench CSV has no rows")

    seg_markers = []  # (label, replay_frame) in file order
    active = None
    starts_seen = 0
    times = {name: [] for name in SEGMENTS}
    seg_ids = {}
    uncounted_seg_ids = set()
    prev_t = {}
    telem = {name: [] for name in SEGMENTS}  # (zoomed, aimed, pip, pip_ran)
    play = 0
    for i, row in enumerate(rows):
        tag = f"{csv_path}: row {i}"
        if (row.get("replay_frame") or "").strip() != str(i):
            raise ValueError(f"{tag}: replay_frame out of order "
                             f"(expected {i})")
        last = (row.get("last_sample") or "").strip()
        if last != ("1" if i == len(rows) - 1 else "0"):
            raise ValueError(f"{tag}: last_sample must be 1 on the final row only")
        for col in _FLAG_COLUMNS:
            if (row.get(col) or "").strip() not in ("0", "1"):
                raise ValueError(f"{tag}: column '{col}' must be 0 or 1")
        frame_ms = _number((row.get("frame_ms") or "").strip())
        if frame_ms is None or frame_ms <= 0:
            raise ValueError(f"{tag}: frame_ms must be a positive real number")
        t_ms = _number((row.get("t_ms") or "").strip())
        if t_ms is None or t_ms < 0:
            raise ValueError(f"{tag}: t_ms must be a non-negative real number")
        marker = (row.get("marker") or "").strip()
        if marker == "seg_end" or marker.startswith("seg:"):
            seg_markers.append((marker, i))
            if marker == "seg_end":
                if active is None:
                    raise ValueError(f"{tag}: seg_end with no open segment")
                if len(times[active]) != ROWS_PER_SEGMENT:
                    raise ValueError(f"{tag}: seg_end closes '{active}' with "
                                     f"{len(times[active])}/{ROWS_PER_SEGMENT} counted rows")
                active = None
            else:
                name = marker[4:]
                if active is not None:
                    raise ValueError(f"{tag}: '{marker}' while "
                                     f"'{active}' is still open")
                if starts_seen >= len(SEGMENTS) or name != SEGMENTS[starts_seen]:
                    raise ValueError(f"{tag}: segments must open as "
                                     f"seg:off, seg:zoom, seg:walk in order")
                active = name
                starts_seen += 1
        counted = (row.get("counted") or "").strip() == "1"
        if counted != (active is not None):
            raise ValueError(f"{tag}: counted=1 exactly on rows inside a segment")
        if (row.get("seg_name") or "").strip() != (active or ""):
            raise ValueError(f"{tag}: seg_name must name the open segment")
        if (row.get("flash") or "").strip() == "1":
            if counted:
                raise ValueError(f"{tag}: flash frame counted")
            if (row.get("play_frame") or "").strip() != "-1":
                raise ValueError(f"{tag}: flash rows must have play_frame=-1")
        else:
            if (row.get("play_frame") or "").strip() != str(play):
                raise ValueError(f"{tag}: play_frame out of order "
                                 f"(expected {play})")
            play += 1
        seg_id = (row.get("seg") or "").strip()
        if counted:
            if active in seg_ids and seg_ids[active] != seg_id:
                raise ValueError(f"{tag}: seg id changed inside '{active}'")
            seg_ids.setdefault(active, seg_id)
            if "snap_ok" in row and (row.get("snap_ok") or "").strip() != "1":
                raise ValueError(f"{tag}: counted row reports snap_ok=0")
            if not times[active]:
                if marker != f"seg:{active}":
                    raise ValueError(f"{tag}: first counted row of '{active}' "
                                     f"must carry its seg: marker")
                if abs(t_ms) > 1e-9:
                    raise ValueError(f"{tag}: bench t_ms must reset to 0 at "
                                     f"each segment start")
            elif t_ms <= prev_t[active]:
                raise ValueError(f"{tag}: bench t_ms must increase inside "
                                 f"'{active}'")
            prev_t[active] = t_ms
            times[active].append(frame_ms)
            telem[active].append(tuple((row.get(k) or "").strip()
                                      for k in ("zoomed", "aimed", "pip", "pip_ran")))
        else:
            uncounted_seg_ids.add(seg_id)

    if [label for label, _ in seg_markers] != list(EXPECTED_MARKERS):
        raise ValueError(f"{csv_path}: expected segment markers "
                         f"{list(EXPECTED_MARKERS)}, found "
                         f"{[label for label, _ in seg_markers]}")
    if seg_markers != log_seg_markers:
        raise ValueError(f"{csv_path}: CSV marker frames {seg_markers} do not "
                         f"match log marker frames {log_seg_markers}")
    for name in SEGMENTS:
        if len(times[name]) != ROWS_PER_SEGMENT:
            raise ValueError(f"{csv_path}: segment '{name}' has "
                             f"{len(times[name])}/{ROWS_PER_SEGMENT} counted rows")
    if len(set(seg_ids.values())) != len(SEGMENTS):
        raise ValueError(f"{csv_path}: counted seg ids {seg_ids} must be "
                         f"distinct per segment")
    if uncounted_seg_ids & set(seg_ids.values()):
        raise ValueError(f"{csv_path}: seg id reused inside and outside segments")

    _check_telemetry(csv_path, telem)
    n_counted = sum(len(v) for v in times.values())
    _check_log_completion(log_path, csv_path, log_text, len(rows), n_counted)
    _validate_motion_if_present(csv_path, rows, fixed_dt, seg_markers)
    return times


def _check_telemetry(csv_path, telem):
    """Zoom/PiP semantics: off/walk fully unzoomed, zoom goes there and back."""
    for name in ("off", "walk"):
        for i, (zoomed, aimed, pip, pip_ran) in enumerate(telem[name]):
            if zoomed != "0" or aimed != "0" or pip_ran != "0":
                raise ValueError(f"{csv_path}: segment '{name}' counted row {i} "
                                 f"must be unzoomed (zoomed={zoomed} aimed={aimed} "
                                 f"pip_ran={pip_ran})")
    zoom = telem["zoom"]
    passes = [i for i, (zoomed, aimed, pip, pip_ran) in enumerate(zoom)
              if pip == "1" and aimed == "1" and pip_ran == "1"]
    if not passes:
        raise ValueError(f"{csv_path}: segment 'zoom' has no aimed PiP pass "
                         f"(pip=aimed=pip_ran=1)")
    for i in passes:
        if zoom[i][0] != "1":
            raise ValueError(f"{csv_path}: segment 'zoom' aimed PiP pass at "
                             f"counted row {i} is not zoomed")
    clean = [i for i, (zoomed, aimed, pip, pip_ran) in enumerate(zoom)
             if zoomed == "0" and aimed == "0" and pip_ran == "0"]
    if not any(i < passes[0] for i in clean):
        raise ValueError(f"{csv_path}: segment 'zoom' never leaves the unzoomed "
                         f"state before its aimed PiP pass")
    if not any(i > passes[-1] for i in clean):
        raise ValueError(f"{csv_path}: segment 'zoom' never returns to the "
                         f"unzoomed state after its aimed PiP pass")


def _validate_motion_if_present(csv_path, bench_rows, fixed_dt, seg_markers):
    """Input semantics from the sibling motion CSV, when the runner kept it.

    The bench CSV is ``<stem>.bench.csv`` and the motion CSV is ``<stem>.csv``
    (see ``tools/immersion_test/timing.py``). Absent file: nothing to check.
    """
    name = csv_path.name
    if not name.endswith(".bench.csv"):
        return
    motion_path = csv_path.with_name(name[:-len(".bench.csv")] + ".csv")
    if not motion_path.is_file():
        return
    with motion_path.open(encoding="utf-8-sig", newline="") as stream:
        motion = list(csv.DictReader(stream))
    header = set(motion[0].keys()) if motion else set()
    missing = [c for c in ("frame", "dt") if c not in header]
    if missing:
        raise ValueError(f"{motion_path}: motion CSV lacks column(s) "
                         f"{', '.join(missing)}")
    if len(motion) != len(bench_rows):
        raise ValueError(f"{motion_path}: motion CSV has {len(motion)} rows but "
                         f"bench CSV has {len(bench_rows)}")
    flash = [(r.get("flash") or "").strip() == "1" for r in bench_rows]
    dts = []
    for i, row in enumerate(motion):
        tag = f"{motion_path}: row {i}"
        if (row.get("frame") or "").strip() != str(i):
            raise ValueError(f"{tag}: frame out of order (expected {i})")
        dt = _number((row.get("dt") or "").strip())
        if dt is None or dt <= 0:
            raise ValueError(f"{tag}: dt must be a positive real number")
        if not flash[i]:
            dts.append(dt)
    if not dts:
        raise ValueError(f"{motion_path}: motion CSV has no non-flash rows")
    median = sorted(dts)[len(dts) // 2]
    if any(d != median for d in dts):
        raise ValueError(f"{motion_path}: motion dt is not stable "
                         f"(fixed_dt required)")
    if abs(median - fixed_dt) / fixed_dt > 0.01:
        raise ValueError(f"{motion_path}: motion dt {median} disagrees with log "
                         f"fixed_dt {fixed_dt}")
    if "marker" in header:
        motion_markers = [(m.strip(), i) for i, m in
                          enumerate((r.get("marker") or "") for r in motion)
                          if m.strip() == "seg_end" or m.strip().startswith("seg:")]
        if motion_markers != seg_markers:
            raise ValueError(f"{motion_path}: motion markers {motion_markers} do "
                             f"not match bench markers {seg_markers}")
    spans = {}
    for label, frame in seg_markers:
        if label.startswith("seg:"):
            spans[label[4:]] = [frame, None]
        else:
            for bounds in spans.values():
                if bounds[1] is None:
                    bounds[1] = frame - 1
    if "actions" in header:
        held = [[a for a in ((r.get("actions") or "").strip().split("+")) if a]
                for r in motion]
        for seg_name, (first, last) in spans.items():
            held_here = [a for i in range(first, last + 1) for a in held[i]]
            if seg_name in ("off", "walk") and "wpn_zoom" in held_here:
                raise ValueError(f"{motion_path}: wpn_zoom held during "
                                 f"unzoomed segment '{seg_name}'")
            if seg_name == "zoom" and "wpn_zoom" not in held_here:
                raise ValueError(f"{motion_path}: wpn_zoom never held during "
                                 f"segment 'zoom'")
            if seg_name == "zoom" and all("wpn_zoom" in h
                                         for h in held[first:last + 1]):
                raise ValueError(f"{motion_path}: wpn_zoom never released "
                                 f"during segment 'zoom'")
            if seg_name == "walk" and not any(
                    a in _LOCOMOTION for a in held_here):
                raise ValueError(f"{motion_path}: no locomotion action held "
                                 f"during segment 'walk'")
    if "zoom" in header:
        progress = {}
        for i, row in enumerate(motion):
            value = _number((row.get("zoom") or "").strip())
            if value is None:
                raise ValueError(f"{motion_path}: row {i}: zoom is not a number")
            progress[i] = value
        for seg_name, (first, last) in spans.items():
            window = [progress[i] for i in range(first, last + 1)]
            if seg_name in ("off", "walk"):
                if any(abs(v) > 1e-9 for v in window):
                    raise ValueError(f"{motion_path}: zoom progress leaves 0 "
                                     f"during unzoomed segment '{seg_name}'")
            else:
                if min(window) > 1e-9 or max(window) < 0.95:
                    raise ValueError(f"{motion_path}: zoom progress of segment "
                                     f"'zoom' must span 0 to ~1")
    if "pip" in header:
        for seg_name, (first, last) in spans.items():
            window = [(motion[i].get("pip") or "").strip()
                      for i in range(first, last + 1)]
            if any(v not in ("0", "1") for v in window):
                raise ValueError(f"{motion_path}: pip must be 0 or 1")
            if seg_name in ("off", "walk"):
                if any(v != "0" for v in window):
                    raise ValueError(f"{motion_path}: scope active during "
                                     f"unzoomed segment '{seg_name}'")
            elif not any(v == "1" for v in window):
                raise ValueError(f"{motion_path}: scope never active during "
                                 f"segment 'zoom'")

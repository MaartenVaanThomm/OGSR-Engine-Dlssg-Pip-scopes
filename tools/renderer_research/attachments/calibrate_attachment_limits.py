#!/usr/bin/env python3
"""Derive attachment full-gate limits from diagnostic calibration reports.

Author: mai-code-2.

The output limit for every metric is the maximum observed across the explicitly supplied
calibration reports. No holdout is read or inferred, and no multiplier or fallback limit is used.
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import attachment_compare as ac

METRICS = ac.FULL_GATE_METRICS


class CalibrationError(Exception):
    pass


def _load_json(path):
    try:
        return ac.strict_loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise CalibrationError(f"{path}: {e}") from e


def _groups(format_name):
    if format_name in ("d24_unorm_s8_uint", "d32_float_s8x24_uint"):
        return ("depth", "stencil")
    return ("color",)


def _expected(expect):
    targets = {}
    not_applicable = set()
    for target in expect["targets"]:
        fmt = target.get("format")
        for frame in target["frames"]:
            target_id = ac.target_id(
                frame, target["view"], target["stage"], target["role"])
            if target.get("not_applicable"):
                not_applicable.add(target_id)
                continue
            if fmt not in ac.FORMATS:
                raise CalibrationError(
                    f"{target_id}: measured expectation target requires a supported format")
            targets[target_id] = {"format": fmt, "groups": _groups(fmt)}
    return targets, not_applicable


def _validate_report(path, expect, expected_targets, expected_na):
    report = _load_json(path)
    if not isinstance(report, dict):
        raise CalibrationError(f"{path}: report is not an object")
    if report.get("status") != "measured" or report.get("mode") != "diagnostic_measurement":
        raise CalibrationError(f"{path}: calibration input must be an ungated diagnostic report")
    if report.get("parity_claimed") is not False or report.get("failures") != []:
        raise CalibrationError(f"{path}: report failed or claims parity")

    inputs = report.get("inputs")
    if not isinstance(inputs, dict):
        raise CalibrationError(f"{path}: missing inputs object")
    required_inputs = {
        "frames": expect["frames"],
        "change_threshold": 0.0,
        "fnv_checked": True,
        "require_same_phase": True,
        "require_full_gate": False,
    }
    for key, value in required_inputs.items():
        if inputs.get(key) != value:
            raise CalibrationError(f"{path}: inputs.{key} is not {value!r}")
    if report.get("jitter_phase_differs") != []:
        raise CalibrationError(f"{path}: jitter differs within a calibration report")

    raw_targets = report.get("targets")
    if not isinstance(raw_targets, list):
        raise CalibrationError(f"{path}: missing targets array")
    seen = set()
    measured = {}
    for entry in raw_targets:
        if not isinstance(entry, dict) or not isinstance(entry.get("target"), str):
            raise CalibrationError(f"{path}: malformed measured target")
        target_id = entry["target"]
        if target_id in seen:
            raise CalibrationError(f"{path}: duplicate target {target_id}")
        seen.add(target_id)
        if target_id not in expected_targets:
            raise CalibrationError(f"{path}: unexpected measured target {target_id}")
        spec = expected_targets[target_id]
        if entry.get("format") != spec["format"]:
            raise CalibrationError(f"{path}: {target_id} has wrong format")
        groups = entry.get("groups")
        if not isinstance(groups, dict) or set(groups) != set(spec["groups"]):
            raise CalibrationError(f"{path}: {target_id} groups are incomplete or extra")
        for group_name in spec["groups"]:
            all_metrics = groups[group_name].get("all") if isinstance(groups[group_name], dict) else None
            if not isinstance(all_metrics, dict):
                raise CalibrationError(f"{path}: {target_id}/{group_name} has no all-metrics object")
            values = {}
            for metric in METRICS:
                value = all_metrics.get(metric)
                if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
                    raise CalibrationError(
                        f"{path}: {target_id}/{group_name}.{metric} is not finite and non-negative")
                values[metric] = value
            measured[(target_id, group_name)] = values
    if seen != set(expected_targets):
        missing = sorted(set(expected_targets) - seen)
        extra = sorted(seen - set(expected_targets))
        raise CalibrationError(f"{path}: target coverage differs; missing={missing}, extra={extra}")

    raw_na = report.get("not_applicable")
    if not isinstance(raw_na, list):
        raise CalibrationError(f"{path}: missing not_applicable array")
    na = set()
    for entry in raw_na:
        target_id = entry.get("target") if isinstance(entry, dict) else None
        if not isinstance(target_id, str) or target_id in na:
            raise CalibrationError(f"{path}: malformed or duplicate not-applicable target")
        if entry.get("status") != "not_applicable" or entry.get("confirmed_in_both") is not True:
            raise CalibrationError(f"{path}: {target_id} is not confirmed not applicable")
        na.add(target_id)
    if na != expected_na:
        raise CalibrationError(
            f"{path}: not-applicable coverage differs; missing={sorted(expected_na - na)}, "
            f"extra={sorted(na - expected_na)}")
    return measured


def calibrate(expectation_path, report_paths):
    expect = ac.load_expectation(expectation_path)
    expected_targets, expected_na = _expected(expect)
    measured_reports = [
        _validate_report(path, expect, expected_targets, expected_na)
        for path in report_paths
    ]
    limits = {}
    for target in expect["targets"]:
        if target.get("not_applicable"):
            continue
        key = f"{target['view']}/{target['stage']}/{target['role']}"
        limits[key] = {"groups": {}}
        for group_name in _groups(target["format"]):
            limits[key]["groups"][group_name] = {
                metric: max(
                    report[
                        (
                            ac.target_id(
                                frame, target["view"], target["stage"], target["role"]),
                            group_name,
                        )
                    ][metric]
                    for report in measured_reports
                    for frame in target["frames"]
                )
                for metric in METRICS
            }
    return limits


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Derive complete attachment tolerances from explicit calibration reports.")
    parser.add_argument("--expect", required=True)
    parser.add_argument(
        "--report", action="append", required=True,
        help="diagnostic calibration report; repeat for every calibration pair")
    parser.add_argument("--out", required=True, help="write complete tolerance JSON here")
    args = parser.parse_args(argv)
    if len(args.report) < 1:
        parser.error("at least one --report is required")
    try:
        limits = calibrate(args.expect, args.report)
        Path(args.out).write_text(
            json.dumps(limits, indent=2, allow_nan=False) + "\n",
            encoding="utf-8",
        )
    except (CalibrationError, ac.ExpectError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    print(
        f"limits: {len(limits)} targets; "
        f"source reports: {len(args.report)} calibration reports",
        file=sys.stderr,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())

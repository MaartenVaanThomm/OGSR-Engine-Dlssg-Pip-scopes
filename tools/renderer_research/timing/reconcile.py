"""Reconcile synthetic timestamp intervals against an independent ordered schema."""
import argparse
import json
import sys


class ValidationError(ValueError):
    """The input cannot be reconciled reliably."""


def fail(where, message):
    raise ValidationError(f"{where}: {message}")


def obj(value, keys, where):
    if not isinstance(value, dict) or set(value) != set(keys):
        fail(where, f"expected object with exactly {', '.join(keys)}")
    return value


def integer(value, where, minimum=0):
    if type(value) is not int or value < minimum:
        fail(where, f"expected integer >= {minimum}")
    return value


def string(value, where):
    if not isinstance(value, str) or not value.strip():
        fail(where, "expected nonempty string")
    return value


def array(value, where):
    if not isinstance(value, list):
        fail(where, "expected array")
    return value


def key(value, where):
    obj(value, ("frame", "view", "invocation"), where)
    integer(value["frame"], where + ".frame")
    integer(value["invocation"], where + ".invocation")
    if value["view"] not in ("main", "pip"):
        fail(where + ".view", "expected main or pip")
    return value["frame"], value["view"], value["invocation"]


def schema(node, where):
    obj(node, ("id", "children"), where)
    string(node["id"], where + ".id")
    children = array(node["children"], where + ".children")
    names = set()
    for child in children:
        schema(child, where + ".children")
        if child["id"] in names:
            fail(where, "duplicate sibling span ID")
        names.add(child["id"])


def span(spec, observed, view_key, where, parent=None, disabled=False):
    if not isinstance(observed, dict):
        fail(where, "expected span object")
    status = observed.get("status")
    if status == "enabled":
        obj(observed, ("id", "key", "status", "start", "end", "children"), where)
    elif status == "disabled":
        obj(observed, ("id", "key", "status", "reason", "children"), where)
        string(observed["reason"], where + ".reason")
    else:
        fail(where, "status must be enabled or disabled")
    if observed["id"] != spec["id"]:
        fail(where, "span ID or order mismatch")
    if key(observed["key"], where + ".key") != view_key:
        fail(where, "view key mismatch")
    if disabled and status != "disabled":
        fail(where, "child of disabled span must be disabled")
    if status == "enabled":
        start = integer(observed["start"], where + ".start")
        end = integer(observed["end"], where + ".end")
        if start >= end:
            fail(where, "start must precede end")
        if parent is not None and (start < parent[0] or end > parent[1]):
            fail(where, "span outside parent")
    else:
        start = end = None
    children = array(observed["children"], where + ".children")
    if len(children) != len(spec["children"]):
        fail(where, "missing or extra child spans")
    results = []
    last_end = None
    covered = 0
    for expected, child in zip(spec["children"], children):
        result = span(expected, child, view_key, where + "/" + expected["id"],
                      (start, end) if status == "enabled" else None,
                      status == "disabled")
        if result["status"] == "enabled":
            if last_end is not None and result["start"] < last_end:
                fail(where, "children overlap or are out of order")
            last_end = result["end"]
            covered += result["duration_ticks"]
        results.append(result)
    if status == "disabled":
        return {"id": spec["id"], "status": status, "reason": observed["reason"], "children": results}
    return {"id": spec["id"], "status": status, "start": start, "end": end,
            "duration_ticks": end - start, "covered_ticks": covered,
            "unresolved_ticks": end - start - covered, "children": results}


def reconcile(data):
    """Validate input and return per-view tick accounting; raise ValidationError on rejection."""
    obj(data, ("frequency_hz", "disjoint", "dropped_records", "expected_views", "observed_views"), "input")
    integer(data["frequency_hz"], "frequency_hz", 1)
    if type(data["disjoint"]) is not bool:
        fail("disjoint", "expected boolean")
    if data["disjoint"]:
        fail("disjoint", "disjoint timestamps")
    if integer(data["dropped_records"], "dropped_records"):
        fail("dropped_records", "records were dropped")
    expected = {}
    for view in array(data["expected_views"], "expected_views"):
        obj(view, ("key", "root"), "expected view")
        view_key = key(view["key"], "expected view key")
        if view_key in expected:
            fail("expected_views", "duplicate view")
        schema(view["root"], "schema")
        expected[view_key] = view["root"]
    if not expected:
        fail("expected_views", "at least one view required")
    seen = set()
    results = []
    for view in array(data["observed_views"], "observed_views"):
        obj(view, ("key", "root"), "observed view")
        view_key = key(view["key"], "observed view key")
        if view_key in seen or view_key not in expected:
            fail("observed_views", "duplicate or unexpected view")
        seen.add(view_key)
        root = span(expected[view_key], view["root"], view_key, "root")
        if root["status"] != "enabled":
            fail("root", "view root must be enabled")
        results.append({"key": view["key"], "root": root})
    if seen != set(expected):
        fail("observed_views", "missing view")
    return {"frequency_hz": data["frequency_hz"], "views": results}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", help="JSON input file")
    args = parser.parse_args(argv)
    try:
        with open(args.input, encoding="utf-8") as stream:
            data = json.load(stream, object_pairs_hook=_unique_object)
        result = reconcile(data)
    except (OSError, ValueError, RecursionError) as exc:
        print(json.dumps({"error": str(exc)}), file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2))
    return 0


def _unique_object(pairs):
    result = {}
    for name, value in pairs:
        if name in result:
            fail("JSON", "duplicate object key: " + name)
        result[name] = value
    return result


if __name__ == "__main__":
    sys.exit(main())

"""Build a read-only snapshot of representative results. OpenAI GPT-6.3 Astra."""

import argparse
import sys
from collections import Counter
from datetime import datetime
from html import escape
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import selected
from selected import matrix


def sealed(path, seal):
    if matrix.sha(path) != matrix.read(seal)[path.name]:
        raise ValueError(f"Changed report {path}")
    return matrix.read(path)


def phases(data):
    """Classify events only when both sides agree on the PiP transitions."""
    left, right = data["transitions"]
    if left != right:
        return "PiP transitions differ"
    if not left:
        return "No PiP transitions"
    counts = Counter()
    for tick in map(int, data["events"]):
        if any(abs(tick - edge) <= 2 for edge in left):
            counts["transition"] += 1
        elif sum(edge <= tick for edge in left) % 2:
            counts["active"] += 1
        else:
            counts["inactive"] += 1
    return f"Flags by PiP state · active {counts['active']} · transition ±2 ticks {counts['transition']} · inactive {counts['inactive']}"


def visual(root, folder, key, build, title=None):
    path = folder / key / "report.json"
    seal = folder / (key + ".sha256.json")
    if not seal.exists():
        return None
    data = sealed(path, seal)
    if data["executable"].lower() != build.lower():
        raise ValueError(f"Wrong executable {path}")
    summary = matrix.pilot_coverage.summarize(data)
    prefix = path.parent.relative_to(root).as_posix()
    clips = []
    for clip in data.get("clips", []):
        target = Path(clip["file"])
        if target.name != clip["file"] or target.suffix != ".avi":
            raise ValueError("Invalid clip path")
        peak = clip["worst"]
        label = (
            "sample"
            if clip["sample"]
            else ", ".join(
                sorted(
                    {
                        reason
                        for t in range(clip["first"], clip["last"] + 1)
                        for reason in data["events"].get(str(t), [])
                    }
                )
            )
        )
        clips.append(
            f'<a href="{prefix}/{escape(target.name)}">{clip["first"]}–{clip["last"]}</a> '
            f'<a href="{prefix}/{escape(target.stem)}-{peak}.png">still {peak}</a> {escape(label)}'
        )
    gaps = (
        ", ".join(f"{escape(k)} {v}" for k, v in summary["excluded"].items()) or "none"
    )
    tracking = ""
    if (path.parent / "screen.json").exists():
        extra = sealed(path.parent / "screen.json", seal)["stats"]
        tracking = f" · center jumps {sum(map(len, extra['jumps']))} · weak fits {sum(map(len, extra['low_confidence']))}"
    return (
        f"<details><summary>{escape(title or key.upper())} · {len(data['matched'])}/{data['ticks']} matched · "
        f"{len(data['events'])} flagged · {summary['status']}</summary>"
        f'<a href="{prefix}/report.json">Report</a> · excluded {gaps} · transition gaps '
        f"{summary['unmatched_transition_window']}{tracking}<br>{phases(data)}<br>"
        + "<br>".join(clips)
        + "</details>"
    )


def chart(samples):
    bars = []
    for i, pair in enumerate(samples, 1):
        for side in "AB":
            ms = pair[side]["mean_ms"]
            bars.append(
                f'<i class="{side}" title="Pair {i} {side} {ms:.3f} ms" style="height:{ms * 3:.1f}px"></i>'
            )
    return '<div class="bars">' + "".join(bars) + "</div>"


def snapshot(root):
    manifest = root / "manifest.json"
    plan = matrix.read(manifest)
    sample = selected.selection(plan)
    queue = (
        matrix.read(root / "queue.json")
        if (root / "queue.json").exists()
        else {"cases": {}}
    )
    if "selection" in queue and (
        queue["selection"] != sample or queue["manifest_sha256"] != matrix.sha(manifest)
    ):
        raise ValueError("Queue and manifest differ")
    rows = []
    pending = []
    gates = Counter()
    screened = 0
    for name, kind in sample.items():
        video = kind == "video"
        folder = (root if video else root / "timing-only") / name
        timing = folder / "timing.json"
        seal = folder / "summary.sha256.json"
        if video and seal.exists():
            audit = sealed(timing, seal)
            result = sealed(folder / "result.json", seal)
        elif not video and name in queue["cases"]:
            audit = matrix.read(timing)
            result = queue["cases"][name]
        else:
            pending.append(f"{escape(name)} · {kind}")
            continue
        if audit["exe_sha256"].lower() != plan["exe_sha256"].lower() or any(
            audit[k] != result[k] for k in ("fps", "gates")
        ):
            raise ValueError(f"Mismatched timing summary {name}")
        statuses = {v["status"] for v in audit["gates"].values()}
        verdict = next(
            key for key in ("regression", "inconclusive", "within") if key in statuses
        )
        gates[verdict] += 1
        stats = []
        for k, g in audit["gates"].items():
            lo, hi = g["ci95_pct"]
            stats.append(
                f"{k[:-3]} {g['delta_pct']:+.1f}% [{lo:+.1f}, {hi:+.1f}] {g['status']}"
            )
        reviews = "Timing only"
        if video:
            source = (
                root / "scores" / name
                if result["visual"] == "mask_required"
                else folder
            )
            links = [visual(root, source, k, plan["exe_sha256"]) for k in ("aa", "ab")]
            screened += int(all(links))
            reviews = "".join(
                link or f"{k} pending<br>"
                for k, link in zip(("AA", "AB"), links, strict=True)
            )
            reviews += (
                visual(
                    root,
                    root / "later-off",
                    name,
                    plan["exe_sha256"],
                    "Later Off vs On",
                )
                or ""
            )
        scene, scope, host = map(escape, name.split("__"))
        fps = result["fps"]
        rows.append(
            f'<tr class="{verdict}"><td>{scene}<br><b>{scope}</b><br>{host}</td>'
            f'<td><a href="{timing.relative_to(root).as_posix()}">{fps["A"]:.2f} / {fps["B"]:.2f}</a>{chart(audit["samples"])}</td>'
            f"<td>{'<br>'.join(stats)}</td><td>{reviews}</td></tr>"
        )
    page = f"""<!doctype html><meta charset="utf-8"><title>GA scope review</title>
<style>body{{font:15px/1.5 system-ui;color:#172939;margin:2rem}}table{{border-collapse:collapse;width:100%}}
td,th{{text-align:left;padding:12px;border-bottom:1px solid #ccd7df;vertical-align:top}}th{{background:#edf3f7}}
.regression{{background:#fee2df}}.inconclusive{{background:#fff7e2}}.bars{{white-space:nowrap}}i{{display:inline-block;width:6px;margin-right:2px}}
.A{{background:#2862a2}}.B{{background:#008364;margin-right:5px}}summary{{cursor:pointer}}a{{color:#005a91}}</style>
<h1>GA scope review · human acceptance pending</h1>
<p>OpenAI GPT-6.3 Astra · {datetime.now().astimezone().isoformat(timespec="seconds")} · <a href="manifest.json">Manifest</a> · build {plan["exe_sha256"]}</p>
<h2>{len(rows)}/{len(sample)} measured · {screened}/{list(sample.values()).count("video")} paired screens available</h2>
<p>Timing within limits {gates["within"]} · inconclusive {gates["inconclusive"]} · regressions {gates["regression"]} · outside sample {len(plan["cases"]) - len(sample)} · unpaired {escape(str(plan["unpaired"]))}</p>
<p>Each pair shows mean frame time in ms. Blue is Off (A), green is On (B). Negative changes are faster. Limits are +2% for mean and +5% for tails.
AA compares two Off captures. AB compares Off and On. Check flagged clips, clean samples and excluded ticks. A screen is not a verdict.</p>
<p>Snapshot of summary files only. Timing-only cases appear after queue confirmation. Use the integrity checks before sign-off.</p>
<table><tr><th>Scene / scope / host</th><th>FPS Off / On</th><th>Frame time change [95% CI in %]</th><th>Visual evidence</th></tr>{"".join(rows)}</table>
<details><summary>{len(pending)} awaiting results or queue confirmation</summary>{"<br>".join(pending)}</details>"""
    return page


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    root = parser.parse_args().root.resolve()
    page = snapshot(root)
    tmp = root / "representative.html.tmp"
    tmp.write_text(page, encoding="utf-8")
    tmp.replace(root / "representative.html")

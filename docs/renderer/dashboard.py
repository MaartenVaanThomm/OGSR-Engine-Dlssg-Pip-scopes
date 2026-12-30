"""Build one self-contained Pages document. GPT-6.3 Astra (Codex)."""
import argparse
from html import escape
from pathlib import Path
import re
import subprocess
from string import Template
from urllib.parse import urljoin

from progress import HERE, LEVEL_PHASES, NATIVE_PHASES, PHASES, read_scores, totals

REPO = "https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes"
DOCS = REPO + "/blob/dx12-research/docs/"
BRANCH_BASE = "9d07d8e4c57587dfcabf8cb5cd09fb721c439f1c"


def commit_count(revision):
    return int(subprocess.check_output(
        ["git", "rev-list", "--count", "--first-parent", f"{BRANCH_BASE}..{revision}"],
        cwd=HERE))


def inline(line):
    """Only accept relative links to project files and links to our release pages."""
    def link(match):
        label, path = match.groups()
        url = urljoin(DOCS, path)
        if not url.startswith((REPO + "/blob/dx12-research/", REPO + "/releases/tag/")):
            raise ValueError(f"Unexpected tracker link {path}")
        return f'<a href="{escape(url)}">{label}</a>'

    return re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, escape(line))


def render_rows(source, scores, view, heading):
    rows = []
    for (key, label, n), section in zip(scores, source.split("\n### ")[1:], strict=True):
        description = section.partition("\n- [")[0].partition("\n")[2].strip()
        if not description:
            raise ValueError(f"Missing description in phase {key}")
        checks = re.findall(r"^- \[([ xX])\] (.+)$", section, re.M)
        if len(checks) != 4:
            raise ValueError(f"Missing milestone text in phase {key}")
        items = "".join(
            f'<li class="{"todo" if mark == " " else "done"}">'
            f'<span>{"○" if mark == " " else "✓"}</span>{inline(text)}</li>'
            for mark, text in checks
        )
        bars = "".join('<i class="filled"></i>' if mark != " " else "<i></i>"
                       for mark, _ in checks)
        state = "complete" if n == 4 else "started" if n else "waiting"
        opened = " open" if heading.endswith("Phase " + key) else ""
        rows.append(f"""<details data-phase="{view}-{key}" class="{state}"{opened}>
          <summary><b>{key}</b><strong>{escape(label)}</strong>
          <span class="bars">{bars}</span><span class="count">{n}/4</span>
          <em>{n*25}%</em></summary>
          <p>{inline(description)}</p><ul>{items}</ul></details>""")
    return "\n".join(rows)


def render_view(source, revision, sequence, *, native):
    scores = read_scores(source, NATIVE_PHASES if native else PHASES)
    history_link = (f'<a href="{REPO}/commits/{escape(revision)}/" '
                    f'title="First-parent commits since {BRANCH_BASE[:9]}. Each merge counts once.">'
                    f'{sequence} branch commits</a>')
    if native:
        done, total = totals(scores[:len(LEVEL_PHASES)])
        extra, count = totals(scores[len(LEVEL_PHASES):])
        labels = dict(
            view="native", other="research", switch="Research tracker",
            title="Native DX12 · Cordon", plan="DX12_NATIVE_PLAN.md", plan_label="Level plan",
            group="N0–N8 · Delivery", unit="Level checks",
            secondary=f"N9–N10 · {extra} of {count} follow-up checks<br>{history_link}",
            note="N3, N5 and N7 are partial previews. N8 requires a complete playable level. "
                 "The ring counts only verified level checks. Density and rollout are separate.",
            record="DX12_NATIVE_PROGRESS.md", record_label="Checklist", history="Tracker history",
            credit="Native tracker and dashboard by GPT-6.3 Astra (Codex)")
    else:
        done, total = totals(scores)
        labels = dict(
            view="research", other="native", switch="Native level tracker",
            title="R5 (DX12) research progress", plan="DX12_RESEARCH_PLAN.md", plan_label="Research plan",
            group="Overall", unit="Research milestones",
            secondary=history_link,
            note=f"All {total} research milestones count equally. Phase 4B covers the procedural yard demo. "
                 "The percentage does not measure native game port completion.",
            record="DX12_CHECKPOINT.md", record_label="Latest checkpoint", history="Checkpoint history",
            credit="Dashboard by GPT-6.3 Astra · Tracker by GPT-6.1 Terra and GPT-6.3 Astra (Codex)")
    summary = source.split("## How to read the chart", 1)[0].split("**Next up", 1)[1]
    next_up, status, evidence = ("**Next up" + summary).strip().split("\n\n")
    heading, task = next_up.split("** — ", 1)
    if not heading.startswith("**Next up") or not status:
        raise ValueError("Missing tracker summary")
    updated = source.split("**Updated ", 1)[1].split("**", 1)[0]
    rows = render_rows(source, scores, labels["view"], heading)
    hdr = ""
    if native:
        # Keep post-parity work independent of all native and research totals.
        roadmap = (HERE.parent / "DX12_HDR_PROGRESS.md").read_text(encoding="utf-8")
        phases = read_scores(roadmap, ("HDR-1", "HDR-2"))
        completed, planned = totals(phases)
        checks = render_rows(roadmap, phases, "native", heading)
        hdr = f"""<div class="row"><h2>Post-parity HDR</h2><p>{completed} of {planned} milestones · Tracked separately</p></div>
<section class="phases hdr">{checks}</section>
<p>Planned after gameplay and SDR visual parity. HDR work requires separate owner approval.</p>"""
    template = Template((HERE / "dashboard_view.html").read_text(encoding="utf-8"))
    return template.substitute(
        repo=REPO, docs=DOCS, revision=escape(revision), short=escape(revision[:9]),
        **labels,
        updated=escape(updated), heading=escape(heading[2:]), task=inline(task),
        status=inline(status), evidence=inline(evidence), done=done, total=total, percent=round(100*done/total),
        rows=rows, hdr=hdr)


def render(source, revision):
    sequence = commit_count(revision)
    native = (HERE.parent / "DX12_NATIVE_PROGRESS.md").read_text(encoding="utf-8")
    views = render_view(native, revision, sequence, native=True)
    views += render_view(source, revision, sequence, native=False)
    template = Template((HERE / "dashboard.html").read_text(encoding="utf-8"))
    return template.substitute(views=views, revision=escape(revision), sequence=sequence)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("revision")
    args = parser.parse_args()
    page = render((HERE.parent / "DX12_PROGRESS.md").read_text(encoding="utf-8"), args.revision)
    args.output.parent.mkdir(exist_ok=True, parents=True)
    args.output.write_text(page, encoding="utf-8")

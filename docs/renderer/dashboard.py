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
NATIVE_BRANCH = "vulkan-native"
RESEARCH_SNAPSHOT = "3508937b6b3f753b27856d7b743a1a99cb534178"
VULKAN_BASE = "712683f1d93733d9b0211f5e79afb27cc7f19fd8"
SNAPSHOT_URL = f"{REPO}/blob/{RESEARCH_SNAPSHOT}/docs/VULKAN_PROGRESS.md"
BRANCH_BASE = "9d07d8e4c57587dfcabf8cb5cd09fb721c439f1c"


def commit_count(revision, base):
    return int(subprocess.check_output(
        ["git", "rev-list", "--count", "--first-parent", f"{base}..{revision}"],
        cwd=HERE))


def inline(line, branch):
    """Only accept relative links to project files in the checklist."""
    def link(match):
        label, path = match.groups()
        url = urljoin(f"{REPO}/blob/{branch}/docs/", path)
        if not url.startswith(f"{REPO}/blob/{branch}/"):
            raise ValueError(f"Unexpected tracker link {path}")
        return f'<a href="{escape(url)}">{label}</a>'

    return re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, escape(line))


def render_rows(source, scores, view, heading, branch):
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
            f'<span>{"○" if mark == " " else "✓"}</span>{inline(text, branch)}</li>'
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
          <p>{inline(description, branch)}</p><ul>{items}</ul></details>""")
    return "\n".join(rows)


def render_view(source, revision, sequence, *, vulkan, native=False):
    renderer = "Vulkan" if vulkan else "DX12"
    branch = NATIVE_BRANCH if vulkan else "dx12-research"
    scores = read_scores(source, NATIVE_PHASES if native else PHASES)
    if native:
        done, total = totals(scores[:len(LEVEL_PHASES)])
        extra, count = totals(scores[len(LEVEL_PHASES):])
        history_link = (f'<a href="{REPO}/commits/{escape(revision)}/" '
                        f'title="First-parent commits since {VULKAN_BASE[:9]}. Each merge counts once.">'
                        f'{sequence} branch commits</a>')
        labels = dict(
            view="native", switch='<a class="switch" href="#research">Research tracker ↗</a>',
            title="Native Vulkan · Cordon", plan="VULKAN_REAL_LEVELS_PLAN.md", plan_label="Level plan",
            group="N0–N8 · Delivery", unit="Level checks",
            secondary=(f'<a href="{REPO}/releases/tag/vulkan-n7-vanilla-20261231">Download N7 preview · Windows x64 ↗</a><br>'
                       f'N9–N10 · {extra} of {count} follow-up checks<br>{history_link}'),
            note="N3, N5 and N7 are previews. N8 requires playable Cordon with the full agreed profile. "
                 "The ring excludes the second map and performance checks.",
            record="VULKAN_NATIVE_PROGRESS.md", record_label="Checklist", history="Tracker history",
            credit="Native tracker and dashboard by GPT-6.3 Astra (Codex)")
    else:
        done, total = totals(scores)
        if vulkan:
            secondary = (f'<a href="{SNAPSHOT_URL}">Original snapshot · 27 of 32 ↗</a><br>'
                         f'<a href="{REPO}/commits/{RESEARCH_SNAPSHOT}/" '
                         f'title="First-parent commits since {VULKAN_BASE[:9]} through {RESEARCH_SNAPSHOT[:9]}.">'
                         f'{commit_count(RESEARCH_SNAPSHOT, VULKAN_BASE)} original research commits</a>')
        else:
            secondary = (f'<a href="{REPO}/commits/{escape(revision)}/" '
                         f'title="First-parent commits since {BRANCH_BASE[:9]}. Each merge counts once.">'
                         f'{sequence} research commits</a>')
        labels = dict(
            view="research", switch='<a class="switch" href="#native">Native level tracker ↗</a>' if vulkan else "",
            title=f"R5 ({renderer}) research progress", plan=f"{renderer.upper()}_RESEARCH_PLAN.md", plan_label="Research plan",
            group="Overall", unit="Research milestones",
            secondary=secondary,
            note=f"All {total} research milestones count equally." + (
                " Each result must meet the criteria of each checklist it advances." if vulkan else ""),
            record=f"{renderer.upper()}_CHECKPOINT.md", record_label="Latest checkpoint", history="Checkpoint history",
            credit="Dashboard by GPT-6.3 Astra · Tracker by GPT-6.1 Terra and GPT-6.3 Astra (Codex)")
    summary = source.split("## How to read the chart", 1)[0].split("**Next up", 1)[1]
    next_up, status, evidence = ("**Next up" + summary).strip().split("\n\n")
    heading, task = next_up.split("** — ", 1)
    if not heading.startswith("**Next up") or not status:
        raise ValueError("Missing tracker summary")
    updated = source.split("**Updated ", 1)[1].split("**", 1)[0]
    rows = render_rows(source, scores, labels["view"], heading, branch)
    hdr = ""
    if native:
        # Keep post-parity work independent of all native and research totals.
        roadmap = (HERE.parent / "VULKAN_HDR_PROGRESS.md").read_text(encoding="utf-8")
        phases = read_scores(roadmap, ("HDR-1", "HDR-2"))
        completed, planned = totals(phases)
        checks = render_rows(roadmap, phases, "native", heading, branch)
        hdr = f"""<div class="row"><h2>Post-parity HDR</h2><p>{completed} of {planned} milestones · Tracked separately</p></div>
<section class="phases hdr">{checks}</section>
<p>Planned after gameplay and SDR visual parity. HDR work requires separate owner approval.</p>"""
    template = Template((HERE / "dashboard_view.html").read_text(encoding="utf-8"))
    return template.substitute(
        **labels, branch=branch,
        contributors="vulkan/" if vulkan else "",
        repo=REPO, docs=f"{REPO}/blob/{branch}/docs/", revision=escape(revision), short=escape(revision[:9]),
        updated=escape(updated), heading=escape(heading[2:]), task=inline(task, branch),
        status=inline(status, branch), evidence=inline(evidence, branch), done=done, total=total, percent=round(100*done/total),
        rows=rows, hdr=hdr)


def render(source, revision, vulkan=False):
    sequence = commit_count(revision, VULKAN_BASE if vulkan else BRANCH_BASE)
    if vulkan:
        native = (HERE.parent / "VULKAN_NATIVE_PROGRESS.md").read_text(encoding="utf-8")
        views = render_view(native, revision, sequence, vulkan=True, native=True)
        views += render_view(source, revision, sequence, vulkan=True)
        title = "R5 (Vulkan) · Native Cordon and research"
    else:
        views = render_view(source, revision, sequence, vulkan=False)
        title = "R5 (DX12) research"
    template = Template((HERE / "dashboard.html").read_text(encoding="utf-8"))
    return template.substitute(title=title, views=views, revision=escape(revision),
                               sequence=sequence)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("revision")
    parser.add_argument("--vulkan", action="store_true")
    args = parser.parse_args()
    checklist = "VULKAN_PROGRESS.md" if args.vulkan else "DX12_PROGRESS.md"
    page = render((HERE.parent / checklist).read_text(encoding="utf-8"), args.revision, args.vulkan)
    args.output.parent.mkdir(exist_ok=True, parents=True)
    args.output.write_text(page, encoding="utf-8")

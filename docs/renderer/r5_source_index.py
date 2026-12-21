#!/usr/bin/env python3
"""Generate docs/renderer/R5_SOURCE_INDEX.md: the R5 DX12 and R5 Vulkan source index.

Author: Claude Haiku 5.5 (claude-haiku-5-5). Stdlib only. Deterministic: no timestamps,
sorted paths, LF output. Read-only on both repositories (git --no-optional-locks, no writes).

Usage, from the repository root:
    python docs/renderer/r5_source_index.py          # regenerate the index
    python docs/renderer/r5_source_index.py --check  # exit 1 if the committed index is stale

Working set: git ls-files (tracked) plus git ls-files -o --exclude-standard (untracked,
not ignored), existing on disk. Candidates: any working-set file that is in
`git diff --name-only <merge-base>`, untracked, or carries a name or content marker.
Excluded candidates are counted with a reason; they are not listed as source.
"""
import os
import re
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIBLING = ROOT.parent / "OGSR-vulkan-research"
OUT = ROOT / "docs" / "renderer" / "R5_SOURCE_INDEX.md"
BASE_REF = "pip-dlssg"  # fork main branch, per the repository's git status
MAX_SCAN_BYTES = 2_000_000
SELF_FILES = {"docs/renderer/r5_source_index.py", "docs/renderer/R5_SOURCE_INDEX.md"}
TEST_HARNESS = {"tests/main.cpp", "tests/mini_test.h", "tests/test_env.h", "tests/run_tests.cmd"}
BYLINE = "**Author — Claude Haiku 5.5 (claude-haiku-5-5) · 21 December 2026**"

TEXT_EXT = {".h", ".hpp", ".hh", ".inl", ".cpp", ".cc", ".c", ".cmake", ".py", ".ps1",
            ".cmd", ".bat", ".hlsl", ".hlsli", ".md", ".txt", ".vs", ".ps", ".gs", ".cs", ".sh"}
DATA_EXT = {".json", ".imr", ".ltx", ".png", ".dds", ".jpg", ".bmp", ".tga", ".exe", ".dll",
            ".lib", ".pdb", ".obj", ".pyc", ".zip", ".7z", ".bin", ".log", ".csv", ".sha256",
            ".svg", ".html", ".xml", ".ppm", ".pdf", ".docx", ".ico"}
NAME_RE = re.compile(r"(r5|vk_|vulkan|nativevk|native|level_|dx12|n7_|n8_|yard)", re.I)
# Native-backend header names (Include/ and Layers/ level_, r5_, vk_ headers) are added per tree
# in scan_tree; engine-only level_* headers such as COMMON_AI/GRAPH/level_graph.h are not markers.
NATIVE_HEADER_RE = re.compile(r"^ogsr_engine/(?:Include|Layers)/(?:[^/]+/)*(?:level_|r5_|vk_)[^/]*\.h$")
CONTENT_BASE = (
    r"R5(?![0-9])|(?<![a-z0-9])r5[_A-Z]|\bnativevk\b|\bvk_[a-z]|\bVulkan\b|\bID3D12\b"
    r"|\bD3D12\b|\bnative12\b|\bDX12_NATIVE\b|\bN8_|\bN7_|\bN[0-9] M[0-9]")
# R4 reference diagnostics (parity probes that compare against R4, not R5 source).
R4_DIAG_RE = re.compile(r"r4dump|R4DUMP|r4_attachment_dump|r4_draw_capture")
NAME_OK_DIRS = ("ogsr_engine/Include/", "ogsr_engine/Layers/", "tests/", "tools/", "docs/renderer/")

SHADER_EXT = {".vert", ".frag", ".comp", ".glsl", ".hlsl", ".hlsli", ".vs", ".ps", ".gs"}
RESEARCH = ("tools/renderer_research/", "tools/dx12_research/", "tools/vulkan_research/", "tools/velocity_fixture/")
SECTION_ORDER = ["runtime", "shaders", "interfaces", "bridges", "integration",
                 "tests", "research", "support", "docs"]
SECTION_TITLE = {
    "runtime": "Runtime (native backend files)",
    "shaders": "Shader sources and embedded shader headers",
    "interfaces": "Shared interfaces (ogsr_engine/Include)",
    "bridges": "Bridges (R4 host to native)",
    "integration": "Engine integration (other engine files)",
    "tests": "Tests",
    "research": "Research tools",
    "support": "Related renderer changes (possible dependencies)",
    "docs": "Docs (navigation only, not source)",
}
BACKENDS = [("DX12", "R5 DX12 (primary repo)"), ("Vulkan", "R5 Vulkan (sibling repo)")]


def git(repo, *args):
    res = subprocess.run(["git", "--no-optional-locks", "-C", str(repo), *args],
                         capture_output=True, check=True)
    return res.stdout.decode("utf-8", "replace")


def git_z(repo, *args):
    return [p for p in git(repo, *args).split("\0") if p]


def read_text(path):
    try:
        if path.stat().st_size > MAX_SCAN_BYTES:
            return ""
        return path.read_bytes().decode("utf-8", "replace")
    except OSError:
        return ""


def exclusion(rel):
    """Return a reason string when a candidate is not R5 source, else None."""
    if rel in SELF_FILES:
        return "this index and its generator (tooling, not indexed)"
    if rel.startswith(("3rd_party/", "ogsr_engine/LuaJIT/", "ogsr_engine/Luabind/")):
        return "vendor (3rd_party, LuaJIT, Luabind)"
    if rel.startswith("Game/"):
        return "game data (renderer shaders here are R4 or PiP, not R5)"
    if "/evidence/" in rel or "/captures/" in rel:
        return "evidence or capture data"
    if "__pycache__/" in rel:
        return "build or cache output"
    base = os.path.basename(rel).lower()
    if base in {".gitattributes", ".gitignore"} or base.endswith(".fixture"):
        return "metadata or fixture data"
    if base.startswith("imgui") or base == "stratum2_bold.hpp":
        return "vendor (imgui, font)"
    if os.path.splitext(rel)[1].lower() in DATA_EXT:
        return "binary or data output"
    if is_doc(rel) and not (rel.startswith("docs/renderer/") or base.startswith(("dx12_", "n8_"))
                            or rel == "CLAUDE.md"):
        return "docs outside R5 scope"
    return None


def is_doc(rel):
    return rel.startswith(("docs/", ".github/")) or (rel.endswith(".md") and "/" not in rel)


def subsystem(rel):
    base = os.path.basename(rel)
    if base.endswith(".md") or (base.endswith(".txt") and base != "CMakeLists.txt"):
        return "docs"
    if Path(rel).suffix in SHADER_EXT:
        return "shaders"
    if rel.startswith("tools/renderer_research/nativevk/game/") and base.endswith((".cpp", ".h", ".inl")):
        return "runtime"
    if rel.startswith("tests/"):
        return "tests"
    if rel.startswith("tools/"):
        return "research"
    if is_doc(rel):
        return "docs"
    if base.endswith("_shader.h"):
        return "shaders"
    if rel.startswith("ogsr_engine/Include/"):
        return "interfaces"
    if "xrRenderPC_R4/" in rel and "bridge" in base.lower():
        return "bridges"
    if ("xrRenderDX10/" in rel or "xrRenderPC_R4/" in rel) and re.match(r"(r5_|vk_|level_|cordon_)", base):
        return "runtime"
    return "integration"


def diff_added_lines(repo, base):
    """Map path -> added lines in `git diff base` (code paths only), so markers in changed lines count."""
    added = defaultdict(list)
    cur = None
    text = git(repo, "diff", "-U0", "--no-color", base, "--", "ogsr_engine", "tests", "tools")
    for line in text.split("\n"):
        if line.startswith("+++ "):
            cur = line[6:] if line.startswith("+++ b/") else None
        elif line.startswith("+") and not line.startswith("+++") and cur:
            added[cur].append(line[1:])
    return added


def scan_tree(label, repo):
    """Return (rows, excluded Counter, diff-only list, R4-diagnostic list, info) for one tree."""
    tracked = git_z(repo, "ls-files", "-z")
    untracked = set(git_z(repo, "ls-files", "-o", "--exclude-standard", "-z"))
    base = git(repo, "merge-base", "HEAD", BASE_REF).strip()
    in_diff = set(git_z(repo, "diff", "--name-only", "-z", base))
    added = diff_added_lines(repo, base)
    working = sorted({p for p in tracked} | untracked)
    headers = sorted({os.path.basename(p) for p in working if NATIVE_HEADER_RE.match(p)})
    content_re = re.compile(CONTENT_BASE + r"|#include\s*[<\"](?:[^\"<>]*/)?(?:"
                            + "|".join(re.escape(h) for h in headers) + r")[\">]")
    rows, excluded, diff_only, r4_diag = {}, Counter(), [], []
    for rel in working:
        path = repo / rel
        if not path.is_file():
            continue
        reason = exclusion(rel)
        ext = os.path.splitext(rel)[1].lower()
        marks = set()
        if rel.startswith(RESEARCH) and (ext in TEXT_EXT | SHADER_EXT | {".lua", ".inl"}):
            marks.add("research")
        if rel.startswith(("ogsr_engine/Include/cordon_", "ogsr_engine/Layers/xrRenderPC_R4/cordon_", "tests/test_cordon_", "tests/test_r4_surface_texture_layout.")):
            marks.add("fixture")
        if NAME_RE.search(rel):
            marks.add("name")
        if rel in TEST_HARNESS:
            marks.add("harness")  # shared runner for the R5 unit tests
        # Content is read only for files that could be R5 source (skips Game/, vendor, data).
        if reason is None and (ext in TEXT_EXT or os.path.basename(rel) == "CMakeLists.txt") \
                and content_re.search(read_text(path)):
            marks.add("content")
        if not marks and rel not in in_diff and rel not in untracked:
            continue  # not an R5 candidate at all
        if reason is None and marks:
            if marks == {"name"} and not rel.startswith(NAME_OK_DIRS):
                reason = "name-only match outside renderer dirs (game code)"
        # Changed lines of a file with no marker in its current content still count.
        if reason is None and not marks and rel in added:
            hunk = "\n".join(added[rel])
            if content_re.search(hunk):
                marks.add("diff")
            elif R4_DIAG_RE.search(hunk):
                r4_diag.append(rel)
                excluded["R4 reference diagnostics (r4dump probes, not R5)"] += 1
                continue
        if reason is not None:
            excluded[reason] += 1
            continue
        if not marks and rel.startswith("ogsr_engine/Layers/") and ext in TEXT_EXT:
            marks.add("related")
        if not marks:
            diff_only.append(rel)
            excluded["in diff or untracked, no R5 marker"] += 1
            continue
        rows[rel] = {"section": "support" if marks == {"related"} else subsystem(rel), "marks": sorted(marks),
                     "diff": rel in in_diff, "untracked": rel in untracked}
    head = git(repo, "rev-parse", "--abbrev-ref", "HEAD").strip()
    head_sha = git(repo, "rev-parse", "--short", "HEAD").strip()
    info = {"branch": head, "head": head_sha, "base": base[:12], "tracked": len(tracked),
            "untracked": len(untracked), "diff": len(in_diff)}
    return rows, excluded, diff_only, r4_diag, info


def dir_key(rel):
    return rel.rsplit("/", 1)[0] if "/" in rel else "."


def render(trees):
    out = []
    w = out.append
    w("# R5 source index: DX12 and Vulkan")
    w("")
    w(BYLINE)
    w("**Coverage and classification updates — GPT-6.3 Astra (Codex) · 21 December 2026**")
    w("")
    w("Generated by `docs/renderer/r5_source_index.py` (stdlib Python, no model reads). "
      "Regenerate with `python docs/renderer/r5_source_index.py`; check with `--check`.")
    w("")
    w("## Snapshot and scope")
    w("")
    for backend, title in BACKENDS:
        t = trees[backend]
        info = t["info"]
        w(f"- **{title}**: repo `{info['repo']}`, branch `{info['branch']}`, HEAD `{info['head']}`, "
          f"merge base with `{BASE_REF}` `{info['base']}`.")
    w("- Each checkout includes tracked and non-ignored untracked files present on disk. "
      "The generator scans renderer filenames, native header includes, backend symbols and changed lines. "
      "It also includes Cordon fixtures and source files in the renderer research and velocity fixture directories.")
    w("- Vulkan game code under nativevk/game is runtime. Standalone shaders and embedded shader headers are grouped together. "
      "Unmarked changes under ogsr_engine/Layers are possible dependencies, kept separate for review.")
    w("- Vendor code, Game data, evidence, binaries and reference-only R4 probes are excluded. "
      "See Gaps for other changed paths without a match.")
    w("- Path style: repo-relative to each repository. Vulkan paths are relative to the sibling "
      "checkout `../OGSR-vulkan-research`, read-only. Vulkan research files that sit in the DX12 "
      "tree (`tools/vulkan_research`) are listed under DX12 research.")
    w("")
    w("## Counts")
    w("")
    w("| Backend | Runtime | Shaders | Interfaces | Bridges | Integration | Tests | Research | Related | Docs | Total |")
    w("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for backend, title in BACKENDS:
        rows = trees[backend]["rows"]
        c = Counter(r["section"] for r in rows.values())
        cells = [str(c.get(s, 0)) for s in SECTION_ORDER]
        w(f"| {backend} | " + " | ".join(cells) + f" | {len(rows)} |")
    w("")
    w("Counts are of listed files only. Excluded candidates are counted in Gaps.")
    w("")
    w("## Navigation")
    w("")
    for backend, title in BACKENDS:
        w(f"- {backend}: " + ", ".join(f"[{SECTION_TITLE[s]}](#{anchor(backend, s)})"
                                       for s in SECTION_ORDER))
    w("")
    for backend, title in BACKENDS:
        t = trees[backend]
        w(f"## {title}")
        w("")
        for s in SECTION_ORDER:
            items = sorted((p, r) for p, r in t["rows"].items() if r["section"] == s)
            w(f'<a id="{anchor(backend, s)}"></a>')
            w(f"### {SECTION_TITLE[s]}")
            w("")
            if not items:
                w("_None in this tree._")
                w("")
                continue
            by_dir = defaultdict(list)
            for p, r in items:
                by_dir[dir_key(p)].append((p, r))
            for d in sorted(by_dir):
                w(f"#### `{d}` ({len(by_dir[d])})")
                w("")
                for p, r in by_dir[d]:
                    suffix = " (untracked)" if r["untracked"] else ""
                    w(f"- `{p}`{suffix}")
                w("")
    w("## Gaps and exclusions")
    w("")
    for backend, title in BACKENDS:
        t = trees[backend]
        w(f"### {title}")
        w("")
        w("| Excluded reason | Count |")
        w("|---|---:|")
        for reason, n in sorted(t["excluded"].items(), key=lambda kv: (-kv[1], kv[0])):
            w(f"| {reason} | {n} |")
        w("")
        for label, key in (("Diff or untracked files without an R5 marker, in current content or changed lines (excluded):", "diff_only"),
                           ("R4 reference diagnostics in the diff (excluded from R5 source):", "r4_diag")):
            if t[key]:
                w(label)
                w("")
                for p in sorted(t[key]):
                    w(f"- `{p}`")
                w("")
    w("## Refresh and verification")
    w("")
    w("- Refresh: `python docs/renderer/r5_source_index.py` from the repository root. "
      "Rerun after any commit, checkout or rebase. `--check` exits 1 when this file is stale.")
    w("- Verification run by the generator: every listed path exists on disk, and the path bullets in each backend section equal the listed row count.")
    w("- Known limits: the classifier is a marker heuristic. A file without a marker but with "
      "an R5 role may be missed. Extend `scan_tree` or `CONTENT_BASE` and rerun.")
    w("")
    return "\n".join(out)


def anchor(backend, section):
    return f"{backend.lower()}-{section}"


def build():
    trees = {}
    for backend, repo in (("DX12", ROOT), ("Vulkan", SIBLING)):
        if not (repo / ".git").exists():
            raise SystemExit(f"missing repository: {repo}")
        rows, excluded, diff_only, r4_diag, info = scan_tree(backend, repo)
        info["repo"] = repo.name
        trees[backend] = {"rows": rows, "excluded": excluded, "diff_only": diff_only,
                          "r4_diag": r4_diag, "info": info}
    for backend, t in trees.items():
        for p in t["rows"]:
            repo = ROOT if backend == "DX12" else SIBLING
            if not (repo / p).is_file():
                raise SystemExit(f"listed path missing: {backend} {p}")
    return trees


def verify_listing(text, trees):
    """Count path bullets per backend section against the scanned rows."""
    for backend, title in BACKENDS:
        start = text.index(f"## {title}\n")
        end = text.index("\n## ", start + 1)
        bullets = re.findall(r"^- `([^`]+)`", text[start:end], re.M)
        if len(bullets) != len(trees[backend]["rows"]):
            raise SystemExit(f"{backend}: {len(bullets)} bullets, {len(trees[backend]['rows'])} rows")
        if len(set(bullets)) != len(bullets):
            raise SystemExit(f"{backend}: duplicate path bullets")


def main():
    trees = build()
    text = render(trees)
    verify_listing(text, trees)
    for backend, _ in BACKENDS:
        t = trees[backend]
        print(f"{backend}: listed {len(t['rows'])}, excluded {sum(t['excluded'].values())}, "
              f"working set tracked {t['info']['tracked']} untracked {t['info']['untracked']}, "
              f"diff {t['info']['diff']}")
    if "--check" in sys.argv:
        current = OUT.read_text(encoding="utf-8") if OUT.exists() else ""
        if current.replace("\r\n", "\n") != text:
            print("STALE: docs/renderer/R5_SOURCE_INDEX.md differs from a fresh generation")
            return 1
        print("OK: index is current")
        return 0
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUT.relative_to(ROOT).as_posix()} ({text.count(chr(10))} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

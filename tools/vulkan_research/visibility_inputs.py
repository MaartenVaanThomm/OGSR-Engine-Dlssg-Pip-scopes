"""Freeze and verify the Phase 4.1 CPU visibility inputs for the Vulkan branch.

Author: Claude Sonnet 5.5 (Claude Code). The inputs, CPU oracle, geometry format
and tests were written by GPT-6.3 Astra and GPT-6.1 Terra (Codex) on dx12-research;
this script only copies them from published revision 70c6f65fe and checks them.

Commands (Python 3.10+, standard library only, no GPU, no game):

  freeze  OUT   Copy the published sources (git show, never the working tree),
                the three game captures and the evidence ledgers into OUT, run
                the Python tests there, rebuild every pinned input through the
                CPU oracle, write MANIFEST.json and mark files read-only.
  verify  OUT   Re-hash every file against MANIFEST.json and re-run the oracle.
  oracle  OUT NAME FILE
                Write the expected GPU output (R5MASK text, one mask row per leaf,
                then two BIN rows per group) for NAME = synthetic | swapped |
                L064 | L0192 | L0319 using only the CPU double-precision reference.
"""
import argparse
import csv
import hashlib
import json
import os
import stat
import subprocess
import sys
from pathlib import Path

REVISION = '70c6f65feae4c2e9bc2b581af22bc88d80e84de5'
CAPTURES = Path('E:/Build/r4-p4-bounds-d09e35240')
CASES = ('L064', 'L0192', 'L0319')
TREES = ('tools/renderer_research/overlap', 'tools/renderer_research/visibility')
DOCS = ('docs/renderer/evidence/2026-12-12-visibility.csv',
        'docs/renderer/evidence/2026-12-13-compute.csv',
        'docs/renderer/decisions/0017-visibility.md',
        'docs/renderer/PHASE_4.md',
        'docs/renderer/CONTRIBUTORS.md')
CAPTURE_FILES = ('game.log', 'run.json', 'summary.json',
                 'visibility/geometry.bin', 'visibility/input.json', 'visibility/reference.json')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def git(repo, *args):
    return subprocess.run(['git', '-C', str(repo), *args], check=True, capture_output=True).stdout


def repo_root():
    return Path(subprocess.run(['git', 'rev-parse', '--show-toplevel'], check=True, capture_output=True,
                               text=True, cwd=Path(__file__).parent).stdout.strip())


def load_compute(tree):
    """Import the frozen oracle, not any copy in a working tree."""
    sys.path.insert(0, str(tree / 'tools/renderer_research/overlap'))
    sys.dont_write_bytecode = True
    import compute
    assert Path(compute.__file__).resolve().is_relative_to(tree.resolve()), compute.__file__
    return compute


def expected_mask(compute, data):
    """CPU-only R5MASK text, matching the format documented in visibility/README.md."""
    rows = data['candidates']
    groups = (len(rows) + 63) // 64
    bits = {name: [compute.frustum.visible(r['bounds'], cam['view'], cam['projection']) for r in rows]
            for name, cam in data['views'].items()}
    lines = [f"R5MASK 1 {data['frame']} {len(rows)}"]
    lines += [f"{r['leaf']} {int(bits['pip'][i])} {int(bits['main'][i])}" for i, r in enumerate(rows)]
    for g in range(groups):
        for name in compute.VIEWS:
            ids = [rows[i]['leaf'] for i in range(g * 64, min(len(rows), (g + 1) * 64)) if bits[name][i]]
            lines.append(' '.join(['BIN', str(g), name, str(len(ids)), *map(str, ids)]))
    return '\n'.join(lines) + '\n'


def case_data(compute, tree, name):
    """Return (data, reference, geometry bytes) for a named case from frozen files only."""
    if name in ('synthetic', 'swapped'):
        data = compute.controls()
        blob = compute.candidates.geometry(data)
        if name == 'swapped':  # same exchange as run.ps1: swap the two 128-byte camera blocks
            data['views']['pip'], data['views']['main'] = data['views']['main'], data['views']['pip']
            blob = blob[:16] + blob[144:272] + blob[16:144] + blob[272:]
        return data, None, blob
    directory = tree / 'captures' / name / 'visibility'
    data, reference = compute.pinned(directory)
    return data, reference, (directory / 'geometry.bin').read_bytes()


def run_oracle(compute, tree):
    """Independent checks; raises on any mismatch. Returns per-case summary."""
    summary = {}
    for name in ('synthetic', 'swapped') + CASES:
        data, reference, geometry = case_data(compute, tree, name)
        text = expected_mask(compute, data)
        report = compute.swapped(text) if name == 'swapped' else compute.classify(data, reference, text)
        summary[name] = dict(frame=data['frame'], leaves=len(data['candidates']),
                             pip_visible=report['pip']['visible'], main_visible=report['main']['visible'],
                             mask_sha256=sha(text.encode('ascii')),
                             mask_crlf_sha256=sha(text.replace(chr(10), chr(13) + chr(10)).encode('ascii')),
                             geometry_sha256=sha(geometry))
    return summary


def check_controls_against_ledger(tree, summary):
    """The D3D11 ledger recorded geometry and mask hashes for the controls; compare the CPU side."""
    problems = []
    with (tree / 'docs/renderer/evidence/2026-12-13-compute.csv').open(encoding='utf-8-sig') as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        s = summary.get(row['run'])
        if not s:
            continue
        if row['geometry_sha256'] != s['geometry_sha256'] and row['run'] != 'swapped':
            problems.append(f"{row['run']} geometry hash differs from D3D11 ledger")
        # The D3D11 runner redirected stdout in PowerShell 7, which stores CRLF line ends.
        if row['mask_sha256'] != s['mask_crlf_sha256']:
            problems.append(f"{row['run']} {row['view']}: CPU-expected mask (CRLF) hash differs from D3D11 mask hash")
    return problems


def freeze(out):
    repo = repo_root()
    out = Path(out)
    if out.exists() and any(out.iterdir()):
        raise SystemExit(f'{out} is not empty; choose a new directory')
    out.mkdir(parents=True, exist_ok=True)
    tree = out / 'tree'
    for prefix in TREES:
        for name in git(repo, 'ls-tree', '-r', '--name-only', REVISION, prefix).decode().split('\n'):
            if name:
                target = tree / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(git(repo, 'show', f'{REVISION}:{name}'))
    for name in DOCS:
        target = tree / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(git(repo, 'show', f'{REVISION}:{name}'))
    for case in CASES:
        for name in CAPTURE_FILES:
            target = tree / 'captures' / case / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes((CAPTURES / case / name).read_bytes())
    compute = load_compute(tree)
    # Pinned load verifies input, geometry and reference hashes against the ledger.
    summary = run_oracle(compute, tree)
    # Control geometry via the published generator, as run.ps1 does.
    controls = tree / 'controls.bin'
    subprocess.run([sys.executable, '-B', str(tree / 'tools/renderer_research/overlap/compute.py'),
                    '--generate', str(controls)], check=True)
    assert sha(controls.read_bytes()) == summary['synthetic']['geometry_sha256']
    swapped = tree / 'swapped.bin'
    swapped.write_bytes(case_data(compute, tree, 'swapped')[2])
    assert sha(swapped.read_bytes()) == summary['swapped']['geometry_sha256']
    # Published tests, run in the frozen tree.
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE='1')
    test = subprocess.run([sys.executable, '-B', '-m', 'unittest', 'discover', '-s',
                           str(tree / 'tools/renderer_research/overlap')], capture_output=True, text=True, env=env)
    (out / 'unittest.log').write_text(test.stdout + test.stderr)
    problems = check_controls_against_ledger(tree, summary)
    for case in ('synthetic', 'swapped') + CASES:
        data, _, _ = case_data(compute, tree, case)
        text = expected_mask(compute, data)
        (tree / 'oracle').mkdir(exist_ok=True)
        (tree / 'oracle' / f'{case}.mask').write_text(text, encoding='ascii', newline='\n')
    manifest = dict(revision=REVISION, source_captures=str(CAPTURES), cases=summary,
                    unittest_returncode=test.returncode, ledger_notes=problems, files={})
    for p in sorted(tree.rglob('*')):
        if p.is_file():
            manifest['files'][p.relative_to(out).as_posix()] = sha(p.read_bytes())
    (out / 'MANIFEST.json').write_text(json.dumps(manifest, indent=2, sort_keys=True))
    for p in [*tree.rglob('*'), out / 'MANIFEST.json', out / 'unittest.log']:
        if p.is_file():
            p.chmod(stat.S_IREAD)
    print(json.dumps(dict(cases=summary, unittest_returncode=test.returncode, notes=problems), indent=2))
    return test.returncode


def verify(out):
    out = Path(out)
    manifest = json.loads((out / 'MANIFEST.json').read_text())
    bad = [n for n, h in manifest['files'].items() if sha((out / n).read_bytes()) != h]
    extra = sorted({p.relative_to(out).as_posix() for p in (out / 'tree').rglob('*') if p.is_file()}
                   - set(manifest['files']))
    if bad or extra:
        raise SystemExit(f'modified: {bad}, unexpected: {extra}')
    summary = run_oracle(load_compute(out / 'tree'), out / 'tree')
    if summary != manifest['cases']:
        raise SystemExit('oracle summary differs from manifest')
    print('verified', len(manifest['files']), 'files and', len(summary), 'cases')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='cmd', required=True)
    sub.add_parser('freeze').add_argument('out')
    sub.add_parser('verify').add_argument('out')
    o = sub.add_parser('oracle')
    o.add_argument('out')
    o.add_argument('name')
    o.add_argument('file')
    a = p.parse_args()
    if a.cmd == 'freeze':
        sys.exit(freeze(a.out))
    if a.cmd == 'verify':
        verify(a.out)
    else:
        tree = Path(a.out) / 'tree'
        data, _, _ = case_data(load_compute(tree), tree, a.name)
        Path(a.file).write_text(expected_mask(load_compute(tree), data), encoding='ascii', newline='\n')


if __name__ == '__main__':
    main()

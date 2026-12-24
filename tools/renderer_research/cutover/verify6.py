"""Judge one 2G + 2H matrix run set. Usage: verify6.py [candidate-dir] [prefix].

Author - GLM 5.3 Flash (worker Z, T3 Code) - 22 December 2026.
Launcher/judge fixes - Mistral 5 Flash (OpenCode) - 23 December 2026.

Defaults: candidate D:/N8M2/GH/cand1, prefix qz. Runs live under D:/m2r.
Verdicts go to D:/N8M2/verify6.txt; per-run tool output is retained beside the
run log. R5_M2R, R5_AUDIT_TOOL_DIR, R5_LEVEL_LIFE and R5_VERIFY6_OUT may override
those paths for offline fixture tests; defaults are unchanged.

Frozen-route gates: native cases 1, 4 and 9 require exact audit ACCEPT with CDB
reconciliation, route and exe identity; cases 1 and 4 also require debug ACCEPT.
Case 2 accepts as hybrid and rejects a native claim with native-claim. Case 3
accepts as R4. Case 5 requires NEGATIVE-OK for injected warning 9001.

Supplemental evidence, not a replacement for those gates: case 6 is interactive
UI with no route CSV; case 10 is the pinned no-focus resize replay with a
different route. They require launch-mode, exe, window/focus, supplemental CDB
and debug evidence; case 10 also requires the real level_life resize judge.
Case 4 is WM_CLOSE shutdown only, never reset evidence. Case 11 preserves the
old -r5_no_legacy probe as a log-judged negative. Cases 7/8 run the real
visibility comparator; its verdict is recorded, not gated. Paired visibility,
full-profile images and milestone acceptance remain separate.
"""
import hashlib
import json
import os
import re
import subprocess
import sys

cand = sys.argv[1] if len(sys.argv) > 1 else 'D:/N8M2/GH/cand1'
p = sys.argv[2] if len(sys.argv) > 2 else 'qz'
R = os.environ.get('R5_M2R', 'D:/m2r')
TOOL_DIR = os.environ.get(
    'R5_AUDIT_TOOL_DIR',
    'E:/Programming Projects/OGSR-dx12-native-level/tools/renderer_research/audit')
AUDIT = TOOL_DIR + '/r5audit_check.py'
DEBUG = TOOL_DIR + '/debug_layer_check.py'
VIS = TOOL_DIR + '/vis_compare.py'
RECONCILE = TOOL_DIR + '/reconcile.py'
LIFE = os.environ.get('R5_LEVEL_LIFE', TOOL_DIR + '/../level_life/level_life.py')
OUT_FILE = os.environ.get('R5_VERIFY6_OUT', 'D:/N8M2/verify6.txt')
TOOLS = 'rtsshooks64.dll:ClearRenderTargetView,nvapi64_impl.dll:CreateBuffer'
EXE = cand + '/xrEngine.exe'
NOFOCUS_SHA = '9E4D4237395A50FA354E42020E9D51E98EB1670A173DD4ACDC6773C9C4030C6C'
OUT = []
bad = []
_reconcile_module = None
_exe_sha = None


def need(ok, what):
    line = ('PASS ' if ok else 'FAIL ') + what
    print(line)
    OUT.append(line)
    if not ok:
        bad.append(what)


def note(what):
    print(what)
    OUT.append(what)


def run_dir(run):
    return f'{R}/{p}{run}'


def read(run, name='game.log'):
    try:
        with open(f'{run_dir(run)}/{name}', errors='replace') as f:
            return f.read()
    except OSError:
        return ''


def sha(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def candidate_sha():
    global _exe_sha
    if _exe_sha is None:
        _exe_sha = sha(EXE)
    return _exe_sha


def route(run):
    try:
        found = sorted(n for n in os.listdir(run_dir(run)) if n.endswith('.route.csv'))
    except OSError:
        return None
    return f'{run_dir(run)}/{found[0]}' if len(found) == 1 else None


def run_command(run, tag, cmd):
    try:
        completed = subprocess.run(cmd, capture_output=True, text=True)
        out = completed.stdout + completed.stderr
        rc = completed.returncode
    except (OSError, subprocess.SubprocessError) as exc:
        out = str(exc)
        rc = 2
    try:
        with open(f'{run_dir(run)}/{tag}.txt', 'w') as f:
            f.write(out)
    except OSError as exc:
        need(False, f'{p}{run} {tag}: cannot retain output: {exc}')
    return rc, out


def report_from(out):
    try:
        value = json.JSONDecoder().raw_decode(out[out.index('{'):])[0]
        return value if isinstance(value, dict) else None
    except (ValueError, json.JSONDecodeError):
        return None


def run_tool(run, tool, args, tag, expected, needle=''):
    log = f'{run_dir(run)}/game.log'
    rc, out = run_command(run, tag, [sys.executable, '-B', tool, '--log', log] + args)
    report = report_from(out)
    verdict = report.get('verdict', 'NO-JSON') if report else 'NO-JSON'
    failures = report.get('failures', []) if report else []
    text = ' | '.join(str(item) for item in failures)
    if expected == 'ACCEPT':
        ok = rc == 0 and verdict == 'ACCEPT'
    elif expected == 'REJECT':
        ok = rc == 1 and verdict == 'REJECT' and needle in text
    elif expected == 'NEGATIVE-OK':
        ok = rc == 0 and verdict == 'NEGATIVE-OK'
    else:
        raise ValueError('unknown expected verdict ' + expected)
    last = out.strip().splitlines()[-1] if out.strip() else 'no output'
    need(ok, f'{p}{run} {tag}: {verdict} rc={rc} {last}'
         + (f' :: {text[:150]}' if text else ''))
    return report


def audit_args(run, expect, reconcile=True):
    args = ['--expect', expect, '--exe', EXE]
    route_path = route(run)
    if route_path:
        args += ['--route', route_path]
    if reconcile:
        args += ['--reconcile', f'{run_dir(run)}/cdb.log']
    else:
        args += ['--exit', f'{run_dir(run)}/exit.txt']
    return args


def reconcile_module():
    global _reconcile_module
    if _reconcile_module is None:
        import importlib.util
        spec = importlib.util.spec_from_file_location('verify6_reconcile', RECONCILE)
        if spec is None or spec.loader is None:
            raise ImportError(RECONCILE)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        _reconcile_module = module
    return _reconcile_module


def check_exe_record(run):
    try:
        records = json.loads(read(run, 'hashes.json'))
        if isinstance(records, dict):
            records = [records]
        expected = candidate_sha().lower()
        ok = any(str(item.get('Path', '')).lower().endswith('xrengine.exe')
                 and str(item.get('Hash', '')).lower() == expected for item in records)
    except (OSError, ValueError, TypeError, AttributeError):
        ok = False
    need(ok, f'{p}{run} staged exe identity')


def check_window(run, require_window=True):
    lines = read(run, 'window.txt').splitlines()
    before = next((line for line in lines if line.startswith('foreground_before=')), '')
    after = next((line for line in lines if line.startswith('foreground_after=')), '')
    target_line = next((line for line in lines if line.startswith('target_position=')), '')
    first = next((line for line in lines if line.startswith('window_first_seen=')), '')
    changes = [line for line in lines if line.startswith('foreground_change=')]
    primary = [line for line in lines if line.startswith('moved from=0,0 ')]
    target = target_line[len('target_position='):].split(' ', 1)[0] if target_line else ''
    before_owner = before[len('foreground_before='):]
    after_owner = after[len('foreground_after='):].split(' timeout=', 1)[0]
    ok = bool(before and after and before_owner == after_owner and not changes and not primary)
    if require_window:
        ok = ok and bool(target and first and f'rect={target},' in first)
    need(ok, f'{p}{run} direct-monitor/stable-foreground evidence')
    if not ok:
        note(f'WINDOW {p}{run}: ' + ' | '.join(lines[:20]))


def check_launch_mode(run, interactive, reset):
    expected = f'interactive={interactive} nofocus_reset={reset}'
    need(read(run, 'launch_mode.txt').strip() == expected,
         f'{p}{run} launch mode {expected}')


def check_supplemental_cdb(run):
    try:
        ext = reconcile_module().parse_cdb(read(run, 'cdb.log'))
        ok = bool(ext['armed'] and ext['on12_create'] == 0 and ext['d3d11_create'] == 0
                  and ext['exit'] == [0] and ext['av'] == 0
                  and ext['tail'] == [(0, 0)] and not ext['tail_calls'])
        with open(f'{run_dir(run)}/supplemental-cdb.json', 'w') as f:
            json.dump(ext, f, indent=2)
    except (OSError, ValueError, TypeError, KeyError, ImportError) as exc:
        ok = False
        ext = {'error': str(exc)}
    need(ok, f'{p}{run} supplemental CDB zero-create/clean-exit/tail (not full audit reconciliation)')


def check_close(run):
    text = read(run, 'close.txt')
    match = re.search(r'wm_close_sent=(\S+) at=([0-9.]+)s', text)
    need(bool(match and match.group(1) == 'True'),
         f'{p}{run} WM_CLOSE requested before exit (shutdown only)')


def check_interactive(run):
    args = read(run, 'args.txt')
    log = read(run)
    need('-n7_interactive' in args and '-start ' in args and '-immersion_' not in args,
         f'{p}{run} interactive arguments omit every immersion flag')
    need(bool(re.search(r'R5NATIVE active=.*\bmode=native\b', log))
         and 'LEVELUI ' in log and 'LEVELUI error' not in log,
         f'{p}{run} native interactive UI rows (supplemental, no frozen-route claim)')


def check_lifecycle(run):
    fixture = f'{run_dir(run)}/n5-nofocus-window.imr'
    try:
        identity = sha(fixture).upper() == NOFOCUS_SHA
    except OSError:
        identity = False
    need(identity, f'{p}{run} pinned no-input/no-activation replay identity')
    args = read(run, 'args.txt')
    need('-immersion_replay immersion_replay\\n5-nofocus-window.imr' in args
         and '-immersion_sim' not in args and '-immersion_reference' not in args,
         f'{p}{run} lifecycle arguments use only the pinned replay')
    output = f'{run_dir(run)}/level-life.json'
    rc, out = run_command(run, 'level-life', [
        sys.executable, '-B', LIFE, '--log', f'{run_dir(run)}/game.log',
        '--cycles', '1', '--resizes', '1280x720,1280x720,2560x1440,2560x1440',
        '--output', output])
    report = report_from(out)
    need(rc == 0 and bool(report) and report.get('status') == 'pass',
         f'{p}{run} level_life console resize/reset pairs (supplemental route)')


def check_old_probe(run):
    log = read(run)
    need('R5AUDIT stop ' in log and 'R5NATIVE active=' not in log
         and 'R5NATIVE end ' not in log and 'R5AUDIT end ' not in log,
         f'{p}{run} old -r5_no_legacy probe stopped before native activation (exit code not used)')


def check_visibility():
    rc, out = run_command('8', 'visibility', [
        sys.executable, '-B', VIS,
        '--r4', f'{run_dir("7")}/game.log', '--hybrid', f'{run_dir("8")}/game.log',
        '--expect-views', '288'])
    report = report_from(out)
    common = report.get('common') if report else None
    complete = bool(report and rc in (0, 1) and common == 288
                    and report.get('r4_only') == 0 and report.get('hybrid_only') == 0
                    and not report.get('negative_run'))
    need(complete, f'{p}7/{p}8 real visibility comparator completed with 288 paired views')
    verdict = ('DIFFERENT' if report and report.get('errors') else
               'EQUAL' if report else 'NO-JSON')
    note(f'VISIBILITY ordinary R4-vs-native verdict={verdict} common={common} '
         '(recorded, not gated; expected DIFFERENT)')
    note('NOTE paired R4-repeat/omission visibility and full-profile image checks remain separate')


def main():
    exe_sha = None
    try:
        exe_sha = candidate_sha()
        need(True, 'candidate exe exists')
    except OSError:
        need(False, 'candidate exe exists')
    note(f'exe sha256 {exe_sha}' if exe_sha else 'exe missing')

    for case in tuple('12345678') + ('9', '10', '11'):
        check_exe_record(case)
        check_window(case, require_window=case != '11')

    # Frozen-route native positives. Case 6 and case 10 are deliberately absent.
    for case, dbg in (('1', True), ('4', True), ('9', False)):
        run_tool(case, AUDIT, audit_args(case, 'native'), 'audit', 'ACCEPT')
        if dbg:
            run_tool(case, DEBUG, ['--retain', f'{run_dir(case)}/retained'], 'debug', 'ACCEPT')

    # Hybrid negative: exact ACCEPT as hybrid, exact REJECT with native-claim as native.
    hyb = audit_args('2', 'hybrid')
    run_tool('2', AUDIT, hyb, 'audit', 'ACCEPT')
    native_args = audit_args('2', 'native')
    run_tool('2', AUDIT, native_args, 'neg_native', 'REJECT', 'native-claim')

    run_tool('3', AUDIT, audit_args('3', 'r4', reconcile=False) + ['--allow-tools', TOOLS],
             'audit', 'ACCEPT')

    run_tool('5', DEBUG, ['--negative', '--inject', '9001',
                          '--retain', f'{run_dir("5")}/retained'], 'debug', 'NEGATIVE-OK')
    positive = read('1')
    need(bool(positive) and 'id=9001' not in positive, f'{p}1 no injected id 9001')

    check_close('4')
    end = re.findall(r'R5NATIVE end presents=(\d+) retired=(\d+)', read('4'))
    need(len(end) == 1 and end[0][0] == end[0][1] and int(end[0][0]) > 0,
         f'{p}4 shutdown end {end}')

    # Supplemental interactive UI: no frozen-route audit claim.
    check_launch_mode('6', 'True', 'False')
    check_interactive('6')
    check_supplemental_cdb('6')
    run_tool('6', DEBUG, ['--retain', f'{run_dir("6")}/retained'], 'debug', 'ACCEPT')
    note('NOTE case 6 is supplemental interactive UI evidence; it has no route CSV and is not a native audit ACCEPT')

    # Supplemental no-focus lifecycle: real resize judge, not WM_CLOSE and not frozen-route audit.
    check_launch_mode('10', 'False', 'True')
    check_lifecycle('10')
    check_supplemental_cdb('10')
    run_tool('10', DEBUG, ['--retain', f'{run_dir("10")}/retained'], 'debug', 'ACCEPT')
    note('NOTE case 10 uses a different replay/route and is not a frozen-route native audit ACCEPT')

    check_old_probe('11')
    note('NOTE case 11 is the preserved old CPU-probe negative; its exit code is not acceptance evidence')

    check_visibility()

    with open(OUT_FILE, 'w') as f:
        f.write('\n'.join(OUT) + '\n')
    print(('%d FAIL' % len(bad)) if bad else 'CHECKS-PASS (not milestone acceptance)')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()

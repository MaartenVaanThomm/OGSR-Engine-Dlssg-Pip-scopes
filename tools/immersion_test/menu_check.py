#!/usr/bin/env python3
"""Attachment menu replay checks.

Usage: menu_check.py <run dir> [<reference run dir>] --out <dir>
Python 3 standard library only, plus ffmpeg/ffprobe for stills and comparison video.
Reuses analyze.load (CSV/video/flash alignment) and analyze helpers.

Exit codes:
  0 = all scenario rule checks PASS and every finding verdict is 'not reproduced' (both runs when a reference run is given)
  1 = a precondition/rule check FAILS or a finding verdict is 'reproduced'/'inconclusive' (summary/stills/video still written)
  2 = structural input error (missing files, empty CSV, missing columns, missing required markers)
"""
import argparse
import bisect
import csv
import json
import math
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import analyze  # noqa: E402

HUD_ANGLES = ['hud_yaw', 'hud_pitch', 'hud_roll']
HUD_POS = ['hud_x', 'hud_y', 'hud_z']
HUD_COLS = HUD_ANGLES + HUD_POS
TRACKED_CHANGE_COLS = ['active_section', 'scope_section', 'addon_flags', 'inv_count']
SHOT_DELAYS = (50, 150, 250, 400, 900)

REQUIRED_COLS = [
    'frame', 't_ms', 'dt', 'zoom', 'ui_menu', 'marker', 'cam_yaw', 'cam_pitch',
    'ammo', 'active_section', 'scope_section', 'addon_flags', 'inv_count',
    'shot_yaw_err', 'shot_pitch_err', 'cam_y.out',
] + HUD_COLS

# Thresholds fixed up front; never loosen to force a pass.
SMOKE_MOVE_ANGLE = 0.05
SMOKE_MOVE_POS = 0.01
SMOKE_RET_ANGLE = 0.01
SMOKE_RET_POS = 0.005
BLOCKED_ZOOM_EPS = 0.001
B4_MIN_ERR_RAD = 0.01
B4_RATIO = 1.5
B4_MARGIN_RAD = 0.002
B5_ANGLE_TOL = 0.02
B5_POS_TOL = 0.01
CTRL_ZOOM_MIN = 0.5
WALK_OPEN_MIN_PATH_M = 0.5
WALK_OPEN_MIN_SPEED_MPS = 0.4
SCENARIO_EXTRA_COLS = {'menu_walk': ['actor_x', 'actor_y', 'actor_z']}

INVENTORY_LISTING_NOTE = (
    'Exact item sections before/after are read from the appended inv_sections column (sorted section:count entries '
    'of inventory().m_all joined by ";") when the build has it. On runs without inv_sections, exact sections cannot be '
    'obtained from an existing engine console command, existing game.log lines or older CSV columns (g_spawn_to_inventory '
    'logs no item sections; only lua_help exists). inv_count alone cannot tell a lost scope from a duplicated weapon, and '
    'scope_section is CWeapon::GetScopeName() (set at construction from config scope_name; GA scope_respawn respawns a '
    'new variant weapon object whose own scope_name config differs).'
)

REQUIRED_MARKERS = {
    'menu_smoke': ['idle', 'open', 'held', 'closed'],
    'menu_toggle': ['idle', 'burst_start', 'burst_end'],
    'menu_walk': ['start', 'walk_before', 'sprint_before', 'walk_open', 'walk_open_late', 'walk_closed', 'stopped'],
    'menu_blocked': ['pre', 'open', 'presses_end', 'closed'],
    'menu_fire_after_close': ['idle'] + [f'{p}_{d}' for d in SHOT_DELAYS for p in ('open', 'close', 'shot')],
    'menu_ads_after_close': ['ctrl_start', 'ctrl_settled', 'ctrl_done', 'b5_open', 'b5_closed', 'b5_ads_start', 'b5_settled'],
    'menu_addon_basic': ['idle', 'scope_ready', 'scope_detached', 'scope_reattached', 'scope_closed',
                         'weapon_ready', 'sil_ready', 'sil_toggled_1', 'sil_toggled_2', 'end'],
    'menu_scope_swap': ['before', 'after_give', 'equipped', 'menu_open', 'pso_attached', 'kobra_selected',
                        'swapped', 'after_2s', 'after_close'],
    'menu_console': ['pre_console', 'console_open', 'key_held', 'key_released', 'console_closed'],
    'menu_swap_close_100ms': ['before', 'menu_open', 'kobra_selected', 'menu_closed_100', 'after_wait'],
    'menu_swap_back_to_pso': ['before', 'kobra_selected_1', 'after_first_swap', 'back_selected', 'after_back', 'closed_end'],
    'menu_swap_switch_weapon': ['abakan_pso_ready', 'ak_ready', 'kobra_selected', 'swap_started', 'weapon_switched', 'after_4s'],
}


class InputError(Exception):
    pass


def num(r, col):
    v = r.get(col)
    if v is None or v == '':
        raise InputError(f'empty numeric column {col} at row frame={r.get("frame")}')
    try:
        v = float(v)
    except ValueError as e:
        raise InputError(f'bad number in {col} at frame={r.get("frame")}: {v!r}') from e
    if not math.isfinite(v):
        raise InputError(f'non-finite number in {col} at frame={r.get("frame")}')
    return v


def iv(r, col):
    return int(round(num(r, col)))


def tms(r):
    return num(r, 't_ms')


def marker_tokens(r):
    return [m for m in (r.get('marker') or '').split('+') if m]


def parse_inv_sections(text):
    out = {}
    if not text:
        return out
    for part in text.split(';'):
        if ':' not in part:
            continue
        k, v = part.rsplit(':', 1)
        try:
            n = int(v)
        except ValueError:
            continue
        if n:
            out[k] = out.get(k, 0) + n
    return out


def clean_inv_dict(d):
    return {k: v for k, v in d.items() if v != 0}


def expected_scope_exchange_inv(inv0, removed_bag_sect, added_bag_sect, old_wpn_sect, new_wpn_sect):
    """After swap: removed_bag_sect left bag to weapon, added_bag_sect returned from weapon to bag."""
    exp = dict(inv0)
    exp[removed_bag_sect] = exp.get(removed_bag_sect, 0) - 1
    exp[added_bag_sect] = exp.get(added_bag_sect, 0) + 1
    if old_wpn_sect and new_wpn_sect and old_wpn_sect != new_wpn_sect:
        exp[old_wpn_sect] = exp.get(old_wpn_sect, 0) - 1
        exp[new_wpn_sect] = exp.get(new_wpn_sect, 0) + 1
    return clean_inv_dict(exp)


def inv_dict_diff(exp, got):
    keys = sorted(set(exp) | set(got))
    return {k: [exp.get(k, 0), got.get(k, 0)] for k in keys if exp.get(k, 0) != got.get(k, 0)}


def row_at(rows, marker):
    for r in rows:
        if marker in marker_tokens(r):
            return r
    raise InputError(f'missing marker row {marker}')


def in_win(rows, t0, t1):
    return [r for r in rows if t0 <= tms(r) <= t1]


def mean_col(rows, col):
    if not rows:
        return None
    return sum(num(r, col) for r in rows) / len(rows)


def fnum(v, nd=5):
    return 'n/a' if v is None else f'{v:.{nd}g}'


def col_changes(rows):
    out = []
    prev = None
    for r in rows:
        cur = {c: r.get(c, '') for c in TRACKED_CHANGE_COLS}
        if prev is not None:
            diff = {c: [prev[c], cur[c]] for c in TRACKED_CHANGE_COLS if cur[c] != prev[c]}
            if diff:
                out.append({'frame': r.get('frame'), 't_ms': r.get('t_ms'), 'marker': r.get('marker', ''), 'changes': diff})
        prev = cur
    return out


def check_rows(scenario, rows, meta):
    """Pure rule evaluation for one scenario on parsed rows. Returns dict."""
    if scenario not in REQUIRED_MARKERS:
        raise InputError(f'unknown menu scenario {scenario}')
    checks = []

    def add(name, ok, detail):
        checks.append({'name': name, 'pass': bool(ok), 'detail': detail})

    log_text = meta.get('_log_text', '')
    replay_errs = [l for l in log_text.splitlines() if 'immersion_replay: error' in l]
    has_done = 'immersion_replay: done' in log_text
    add('replay_done_and_no_replay_error', meta.get('exit_reason') == 'done' and has_done and not replay_errs,
        f'exit_reason={meta.get("exit_reason")} log_done={has_done} replay_error_lines={len(replay_errs)}')

    finding = None
    metrics = {}
    t_end = tms(rows[-1])

    if scenario == 'menu_smoke':
        r_open, r_held, r_closed = row_at(rows, 'open'), row_at(rows, 'held'), row_at(rows, 'closed')
        t_open, t_closed = tms(r_open), tms(r_closed)
        t_idle = tms(row_at(rows, 'idle'))
        idle_rows = [r for r in rows if t_idle <= tms(r) < t_open and num(r, 'ui_menu') == 0]
        open_rows = [r for r in rows if t_open <= tms(r) < t_closed and num(r, 'ui_menu') == 1]
        pre_ui_max = max(num(r, 'ui_menu') for r in rows if t_idle <= tms(r) < t_open)
        after_closed = [r for r in rows if tms(r) >= t_closed]
        post_ui_max = max(num(r, 'ui_menu') for r in after_closed) if after_closed else None
        add('ui_menu_0_to_1_to_0', num(r_held, 'ui_menu') == 1 and pre_ui_max == 0 and post_ui_max == 0 and bool(open_rows),
            f'pre_max={fnum(pre_ui_max)} held={fnum(num(r_held, "ui_menu"))} post_max={fnum(post_ui_max)} open_rows={len(open_rows)}')

        idle_mean = {c: mean_col(idle_rows, c) for c in HUD_COLS}
        idle_std = {}
        for c in HUD_COLS:
            vals = [num(r, c) for r in idle_rows]
            m = idle_mean[c]
            idle_std[c] = math.sqrt(sum((v - m) ** 2 for v in vals) / len(vals)) if m is not None and vals else None
        dev = {c: (max(abs(num(r, c) - idle_mean[c]) for r in open_rows) if open_rows and idle_mean[c] is not None else None)
               for c in HUD_COLS}
        post_win = [r for r in after_closed if tms(r) >= t_end - 500]
        post_mean = {c: mean_col(post_win, c) for c in HUD_COLS}
        ret_diff = {c: (post_mean[c] - idle_mean[c] if post_mean[c] is not None and idle_mean[c] is not None else None)
                    for c in HUD_COLS}
        max_ang_dev = max((dev[c] for c in HUD_ANGLES if dev[c] is not None), default=None)
        max_pos_dev = max((dev[c] for c in HUD_POS if dev[c] is not None), default=None)
        max_ang_ret = max((abs(ret_diff[c]) for c in HUD_ANGLES if ret_diff[c] is not None), default=None)
        max_pos_ret = max((abs(ret_diff[c]) for c in HUD_POS if ret_diff[c] is not None), default=None)
        add('hud_changes_while_open', max_ang_dev is not None and (max_ang_dev > SMOKE_MOVE_ANGLE or (max_pos_dev or 0) > SMOKE_MOVE_POS),
            f'max_angle_dev_rad={fnum(max_ang_dev)} (thr {SMOKE_MOVE_ANGLE}) max_pos_dev_m={fnum(max_pos_dev)} (thr {SMOKE_MOVE_POS})')
        add('hud_returns_to_idle', max_ang_ret is not None and max_ang_ret <= SMOKE_RET_ANGLE and max_pos_ret is not None and max_pos_ret <= SMOKE_RET_POS,
            f'last500ms_vs_idle max_angle_diff={fnum(max_ang_ret)} (thr {SMOKE_RET_ANGLE}) max_pos_diff={fnum(max_pos_ret)} (thr {SMOKE_RET_POS})')
        metrics['idle_mean'] = idle_mean
        metrics['idle_std'] = idle_std
        metrics['max_dev_while_open'] = dev
        metrics['post_close_minus_idle'] = ret_diff
        metrics['open_hud_ranges'] = {c: ([min(num(r, c) for r in open_rows), max(num(r, c) for r in open_rows)] if open_rows else None) for c in HUD_COLS}

    elif scenario == 'menu_toggle':
        ts, te = tms(row_at(rows, 'burst_start')), tms(row_at(rows, 'burst_end'))
        burst = in_win(rows, ts, te)
        ui_max = max(num(r, 'ui_menu') for r in burst) if burst else None
        b_tr = sum(1 for a, b in zip(burst, burst[1:]) if num(a, 'ui_menu') != num(b, 'ui_menu'))
        final = [r for r in rows if tms(r) >= t_end - 1000]
        f_tr = sum(1 for a, b in zip(final, final[1:]) if num(a, 'ui_menu') != num(b, 'ui_menu'))
        add('menu_opened_during_burst', ui_max is not None and ui_max >= 1, f'burst max ui_menu={fnum(ui_max)} transitions={b_tr}')
        add('ui_menu_stable_in_final_second', bool(final) and f_tr == 0,
            f'final 1000ms transitions={f_tr} final ui_menu={fnum(num(rows[-1], "ui_menu"))}')
        metrics.update(burst_max_ui_menu=ui_max, burst_ui_transitions=b_tr, final_ui_menu=num(rows[-1], 'ui_menu'), final_second_transitions=f_tr)

    elif scenario == 'menu_walk':
        t0, t1 = tms(row_at(rows, 'walk_open')), tms(row_at(rows, 'walk_open_late'))
        interior = [r for r in rows if t0 + 50 < tms(r) < t1 - 30]
        open_frac = (sum(1 for r in interior if num(r, 'ui_menu') == 1) / len(interior)) if interior else None
        add('menu_open_while_moving', open_frac is not None and open_frac == 1.0, f'interior rows={len(interior)} ui_menu==1 fraction={fnum(open_frac)}')

        def pos_stats(rs):
            if len(rs) < 2:
                return None, None, None
            pts = [(num(r, 'actor_x'), num(r, 'actor_z')) for r in rs]
            path = sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(pts, pts[1:]))
            dt_s = max(1e-6, (tms(rs[-1]) - tms(rs[0])) / 1000.0)
            net = math.hypot(pts[-1][0] - pts[0][0], pts[-1][1] - pts[0][1])
            return path, path / dt_s, net

        tw0, tw1 = tms(row_at(rows, 'walk_before')), tms(row_at(rows, 'sprint_before'))
        pre_rs = in_win(rows, tw0, tw1)
        open_rs = in_win(rows, t0, t1)
        ts = tms(row_at(rows, 'stopped'))
        stop_rs = [r for r in rows if tms(r) >= ts + 100]
        pre_path, pre_spd, pre_net = pos_stats(pre_rs)
        open_path, open_spd, open_net = pos_stats(open_rs)
        stop_path, stop_spd, stop_net = pos_stats(stop_rs)
        moved = (open_path is not None and open_spd is not None and stop_spd is not None
                 and open_path > WALK_OPEN_MIN_PATH_M and open_spd > max(WALK_OPEN_MIN_SPEED_MPS, 2.0 * stop_spd))
        add('actor_keeps_moving_with_menu_open', moved,
            f'actor position path open={fnum(open_path)} m (> {WALK_OPEN_MIN_PATH_M} m) speed={fnum(open_spd)} m/s (> {WALK_OPEN_MIN_SPEED_MPS} and > 2x stopped {fnum(stop_spd)} m/s); net open={fnum(open_net)} m; pre_walk path={fnum(pre_path)} m speed={fnum(pre_spd)} m/s; stopped path={fnum(stop_path)} m')
        metrics.update(open_path_m=open_path, open_speed_mps=open_spd, open_net_disp_m=open_net,
                       pre_walk_path_m=pre_path, pre_walk_speed_mps=pre_spd, stopped_path_m=stop_path, stopped_speed_mps=stop_spd,
                       open_cam_yaw_span=(max(num(r, 'cam_yaw') for r in open_rs) - min(num(r, 'cam_yaw') for r in open_rs)) if open_rs else None)

    elif scenario == 'menu_blocked':
        ro, rp, rc = row_at(rows, 'open'), row_at(rows, 'presses_end'), row_at(rows, 'closed')
        t0, tp, tc = tms(ro), tms(rp), tms(rc)
        win = in_win(rows, t0, tp)
        min_ui = min(num(r, 'ui_menu') for r in win) if win else None
        add('menu_open_during_presses', min_ui == 1, f'window rows={len(win)} min ui_menu={fnum(min_ui)}')
        a0 = iv(ro, 'ammo')
        av = [iv(r, 'ammo') for r in win]
        amin, amax = (min(av), max(av)) if av else (None, None)
        s0 = ro.get('active_section', '')
        secs = sorted({r.get('active_section', '') for r in win})
        z0 = num(ro, 'zoom')
        zmax_dev = max(abs(num(r, 'zoom') - z0) for r in win) if win else None
        add('ammo_unchanged', av and amin == a0 and amax == a0, f'ammo baseline={a0} min={amin} max={amax}')
        add('active_section_unchanged', len(secs) == 1 and secs[0] == s0, f'active_section baseline={s0!r} observed={secs}')
        add('zoom_unchanged', zmax_dev is not None and zmax_dev <= BLOCKED_ZOOM_EPS, f'zoom baseline={fnum(z0)} max|dev|={fnum(zmax_dev)} (eps {BLOCKED_ZOOM_EPS})')
        metrics.update(ammo_baseline=a0, ammo_min=amin, ammo_max=amax, active_section_baseline=s0,
                       active_sections_seen=secs, zoom_baseline=z0, zoom_max_abs_dev=zmax_dev,
                       inv_count_min=min(iv(r, 'inv_count') for r in win) if win else None,
                       inv_count_max=max(iv(r, 'inv_count') for r in win) if win else None)

    elif scenario == 'menu_fire_after_close':
        errs_mag, yaw_errs, pitch_errs, offsets = {}, {}, {}, {}
        menus_ok, shots_ok = [], []
        detail_menu, detail_ammo = [], []
        for d in SHOT_DELAYS:
            ro, rc, rs = row_at(rows, f'open_{d}'), row_at(rows, f'close_{d}'), row_at(rows, f'shot_{d}')
            tc, tsh = tms(rc), tms(rs)
            u_open = num(ro, 'ui_menu')
            u_between_max = max(num(r, 'ui_menu') for r in in_win(rows, tc, tsh))
            m_ok = u_open == 1 and u_between_max == 0
            menus_ok.append(m_ok)
            a_before = iv(rc, 'ammo')
            after = [iv(r, 'ammo') for r in in_win(rows, tsh, tsh + 200)]
            a_min = min(after) if after else None
            s_ok = a_min is not None and a_min <= a_before - 1
            shots_ok.append(s_ok)
            y, p = num(rs, 'shot_yaw_err'), num(rs, 'shot_pitch_err')
            errs_mag[str(d)] = math.hypot(y, p)
            yaw_errs[str(d)] = y
            pitch_errs[str(d)] = p
            offsets[str(d)] = tsh - tc
            detail_menu.append(f'{d}:u={int(u_open)}/{int(u_between_max)}')
            detail_ammo.append(f'{d}:{a_before}->{a_min}')
        add('menus_opened_and_closed_each_cycle', all(menus_ok), 'open_ui/between_ui ' + ' '.join(detail_menu))
        add('single_shot_fired_each_cycle', all(shots_ok), 'ammo close->min_after_200ms ' + ' '.join(detail_ammo))
        e900 = errs_mag['900']
        thr = max(B4_MIN_ERR_RAD, B4_RATIO * e900 + B4_MARGIN_RAD)
        e50, e150 = errs_mag['50'], errs_mag['150']
        if not (all(menus_ok) and all(shots_ok)):
            verdict = 'inconclusive'
        elif e50 > thr or e150 > thr:
            verdict = 'reproduced'
        else:
            verdict = 'not reproduced'
        finding = {'verdict': verdict, 'rule': f'reproduced if shot_50 or shot_150 hypot(shot_yaw_err,shot_pitch_err) > max({B4_MIN_ERR_RAD}, {B4_RATIO}*err_900 + {B4_MARGIN_RAD})={fnum(thr)} rad; not reproduced if all shots fired and below; inconclusive if preconditions fail',
                   'detail': 'err_mag rad by delay: ' + ', '.join(f'{d}ms={errs_mag[str(d)]:.5f}' for d in SHOT_DELAYS) + f' (threshold {thr:.5f} rad)'}
        metrics['shot_err_mag_rad'] = errs_mag
        metrics['shot_yaw_err'] = yaw_errs
        metrics['shot_pitch_err'] = pitch_errs
        metrics['csv_tms_after_close'] = offsets

    elif scenario == 'menu_ads_after_close':
        tc_s, tc_m = tms(row_at(rows, 'ctrl_settled')), tms(row_at(rows, 'ctrl_start'))
        tb_set, tb_ads = tms(row_at(rows, 'b5_settled')), tms(row_at(rows, 'b5_ads_start'))
        tb_open, tb_closed = tms(row_at(rows, 'b5_open')), tms(row_at(rows, 'b5_closed'))

        def aim_start_time(t0, t1):
            for i in range(1, len(rows)):
                ti = tms(rows[i])
                if t0 <= ti <= t1 and num(rows[i], 'zoom') - num(rows[i - 1], 'zoom') > 0.05:
                    return ti
            return None

        tc0 = aim_start_time(tc_m - 50, tc_s)
        tb0 = aim_start_time(tb_ads, tb_set)
        cw = in_win(rows, tc_s - 300, tc_s + 150)
        bw = in_win(rows, tb_set - 300, tb_set + 150)
        zc, zb = mean_col(cw, 'zoom'), mean_col(bw, 'zoom')
        c1 = zc is not None and zc > CTRL_ZOOM_MIN and tc0 is not None and tb0 is not None
        u_open_row = num(row_at(rows, 'b5_open'), 'ui_menu')
        c2 = u_open_row == 1
        u_close_max = max((num(r, 'ui_menu') for r in in_win(rows, tb_closed, tb_ads)), default=None)
        c3 = u_close_max is not None and u_close_max == 0
        add('control_aim_reaches_zoom', c1, f'control settled zoom mean={fnum(zc)} (min {CTRL_ZOOM_MIN}, n={len(cw)}) aim starts tc0={fnum(tc0)} tb0={fnum(tb0)}')
        add('menu_opened_and_closed_before_aim', c2 and c3, f'b5_open ui={int(u_open_row)} max ui in [closed,aim]={fnum(u_close_max)}')

        c_full_rows = []
        seen_full = False
        for r in rows:
            if tc0 is None or tms(r) < tc0:
                continue
            if num(r, 'zoom') >= 0.99:
                seen_full = True
                c_full_rows.append(r)
            elif seen_full:
                break
        ct = [tms(r) for r in c_full_rows]
        c_start_off = (ct[0] - tc0) if (len(ct) >= 2 and tc0 is not None) else None
        c_end_off = (ct[-1] - tc0) if (len(ct) >= 2 and tc0 is not None) else None
        hold = ([r for r in rows if tb0 is not None and c_start_off is not None and c_end_off is not None
                 and tb0 <= tms(r) <= tb_set + 150 and num(r, 'zoom') >= 0.99
                 and c_start_off <= (tms(r) - tb0) <= c_end_off]) if tb0 is not None else []
        ang_diffs, pos_diffs = [], []
        unmatched = 0
        for r in hold:
            target = tc0 + (tms(r) - tb0)
            j = bisect.bisect_left(ct, target)
            if j == 0 and j < len(ct) and ct[j] == target:
                cr0 = cr1 = c_full_rows[j]
            elif 0 < j < len(ct):
                cr0, cr1 = c_full_rows[j - 1], c_full_rows[j]
            else:
                unmatched += 1
                continue
            t0c, t1c = tms(cr0), tms(cr1)
            w = 0.0 if t1c <= t0c else (target - t0c) / (t1c - t0c)
            cz = num(cr0, 'zoom') + (num(cr1, 'zoom') - num(cr0, 'zoom')) * w
            if cz < 0.99:
                unmatched += 1
                continue
            ang_diffs.append(max(abs(num(r, c) - (num(cr0, c) + (num(cr1, c) - num(cr0, c)) * w)) for c in HUD_ANGLES))
            pos_diffs.append(max(abs(num(r, c) - (num(cr0, c) + (num(cr1, c) - num(cr0, c)) * w)) for c in HUD_POS))
        max_ang_d = max(ang_diffs) if ang_diffs else None
        max_pos_d = max(pos_diffs) if pos_diffs else None
        matched_ok = bool(hold) and len(ang_diffs) >= 10 and unmatched == 0 and max_ang_d is not None and max_pos_d is not None
        add('transition_compared_rows_matched', matched_ok,
            f'B5 hold rows with zoom>=0.99 inside control full-zoom span ({len(ang_diffs) + unmatched}): linearly interpolated {len(ang_diffs)}, unmatched: {unmatched}')
        if not (c1 and c2 and c3 and matched_ok):
            verdict = 'inconclusive'
        elif max_ang_d > B5_ANGLE_TOL or max_pos_d > B5_POS_TOL:
            verdict = 'reproduced'
        else:
            verdict = 'not reproduced'
        finding = {'verdict': verdict,
                   'rule': f'time-aligned to each aim start (first row with frame-to-frame zoom rise >0.05), over B5 hold rows with zoom>=0.99 inside overlap of both contiguous zoom>=0.99 spans relative to each aim start (control linearly interpolated in t_ms): max |hud angle diff| <= {B5_ANGLE_TOL} rad and max |hud pos diff| <= {B5_POS_TOL} m else finding reproduced; requires >=10 matched rows and 0 unmatched; verdict not reproduced passes, reproduced/inconclusive FAIL overall check',
                   'detail': f'max angle diff while zoom>=0.99={fnum(max_ang_d)} rad (tol {B5_ANGLE_TOL}), max pos diff={fnum(max_pos_d)} m (tol {B5_POS_TOL}), n={len(ang_diffs)}; settled zoom b5={fnum(zb)} ctrl={fnum(zc)}'}
        hd = {c: (mean_col(bw, c) - mean_col(cw, c)) if bw and cw else None for c in HUD_COLS}
        metrics.update(b5_zoom=zb, control_zoom=zc, max_transition_hud_angle_diff_rad=max_ang_d, max_transition_hud_pos_diff_m=max_pos_d, transition_rows=len(ang_diffs), hud_mean_diff=hd)

    elif scenario == 'menu_addon_basic':
        r_sr, r_sd, r_sa = (row_at(rows, m) for m in ('scope_ready', 'scope_detached', 'scope_reattached'))
        ws = [r.get('active_section', '') for r in (r_sr, r_sd, r_sa)]
        add('scope_phase_same_weapon', len(set(ws)) == 1 and bool(ws[0]), f'active_section at scope markers={ws}')
        fr, fd, fa = (iv(r, 'addon_flags') for r in (r_sr, r_sd, r_sa))
        ir, id_, ia = (iv(r, 'inv_count') for r in (r_sr, r_sd, r_sa))
        sdr, sdd, sda = (r.get('scope_section', '') for r in (r_sr, r_sd, r_sa))
        scope_ok = (fr & 1) == 1 and (fd & 1) == 0 and (fa & 1) == 1 and sdd == '' and sda != '' and id_ > ir and ia < id_
        add('scope_detach_then_reattach', scope_ok,
            f'addon_flags={fr},{fd},{fa} (bit1={(fr&1)},{(fd&1)},{(fa&1)}) scope_section={sdr!r},{sdd!r},{sda!r} inv_count={ir},{id_},{ia}')

        sil_ms = ('weapon_ready', 'sil_ready', 'sil_toggled_1', 'sil_toggled_2')
        sil_rs = [row_at(rows, m) for m in sil_ms]
        secs = [r.get('active_section', '') for r in sil_rs]
        add('ak74_equipped_for_silencer', all(s == 'wpn_ak74' for s in secs), f'active_section at silencer markers={secs}')
        sr, s1, s2 = sil_rs[1], sil_rs[2], sil_rs[3]
        f1, f2, f3 = iv(sr, 'addon_flags'), iv(s1, 'addon_flags'), iv(s2, 'addon_flags')
        i1, i2, i3 = iv(sr, 'inv_count'), iv(s1, 'inv_count'), iv(s2, 'inv_count')
        sil_ok = ((f1 & 4) != (f2 & 4)) and ((f3 & 4) == (f1 & 4)) and (i2 != i1) and (i3 == i1)
        add('silencer_toggle_and_back', sil_ok,
            f'addon_flags={f1},{f2},{f3} (bit4={(f1&4)},{(f2&4)},{(f3&4)}) inv_count={i1},{i2},{i3}')
        metrics.update(scope_flags=[fr, fd, fa], scope_inv=[ir, id_, ia], silencer_flags=[f1, f2, f3], silencer_inv=[i1, i2, i3], scope_active_sections=ws, silencer_active_sections=secs)

    elif scenario == 'menu_scope_swap':
        r_eq, r_mo, r_pso = (row_at(rows, m) for m in ('equipped', 'menu_open', 'pso_attached'))
        r_sel, r_sw, r_2s, r_ac = (row_at(rows, m) for m in ('kobra_selected', 'swapped', 'after_2s', 'after_close'))
        eq_sec = r_eq.get('active_section', '')
        pso_flags = iv(r_pso, 'addon_flags')
        pso_scope = r_pso.get('scope_section', '')
        ui_mo, ui_pso = num(r_mo, 'ui_menu'), num(r_pso, 'ui_menu')
        after_ui_max = max(num(r, 'ui_menu') for r in rows if tms(r) >= tms(r_ac))
        c_eq = eq_sec == 'wpn_ak74'
        c_open = ui_mo == 1 and ui_pso == 1 and after_ui_max == 0
        c_pso = (pso_flags & 1) == 1 and pso_scope != ''
        add('ak74_equipped_and_menu_opened', c_eq and c_open, f'equipped active_section={eq_sec!r} ui menu_open={int(ui_mo)} pso_attached={int(ui_pso)} after_close_max={int(after_ui_max)}')
        add('pso_attached_after_first_k3', c_pso, f'pso_attached addon_flags={pso_flags} bit1={pso_flags & 1} scope_section={pso_scope!r}')

        inv_before = iv(r_sel, 'inv_count')
        inv_after_close = iv(r_ac, 'inv_count')
        inv_after2 = iv(r_2s, 'inv_count')
        inv_net = inv_after_close - inv_before
        settled = in_win(rows, tms(r_2s), tms(r_ac))
        fl_2s, fl_ac = iv(r_2s, 'addon_flags'), iv(r_ac, 'addon_flags')
        end_scope = r_2s.get('scope_section', '')
        swapped_to_kobra = bool(settled) and all(r.get('scope_section') == 'wpn_addon_scope_kobra' for r in settled)
        scope_kept = bool(settled) and all((iv(r, 'addon_flags') & 1) == 1 for r in settled)
        add('scenario_preconditions_ak74_menu_pso', c_eq and c_open and c_pso,
            f'equipped_section={eq_sec!r} (ui_menu at menu_open={int(ui_mo)}) pso_attached scope={pso_scope!r} bit1={pso_flags & 1}')
        inv_txt_sel, inv_txt_2s, inv_txt_ac = (r_sel.get('inv_sections', ''), r_2s.get('inv_sections', ''), r_ac.get('inv_sections', ''))
        inv_exp = expected_scope_exchange_inv(parse_inv_sections(inv_txt_sel), 'wpn_addon_scope_kobra', 'wpn_addon_scope_pso',
                                              r_sel.get('active_section', ''), r_ac.get('active_section', '')) if (inv_txt_sel and inv_txt_ac) else None
        inv2_diff = inv_dict_diff(inv_exp, parse_inv_sections(inv_txt_2s)) if inv_exp is not None and inv_txt_2s else {'missing_inv_sections_2s': [1, 0]}
        invac_diff = inv_dict_diff(inv_exp, parse_inv_sections(inv_txt_ac)) if inv_exp is not None and inv_txt_ac else {'missing_inv_sections_after_close': [1, 0]}
        inv_ok = inv_exp is not None and not inv2_diff and not invac_diff
        add('inv_sections_exact_exchange', inv_ok,
            f'after (after_2s and after_close) == kobra_selected with kobra->weapon, PSO->bag and weapon variant exchanged, nothing else changed; inv0={parse_inv_sections(inv_txt_sel)} diff_2s={inv2_diff} diff_after_close={invac_diff}')
        if not (c_eq and c_open and c_pso):
            verdict = 'inconclusive'
        elif (not swapped_to_kobra) or (not scope_kept) or inv_net != 0 or not inv_ok:
            verdict = 'reproduced'
        else:
            verdict = 'not reproduced'
        sec_seq = [r_eq.get('active_section'), r_pso.get('active_section'), r_sel.get('active_section'),
                   r_sw.get('active_section'), r_2s.get('active_section')]
        finding = {'verdict': verdict,
                   'rule': f'reproduced (given ak74 equipped + menu open + PSO attached preconditions) if on settled window [after_2s, after_close] (n={len(settled)}) all rows do not have scope_section wpn_addon_scope_kobra, or scope bit (addon_flags&1) drops on any settled row, or net inv_count change (after_close - kobra_selected) != 0, or full inv_sections after_2s/after_close != kobra_selected with PSO and Kobra and variant exchanged (and nothing else changed); not reproduced if all clean; inconclusive if preconditions fail. GA scope_respawn changes active_section to variant sections by config; those changes are reported rather than treated as anomalies by themselves.',
                   'detail': f'scope_section at after_2s={end_scope!r} all_kobra_in_settled={swapped_to_kobra} settled_rows={len(settled)}; inv kobra_selected={inv_before} after_2s={inv_after2} after_close={inv_after_close} (net {inv_net:+d}); addon_flags after_2s/after_close={fl_2s}/{fl_ac} scope_kept={scope_kept}; inv_sections_exact={inv_ok}; active_section eq/pso/sel/swap/2s={sec_seq}'}
        metrics.update(inv_kobra_selected=inv_before, inv_after_2s=inv_after2, inv_after_close=inv_after_close, inv_net_change=inv_net,
                       scope_swapped_to_kobra=swapped_to_kobra, scope_kept=scope_kept,
                       active_section_seq=sec_seq, addon_flags_after_2s_close=[fl_2s, fl_ac],
                       scope_section_pso_after_2s=[pso_scope, end_scope],
                       inv_sections_exact=inv_ok, inv_sections_expected=inv_exp, inv_sections_diff_after_2s=inv2_diff, inv_sections_diff_after_close=invac_diff,
                       inventory_listing=INVENTORY_LISTING_NOTE)
        if 'inv_sections' in rows[0]:
            inv_lists = {m: row_at(rows, m).get('inv_sections', '') for m in ('before', 'after_give', 'pso_attached', 'kobra_selected', 'swapped', 'after_2s')}
            metrics['inv_sections_at_markers'] = inv_lists

    elif scenario == 'menu_swap_close_100ms':
        r_mo, r_sel, r_mc, r_aw = (row_at(rows, m) for m in ('menu_open', 'kobra_selected', 'menu_closed_100', 'after_wait'))
        tmc, taw = tms(r_mc), tms(r_aw)
        ui_closed_max = max(num(r, 'ui_menu') for r in rows if tmc <= tms(r) <= tms(rows[-1]))
        c_open = num(r_mo, 'ui_menu') == 1 and num(r_sel, 'ui_menu') == 1
        c_closed = num(r_mc, 'ui_menu') == 0 and ui_closed_max == 0
        add('menu_open_then_closed_and_stayed_closed', c_open and c_closed,
            f'ui menu_open={int(num(r_mo, "ui_menu"))} kobra_selected={int(num(r_sel, "ui_menu"))} menu_closed_100={int(num(r_mc, "ui_menu"))} max_after={fnum(ui_closed_max)}')
        sel_pso = r_sel.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r_sel, 'addon_flags') & 1) == 1
        add('pso_attached_before_swap', sel_pso, f'kobra_selected scope_section={r_sel.get("scope_section")!r} flags={iv(r_sel, "addon_flags")} inv={iv(r_sel, "inv_count")}')
        settled = in_win(rows, taw - 1000, taw)
        c_att = bool(settled) and all(r.get('scope_section') == 'wpn_addon_scope_kobra' and (iv(r, 'addon_flags') & 1) == 1 and num(r, 'ui_menu') == 0 for r in settled)
        add('kobra_attached_after_close', c_att,
            f'settled rows={len(settled)} scope_section set={sorted(set(r.get("scope_section") for r in settled))} flags set={sorted(set(r.get("addon_flags") for r in settled))}')
        inv0 = parse_inv_sections(r_sel.get('inv_sections', ''))
        invf = parse_inv_sections(r_aw.get('inv_sections', ''))
        exp = expected_scope_exchange_inv(inv0, 'wpn_addon_scope_kobra', 'wpn_addon_scope_pso', r_sel.get('active_section', ''), r_aw.get('active_section', ''))
        inv_diff = inv_dict_diff(exp, invf) if (r_sel.get('inv_sections') and r_aw.get('inv_sections')) else {'missing_inv_sections': [1, 0]}
        add('inv_sections_exact_exchange', not inv_diff and iv(r_aw, 'inv_count') == iv(r_sel, 'inv_count'),
            f'inv kobra_selected={iv(r_sel, "inv_count")} after_wait={iv(r_aw, "inv_count")} inv0={inv0} inv_after={invf} diff={inv_diff}')

    elif scenario == 'menu_swap_back_to_pso':
        r_b, r_af, r_bs, r_ab, r_ce = (row_at(rows, m) for m in ('before', 'after_first_swap', 'back_selected', 'after_back', 'closed_end'))
        ui_bs, ui_ab, ui_ce = num(r_bs, 'ui_menu'), num(r_ab, 'ui_menu'), num(r_ce, 'ui_menu')
        add('ui_menu_reopen_and_close_flow', ui_bs == 1 and ui_ab == 1 and ui_ce == 0,
            f'ui back_selected={int(ui_bs)} after_back={int(ui_ab)} closed_end={int(ui_ce)}')
        c1 = r_af.get('scope_section') == 'wpn_addon_scope_kobra' and (iv(r_af, 'addon_flags') & 1) == 1
        add('first_swap_attached_kobra', c1, f'after_first_swap scope_section={r_af.get("scope_section")!r} flags={iv(r_af, "addon_flags")} inv={iv(r_af, "inv_count")}')
        settled = in_win(rows, tms(r_ab), tms(r_ce))
        c2 = bool(settled) and all(r.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r, 'addon_flags') & 1) == 1 for r in settled)
        add('back_swap_attached_pso_settled', c2,
            f'settled rows={len(settled)} scope set={sorted(set(r.get("scope_section") for r in settled))} flags set={sorted(set(r.get("addon_flags") for r in settled))}')
        inv1 = parse_inv_sections(r_af.get('inv_sections', ''))
        invf = parse_inv_sections(r_ce.get('inv_sections', ''))
        exp = expected_scope_exchange_inv(inv1, 'wpn_addon_scope_pso', 'wpn_addon_scope_kobra', r_af.get('active_section', ''), r_ce.get('active_section', ''))
        inv_diff = inv_dict_diff(exp, invf) if (r_af.get('inv_sections') and r_ce.get('inv_sections')) else {'missing_inv_sections': [1, 0]}
        add('inv_sections_reverse_exchange_exact', not inv_diff and iv(r_ce, 'inv_count') == iv(r_af, 'inv_count') == iv(r_b, 'inv_count'),
            f'inv before={iv(r_b, "inv_count")} after_first={iv(r_af, "inv_count")} closed_end={iv(r_ce, "inv_count")} diff={inv_diff}')

    elif scenario == 'menu_swap_switch_weapon':
        r_ab0, r_ak0, r_sel, r_ss, r_ws, r_a4 = (row_at(rows, m) for m in ('abakan_pso_ready', 'ak_ready', 'kobra_selected', 'swap_started', 'weapon_switched', 'after_4s'))
        t_ws, t_a4 = tms(r_ws), tms(r_a4)
        inv_sel_txt = r_sel.get('inv_sections', '')
        inv0 = parse_inv_sections(inv_sel_txt)
        invf = parse_inv_sections(r_a4.get('inv_sections', ''))
        inv0_abakan = inv0.get('wpn_abakan_pso', 0)
        ab_pso_ready = r_ab0.get('active_section') == 'wpn_abakan_pso' and r_ab0.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r_ab0, 'addon_flags') & 1) == 1
        ak_pso_ready = r_ak0.get('active_section', '').startswith('wpn_ak74') and r_ak0.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r_ak0, 'addon_flags') & 1) == 1
        sel_pso = r_sel.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r_sel, 'addon_flags') & 1) == 1
        switch_win = in_win(rows, t_ws - 50, t_ws + 600)
        switched_seen = any(r.get('active_section') == 'wpn_abakan_pso' for r in switch_win)
        settled = in_win(rows, t_a4 - 1500, t_a4)
        add('preconditions_pso_kobra_ready_and_abakan_given', ab_pso_ready and ak_pso_ready and sel_pso and inv0_abakan == 1 and switched_seen,
            f'abakan_pso_ready active={r_ab0.get("active_section")!r} scope={r_ab0.get("scope_section")!r} flags={iv(r_ab0, "addon_flags")}; ak_ready active={r_ak0.get("active_section")!r} scope={r_ak0.get("scope_section")!r} flags={iv(r_ak0, "addon_flags")}; kobra_selected active={r_sel.get("active_section")!r} scope={r_sel.get("scope_section")!r} flags={iv(r_sel, "addon_flags")} wpn_abakan_pso_in_inv={inv0_abakan} switched_to_abakan_in_window={switched_seen}')
        c_kept = bool(settled) and all(
            r.get('active_section') == 'wpn_abakan_pso' and r.get('scope_section') == 'wpn_addon_scope_pso' and (iv(r, 'addon_flags') & 1) == 1
            for r in settled)
        add('second_weapon_kept_its_pso', c_kept,
            f'settled window [after_4s-1500, after_4s] rows={len(settled)} active set={sorted(set(r.get("active_section") for r in settled))} scope set={sorted(set(r.get("scope_section") for r in settled))} flags set={sorted(set(r.get("addon_flags") for r in settled))}')
        # Expected exact inventory at after_4s when swap cancelled at weapon switch after detach:
        # PSO detached into bag (+1 in m_all), AK74 variant respawned wpn_ak74_pso -> wpn_ak74, Kobra never consumed, Abakan untouched.
        exp = dict(inv0)
        exp['wpn_addon_scope_pso'] = exp.get('wpn_addon_scope_pso', 0) + 1
        old_wpn = r_sel.get('active_section', '')
        repl_wpn = 'wpn_ak74'
        exp[old_wpn] = exp.get(old_wpn, 0) - 1
        exp[repl_wpn] = exp.get(repl_wpn, 0) + 1
        exp = clean_inv_dict(exp)
        inv_diff = inv_dict_diff(exp, invf) if (inv_sel_txt and r_a4.get('inv_sections')) else {'missing_inv_sections': [1, 0]}
        inv_count_ok = iv(r_a4, 'inv_count') == iv(r_sel, 'inv_count') + 1
        add('inv_sections_nothing_lost_or_duplicated', not inv_diff and inv_count_ok,
            f'inv_count kobra_selected={iv(r_sel, "inv_count")} after_4s={iv(r_a4, "inv_count")} inv_after={invf} expected_cancel_after={exp} diff={inv_diff}')
        metrics.update(switch_active_at_after_4s=r_a4.get('active_section'), switch_scope_at_after_4s=r_a4.get('scope_section'),
                       switch_flags_at_after_4s=iv(r_a4, 'addon_flags'), inv_count_at_kobra_selected=iv(r_sel, 'inv_count'),
                       inv_count_at_after_4s=iv(r_a4, 'inv_count'), inv_sections_at_after_4s=r_a4.get('inv_sections', ''),
                       inv_sections_diff=inv_diff)

    elif scenario == 'menu_console':
        ro, rh, rc = row_at(rows, 'console_open'), row_at(rows, 'key_held'), row_at(rows, 'console_closed')
        tco, tcc = tms(ro), tms(rc)
        pre = [r for r in rows if tms(r) <= tco]
        pre_max = max(num(r, 'ui_menu') for r in pre) if pre else None
        while_rows = in_win(rows, tco, tcc)
        after_rows = [r for r in rows if tms(r) >= tcc]
        last1s = [r for r in rows if tms(r) >= t_end - 1000]
        ui_while = max(num(r, 'ui_menu') for r in while_rows) if while_rows else None
        ui_after = max(num(r, 'ui_menu') for r in after_rows) if after_rows else None
        ui_l1s = mean_col(last1s, 'ui_menu')
        add('clean_baseline_and_windows', pre_max is not None and pre_max == 0 and bool(while_rows) and bool(after_rows),
            f'ui_menu max up to console_open={fnum(pre_max)} while_rows={len(while_rows)} after_rows={len(after_rows)}')
        if not (while_rows and after_rows):
            verdict = 'inconclusive'
        elif (ui_while is not None and ui_while >= 1) or (ui_after is not None and ui_after >= 1):
            verdict = 'reproduced'
        else:
            verdict = 'not reproduced'
        finding = {'verdict': verdict, 'rule': 'reproduced if ui_menu reaches 1 while console open after menu key injection or after console closed; not reproduced if ui_menu stays 0; inconclusive if windows empty',
                   'detail': f'max ui_menu while console open={fnum(ui_while)} (key_held ui={fnum(num(rh, "ui_menu"))}), max after console_closed={fnum(ui_after)}, last1s mean={fnum(ui_l1s)}, final={fnum(num(rows[-1], "ui_menu"))}'}
        metrics.update(ui_max_while_console_open=ui_while, ui_max_after_console_close=ui_after, ui_last1s_mean=ui_l1s, ui_final=num(rows[-1], 'ui_menu'))

    if finding is not None:
        add('finding_not_reproduced', finding['verdict'] == 'not reproduced', f'verdict={finding["verdict"]}')
    ok = all(c['pass'] for c in checks)
    return {'scenario': scenario, 'pass': ok, 'checks': checks, 'finding': finding, 'metrics': metrics,
            'column_change_counts': {c: sum(1 for ch in col_changes(rows) for k in ch['changes'] if k == c) for c in TRACKED_CHANGE_COLS},
            'camera_blocking': 'untested (replay mouse goes straight to actor; not sent here)' if scenario == 'menu_walk' else None}


def noise_rms(rows_a, rows_b, col):
    """Same nearest-sample RMS A-B formula as analyze.py's motion table."""
    b = rows_b
    j = 0
    dif = []
    for r in rows_a:
        t = num(r, 't_ms')
        while j + 1 < len(b) and abs(num(b[j + 1], 't_ms') - t) < abs(num(b[j], 't_ms') - t):
            j += 1
        dt = num(b[j], 'dt')
        if abs(num(b[j], 't_ms') - t) <= max(1, dt * 500) and r.get(col) not in (None, '') and b[j].get(col) not in (None, ''):
            dif.append((num(r, col) - num(b[j], col)) ** 2)
    return math.sqrt(sum(dif) / len(dif)) if dif else None


def safe_name(s):
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', s)


def extract_stills(vid_path, rows, flash, out_dir):
    out_dir = Path(out_dir)
    if out_dir.exists():
        for old in out_dir.glob('*.png'):
            old.unlink()
    out_dir.mkdir(parents=True, exist_ok=True)
    q = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'frame=pts_time',
                        '-of', 'csv=p=0', str(vid_path)], capture_output=True, text=True, check=True)
    pts = [float(line.strip().split(',')[0]) for line in q.stdout.splitlines() if line.strip()]
    if not pts:
        raise InputError(f'ffprobe found no frames in {vid_path}')
    labels = []
    for r in rows:
        for m in marker_tokens(r):
            if m != 'flash' and m not in labels:
                labels.append(m)
    # Exact decode-index selection: input -ss seeks by DTS on VFR/B-frame MP4 and can land on the wrong frame.
    idx_map = {}
    for m in labels:
        match = next(r for r in rows if m in marker_tokens(r))
        target = flash + num(match, 't_ms') / 1000.0
        pos = bisect.bisect_left(pts, target)
        cands = [i for i in (pos - 1, pos) if 0 <= i < len(pts)]
        idx = min(cands, key=lambda i: abs(pts[i] - target))
        idx_map.setdefault(idx, []).append(m)
    ordered = sorted(idx_map.items())
    expr = '+'.join('eq(n\\,' + str(idx) + ')' for idx, _ in ordered)
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', str(vid_path), '-vf', f'select={expr}',
                    '-vsync', '0', '-start_number', '0', str(out_dir / '_sel_%05d.png')], check=True)
    paths = {}
    for seq, (_, ms) in enumerate(ordered):
        src = out_dir / f'_sel_{seq:05d}.png'
        if not src.is_file() or src.stat().st_size == 0:
            raise InputError(f'exact-index still {seq} was not produced')
        for m in ms:
            dst = out_dir / f'{safe_name(m)}.png'
            shutil.copyfile(src, dst)
            if dst.stat().st_size == 0:
                raise InputError(f'still extraction produced empty file {dst}')
            paths[m] = dst
        src.unlink()
    return paths


def build_side_by_side(run_a, run_b, out_path):
    arial = Path(os.environ.get('WINDIR', 'C:/Windows')) / 'Fonts' / 'arial.ttf'
    font = analyze.fftext(str(arial).replace('\\', '/')) if arial.exists() else None
    duration = min(num(run_a['rows'][-1], 't_ms'), num(run_b['rows'][-1], 't_ms')) / 1000.0
    filters = []
    for i, x in enumerate((run_a, run_b)):
        dt_part = f"drawtext=fontfile='{font}':text='{analyze.fftext(x['label'])}':x=10:y=10:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.6" if font else "null"
        filters.append(f"[{i}:v]trim=start={x['flash']:.6f}:duration={duration:.6f},setpts=PTS-STARTPTS,{dt_part}[v{i}]")
    filters.append('[v0][v1]hstack=inputs=2[v]')
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', str(run_a['path'] / 'video.mp4'), '-i', str(run_b['path'] / 'video.mp4'),
                    '-filter_complex', ';'.join(filters), '-map', '[v]', '-c:v', 'libx264', '-pix_fmt', 'yuv420p', str(out_path)], check=True)
    if not Path(out_path).exists() or Path(out_path).stat().st_size == 0:
        raise InputError('side_by_side.mp4 was not created')


def build_index(out, summary, runs_info, stills_map):
    cls = 'p' if summary['pass'] else 'f'
    word = 'PASS' if summary['pass'] else 'FAIL'
    parts = ['<!doctype html><meta charset="utf-8"><title>Menu check report</title>',
             '<style>body{font:14px system-ui;max-width:1400px;margin:auto;padding:1em}table{border-collapse:collapse}td,th{border:1px solid #888;padding:.35em;text-align:left}.p{color:#080} .f{color:#a00}img{max-width:420px}</style>',
             f'<h1>Menu check: {analyze.esc(summary["scenario"])}</h1>',
             f'<p>Overall: <b class="{cls}">{word}</b></p>']
    if summary.get('finding'):
        f = summary['finding']
        parts.append(f'<h2>Finding verdict: {analyze.esc(f["verdict"])}</h2><p>{analyze.esc(f["detail"])}</p><p>{analyze.esc(f["rule"])}</p>')
    for idx, r in enumerate(runs_info):
        res = r['result']
        parts.append(f'<h2>Run {analyze.esc(r["name"])}: {analyze.esc(str(r["dir"]))}</h2>')
        parts.append(f'<p><a href="{analyze.esc(r["video_uri"])}">Full video.mp4</a></p>')
        parts.append('<table><tr><th>Check</th><th>Result</th><th>Measured</th></tr>')
        for c in res['checks']:
            cls = 'p' if c['pass'] else 'f'
            parts.append(f'<tr><td>{analyze.esc(c["name"])}</td><td class="{cls}">{"PASS" if c["pass"] else "FAIL"}</td><td>{analyze.esc(c["detail"])}</td></tr>')
        parts.append('</table><p>Column change counts: ' + analyze.esc(json.dumps(res['column_change_counts'])) + '</p>')
    if len(runs_info) == 2:
        parts.append('<h2>Side-by-side (A left, B right)</h2><video controls width="1200" src="side_by_side.mp4"></video>')
    for m in sorted({k for mp in stills_map for k in mp}):
        imgs = []
        for idx, mp in enumerate(stills_map):
            if m in mp:
                tag = 'A' if len(runs_info) == 2 else ''
                rel = Path('stills') / tag / Path(mp[m]).name if tag else Path('stills') / Path(mp[m]).name
                imgs.append(f'<img src="{analyze.esc(str(rel).replace(os.sep, "/"))}" alt="{analyze.esc(m)}">')
        parts.append(f'<h3>Marker {analyze.esc(m)}</h3>' + ' '.join(imgs))
    (out / 'index.html').write_text(''.join(parts), encoding='utf-8')


def prepare_run(run_dir, out_stills_dir):
    p = Path(run_dir)
    if not p.is_dir():
        raise InputError(f'run dir not found: {run_dir}')
    for fname in ('meta.json', 'game.log', 'video.mp4'):
        if not (p / fname).is_file():
            raise InputError(f'missing required file {fname} in {run_dir}')
    cs = sorted(x for x in p.glob('*.csv') if not x.name.lower().endswith('.bench.csv'))
    if len(cs) != 1:
        raise InputError(f'expected exactly 1 replay CSV in {run_dir}, found {len(cs)}')
    with cs[0].open(encoding='utf-8-sig', newline='') as fh:
        hdr = next(csv.reader(fh), None)
    if not hdr:
        raise InputError(f'empty CSV header in {cs[0]}')
    scenario_hint = Path(str(json.loads((p / 'meta.json').read_text(encoding='utf-8-sig')).get('scenario') or '')).stem
    req_cols = REQUIRED_COLS + SCENARIO_EXTRA_COLS.get(scenario_hint, [])
    missing_cols = [c for c in req_cols if c not in hdr]
    if missing_cols:
        raise InputError(f'CSV {cs[0]} missing columns: {missing_cols}')
    meta = json.loads((p / 'meta.json').read_text(encoding='utf-8-sig'))
    try:
        loaded = analyze.load(p)
    except (ValueError, OSError, subprocess.SubprocessError) as e:
        raise InputError(f'analyze.load failed for {run_dir}: {e}') from e
    rows = loaded['rows']
    if not rows:
        raise InputError(f'CSV has 0 data rows: {cs[0]}')
    for r in rows:
        if None in r or any(v is None for v in r.values()):
            raise InputError(f'ragged CSV row in {cs[0]} frame={r.get("frame")}')
    scenario = Path(str(meta.get('scenario') or '')).stem
    if not scenario and (p / 'scenario.imr').is_file():
        scenario = (p / 'scenario.imr').stem
    if scenario not in REQUIRED_MARKERS:
        raise InputError(f'unknown menu scenario {scenario!r} from meta.json scenario={meta.get("scenario")!r}')
    markers = {m for r in rows for m in marker_tokens(r)}
    missing_m = [m for m in REQUIRED_MARKERS[scenario] if m not in markers]
    if missing_m:
        raise InputError(f'missing markers in {cs[0]}: {missing_m}')
    meta['_log_text'] = (p / 'game.log').read_text(encoding='utf-8', errors='replace')
    loaded['label'] = str(meta.get('label') or p.name)
    result = check_rows(scenario, rows, meta)
    stills = extract_stills(p / 'video.mp4', rows, loaded['flash'], out_stills_dir)
    return {'dir': p, 'meta': meta, 'rows': rows, 'loaded': loaded, 'result': result, 'stills': stills,
            'scenario': scenario, 'csv': cs[0]}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('run_dir')
    ap.add_argument('reference_dir', nargs='?')
    ap.add_argument('--out', required=True)
    args = ap.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    try:
        two = bool(args.reference_dir)
        ra = prepare_run(args.run_dir, out / 'stills' / ('A' if two else ''))
        rb = prepare_run(args.reference_dir, out / 'stills' / 'B') if two else None
        if two and ra['scenario'] != rb['scenario']:
            raise InputError(f'scenario mismatch between runs: {ra["scenario"]} vs {rb["scenario"]}')
    except (InputError, OSError, json.JSONDecodeError, subprocess.SubprocessError) as e:
        msg = f'FAIL structural input error: {e}'
        print(msg, file=sys.stderr)
        (out / 'summary.json').write_text(json.dumps({'pass': False, 'error': msg}, indent=2), encoding='utf-8')
        sys.exit(2)

    scenario = ra['scenario']
    res_a, res_b = ra['result'], (rb['result'] if rb else None)
    overall_pass = res_a['pass'] and (res_b['pass'] if res_b else True)
    summary = {'scenario': scenario, 'pass': overall_pass, 'finding': res_a.get('finding'), 'runs': [res_a] + ([res_b] if res_b else []),
               'paths': {'csv_a': str(ra['csv']), 'run_a': str(ra['dir']), 'csv_b': str(rb['csv']) if rb else None, 'run_b': str(rb['dir']) if rb else None},
               'inventory_listing_note': INVENTORY_LISTING_NOTE if scenario == 'menu_scope_swap' else None}
    if two:
        nr = {c: noise_rms(ra['rows'], rb['rows'], c) for c in HUD_COLS}
        summary['noise_rms_a_b'] = nr
        if scenario == 'menu_smoke' and res_a.get('metrics', {}).get('idle_std'):
            summary['idle_hud_std_runs'] = [res_a['metrics']['idle_std'], res_b['metrics']['idle_std']]
        if res_a.get('finding') is not None and scenario != 'menu_smoke':
            summary['reference_finding'] = res_b.get('finding') if res_b else None

    changes = {'A': col_changes(ra['rows'])}
    if rb:
        changes['B'] = col_changes(rb['rows'])
    (out / 'column_changes.json').write_text(json.dumps(changes, indent=2), encoding='utf-8')
    summary['column_changes_file'] = str(out / 'column_changes.json')
    (out / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')

    try:
        if two:
            build_side_by_side(ra['loaded'], rb['loaded'], out / 'side_by_side.mp4')
    except (OSError, subprocess.SubprocessError, InputError) as e:
        print(f'FAIL side-by-side video build failed: {e}', file=sys.stderr)
        sys.exit(2)

    runs_info = [{'name': 'A', 'dir': ra['dir'], 'result': res_a, 'video_uri': (ra['dir'] / 'video.mp4').as_uri()}]
    if rb:
        runs_info.append({'name': 'B', 'dir': rb['dir'], 'result': res_b, 'video_uri': (rb['dir'] / 'video.mp4').as_uri()})
    build_index(out, summary, runs_info, [ra['stills']] + ([rb['stills']] if rb else []))

    for label, res in (('A', res_a), ('B', res_b)):
        if res is None:
            continue
        for c in res['checks']:
            status = 'PASS' if c['pass'] else 'FAIL'
            print(f'{status} {scenario} {label} {c["name"]}: {c["detail"]}')
        if res.get('finding'):
            f = res['finding']
            print(f'FINDING {scenario} {label}: {f["verdict"]} | {f["detail"]} | rule: {f["rule"]}')
        print(f'INFO {scenario} {label} column_changes={json.dumps(res["column_change_counts"])} -> {out / "column_changes.json"}')
        if res.get('metrics', {}).get('inv_sections_at_markers'):
            for mk, val in res['metrics']['inv_sections_at_markers'].items():
                print(f'INV_SECTIONS {scenario} {label} {mk}: {val}')
    if 'noise_rms_a_b' in summary:
        print('INFO noise_rms_a_b ' + json.dumps({k: round(v, 7) if v is not None else None for k, v in summary['noise_rms_a_b'].items()}))
    print(f'{"PASS" if overall_pass else "FAIL"} menu_check {scenario} (summary: {out / "summary.json"}, index: {out / "index.html"})')
    sys.exit(0 if overall_pass else 1)


if __name__ == '__main__':
    main()

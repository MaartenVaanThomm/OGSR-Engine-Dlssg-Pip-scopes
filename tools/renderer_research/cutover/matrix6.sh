#!/usr/bin/env bash
# 2G + 2H run matrix on one candidate (native cutover + debug-layer gate).
# Author - GLM 5.3 Flash (worker Z, T3 Code) - 22 December 2026.
# Launcher/judge fixes - Mistral 5 Flash (OpenCode) - 23 December 2026.
# Usage: matrix6.sh [candidate-dir] [prefix-letter]
#        defaults: D:/N8M2/GH/cand1 qz   (qz names are fresh; Z owns qz*)
#
# Each case is one AgentMutex run (D:/N8M2/run.ps1, retry.sh launcher). Judge
# with verify6.py <candidate-dir> <prefix>. This matrix is not milestone credit.
# Cases 1/4/9 are frozen-route native audits. Case 6 is supplemental interactive
# UI evidence (no route CSV); case 10 is supplemental no-focus resize/reset
# evidence (different replay/route). Neither supplemental case replaces the
# frozen-route audit or the separate paired-visibility/image qualifications.
# Case 11 preserves the old -r5_no_legacy CPU probe as a log-judged negative.
#
# Native cutover switch (from G): `-r5_native_only` together with
# `-r5_native -level_live -level_live_no_import`. Every case uses the separate
# opt-in `-bg_window`; R4 remains the default outside these explicit test flags.
# The injected-warning negative needs G's -r5_debug_inject <id> implementation.
C=${1:-D:/N8M2/GH/cand1}; P=${2:-qz}; E=$C/xrEngine.exe
cd D:/N8M2 || exit 1
source D:/N8M2/retry.sh
WIN=$(cygpath -w "$C")
SYM="$WIN;srv*D:\\N8M2\\sym*https://msdl.microsoft.com/download/symbols"
BG='-bg_window'
N="$BG -r5_native_only -r5_native -level_live -level_live_no_import"
NUI="$N -n7_interactive -level_grade_present -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui"
AUD='-r5_audit'
DBG='-dxdbg'
R4="$BG -r4 -r5_audit"
# 1 native positive, frozen route, CDB + audit + debug layer
launch "$P"1 -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $DBG $N"
# 2 hybrid negative (the available legacy path), audit + CDB + debug layer
launch "$P"2 -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $DBG $BG -r5_native"
# 3 separate R4 still works
launch "$P"3 -Flags "$R4"
# 4 native WM_CLOSE shutdown only; reset/resize is independent case 10.
# Verify requires a real close request, not an already-exited process.
launch "$P"4 -CloseAfter 20 -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $DBG $N"
# 5 injected warning negative (G's strict -r5_debug_inject implementation)
launch "$P"5 -Flags "$AUD $DBG $N -r5_debug_inject 9001"
# 6 supplemental interactive UI: no immersion/replay arguments and no route CSV.
# run.ps1 Interactive retains -start and all mutex/CDB/focus evidence gates.
launch "$P"6 -Interactive -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $DBG $NUI"
# 7 ordinary R4 visibility reference
launch "$P"7 -Flags "$BG -r4 -r5_vis_digest"
# 8 native visibility; verify6 runs the actual comparator and records the verdict
launch "$P"8 -Flags "$N -r5_vis_digest"
# 9 native + audit, no debug layer (audit evidence without the 2H log)
launch "$P"9 -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $N"
# 10 supplemental no-focus console-only resize/reset replay; no synthetic input,
# minimize/restore, SetForegroundWindow, or WM_CLOSE. Different route from b.imr.
launch "$P"10 -NoFocusReset -CdbScript "$C/audit_cdb.txt" -SymPath "$SYM" -Flags "$AUD $DBG $N"
# 11 old CPU-probe negative; verify6 requires R5AUDIT stop and no native activation.
launch "$P"11 -Flags "$AUD $BG -r5_no_legacy -r5_native -level_live -level_live_no_import"
echo MATRIX6-DONE

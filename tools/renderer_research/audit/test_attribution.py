#!/usr/bin/env python3
"""v=2 attribution and CDB reconciliation tests. All logs are SYNTHETIC.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

Run: py -3 -B -m unittest discover -s tools/renderer_research/audit -p "test_*.py"
"""

import hashlib
import os
import tempfile
import unittest

import reconcile
from test_r5audit_check import HYBRID_ROWS, R4_ROWS, run_checker, synth

NATIVE_ROWS = dict(HYBRID_ROWS, on12=0, flush=0, deferred=0, quad=0)

TMP = tempfile.mkdtemp(prefix="synth-v2-")
EXE = os.path.join(TMP, "xrEngine.exe")
with open(EXE, "wb") as f:
    f.write(b"SYNTHETIC exe")
with open(EXE, "rb") as f:
    EXE_HASH = hashlib.sha256(f.read()).hexdigest()[:16]

EV_PRESENT = ("d3d12", "ExecuteCommandLists", "game", "q0", "main", "main",
              "engine:present/ours", 544, "8100a308")
EV_ON12 = ("d3d12", "ExecuteCommandLists", "game", "q0", "main", "outside",
           "on12/on12", 547, "8100a309")
EV_CTX = ("d3d11ctx", "Draw", "game", "imm", "main", "main", "engine", 900, "82000001")
EV_DEV = ("d3d11dev", "CreateBuffer", "loading", "dev", "worker", "outside", "engine", 27, "83000001")
EV_IMGUI = ("d3d11ctx", "Flush", "game", "imm", "main", "outside", "tool:imgui", 1, "82000002")
EV_DXGI = ("d3d12", "ExecuteCommandLists", "game", "q0", "main", "outside",
           "present-internal/dxgi", 544, "8100a30d")
EV_RTSS = ("d3d11ctx", "ClearRenderTargetView", "game", "imm", "main", "main",
           "tool:rtsshooks64.dll", 59, "8203230b")
EV_NVAPI = ("d3d11dev", "CreateBuffer", "startup", "dev", "main", "outside",
            "driver:nvapi64_impl.dll", 2, "8300300a")
EV_DIAG = ("d3d11ctx", "Draw", "game", "diag1", "main", "outside", "engine", 55, "8200d303")

HYBRID = [EV_PRESENT, EV_ON12, EV_CTX, EV_DEV, EV_IMGUI]
R4 = [EV_CTX, EV_DEV]
NATIVE = [EV_PRESENT]
ALLOW = ["--allow-tools", "rtsshooks64.dll:ClearRenderTargetView,nvapi64_impl.dll:CreateBuffer"]


def totals(events):
    keys = ("ecl", "lists", "ecl_engine", "ecl_on12", "ecl_untagged", "ecl_foreign", "ecl_tool",
            "d3d11_imm", "d3d11_def", "d3d11_other", "d3d11_dev", "d3d11_exec", "d3d11_finish",
            "ecl_present", "ecl_driver", "d3d11_diag", "d3d11_tool", "d3d11_driver", "d3d11_present", "d3d11_swapchain")
    t = dict.fromkeys(keys, 0)
    for family, slot, _, ctx, _, _, origin, count, _ in events:
        if family == "d3d12":
            who = origin.split("/")[0]
            kind = ("engine" if who.startswith("engine:") else "on12" if who == "on12" else
                    "untagged" if who == "untagged" else "tool" if who.startswith("tool:") else
                    "driver" if who.startswith("driver:") else
                    "present" if who == "present-internal" else "foreign")
            t["ecl"] += count
            t["lists"] += count
            t["ecl_" + kind] += count
        elif origin == "runtime-swapchain":
            t["d3d11_swapchain"] += count
        elif origin == "present-internal":
            t["d3d11_present"] += count
        elif origin.endswith(".dll") and origin.startswith(("tool:", "driver:")):
            t["d3d11_" + origin.split(":")[0]] += count
        elif family == "d3d11dev":
            t["d3d11_dev"] += count
        else:
            t["d3d11_" + ("imm" if ctx == "imm" else "def" if ctx.startswith("def") else
                          "diag" if ctx.startswith("diag") else "other")] += count
        if slot == "ExecuteCommandList":
            t["d3d11_exec"] += count
        if slot == "FinishCommandList":
            t["d3d11_finish"] += count
    return t


def block(events, rows, mode="hybrid", dropped=0, lost=0, late=0, total_override=None,
          native_end=(544, 544), end=True, late_line=True, begin_v=2, exe=EXE_HASH, world="static",
          executed=None):
    t = totals(events)
    t.update(total_override or {})
    p = "[22.12.26 01:00:00.000] [1] "
    out = ["SYNTHETIC fixture, not a game log"]
    if mode == "r4":
        out += ["R5START active=renderer_r4 d3d11 vendor=10de device=2204 size=2560x1440 feature=b100",
                "R5AA taa=516 other=0"]
    else:
        out += ["R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=%s" % world,
                "R5NATIVE end presents=%d retired=%d" % native_end]
    out.append("R5AUDIT begin v=%d mode=%s exe=%s" % (begin_v, mode, exe))
    out += ["R5AUDIT row %s %d" % kv for kv in rows.items()]
    out.append("R5AUDIT queue q0 direct engine")
    out += ["R5AUDIT ev %s %s %s %s %s %s %s %d %s" % e for e in events]
    out += ["R5AUDIT stack %s xrEngine.exe+0x1000" % e[8] for e in events]
    if executed is None:  # lists owned by the capture, unless a test says otherwise
        count = sum(e[7] for e in events if e[1] == "ExecuteCommandList")
        executed = [("diag1", count)] if count else []
    out += ["R5AUDIT executed %s %d" % pair for pair in executed]
    out.append("R5AUDIT hooks queue=1 device12=1 context=2 device11=1 lost=%d" % lost)
    out.append("R5AUDIT total " + " ".join("%s=%d" % kv for kv in t.items()))
    if end:
        out.append("R5AUDIT end rows=12 events=%d dropped=%d" % (len(events), dropped))
    if late_line:
        out.append("R5AUDIT late count=%d" % late)
    return "\n".join(p + line for line in out) + "\n"


THUNK = "xrEngine!r5_audit::`anonymous namespace'::executeThunk"
RESOLVED = '  5: 00007ffa`00000000 @!"D3D12Core!CCommandQueue<0>::ExecuteCommandLists"'
APP = "xrEngine!CHW::CreateDevice+0x1 (00007ff6`00000001)"


def cdb(on12=547, engine=544, present=0, extra=(), on12_create=1, create11=(), exit_codes=(0,),
        resolved=True, core=None, tail=((0, 0),), tail_calls=()):
    out = ["0:000> bm ..."] + ([RESOLVED] if resolved else []) + ["R5EXT armed"]
    out += ["R5EXT on12_create"] * on12_create
    for api, caller in (c if isinstance(c, tuple) else ("device", c) for c in create11):
        out.append("R5EXT create11 api=%s caller=%s" % (api, caller))
    internal = "d3d11!D3D11CreateDeviceAndSwapChainImpl+0x2a3 (00007ffb`00000002)"
    out += ["R5EXT create11 api=core caller=" + internal] * (on12_create + len(create11) if core is None else core)
    out += ["R5EXT exit=%d" % code for code in exit_codes]
    groups = (("d3d11on12!D3D12TranslationLayer::Submit",), on12), (("xrEngine!r5::present",), engine), \
             (("dxgi!CD3D12Device::CloseAndSubmitCommandList", "dxgi!CDXGISwapChain::Present"), present)
    for frames, n in groups + tuple(((who,), n) for who, n in extra):
        for _ in range(n):
            out += ["R5EXT ecl q=00000000000000aa n=1", "Call Site",
                    "D3D12Core!CCommandQueue<0>::ExecuteCommandLists", THUNK] + list(frames) + ["R5EXT end"]
    out += ["R5TAIL d3d11=%d d3d12=%d" % t for t in tail] + ["R5TAIL call " + c for c in tail_calls]
    return "\n".join(out) + "\n"


def cdb_for(events, rows, mode, **kw):
    """The CDB log that agrees with a synthetic block."""
    t = totals(events)
    args = dict(on12=t["ecl_on12"], present=t["ecl_present"],
                engine=t["ecl"] - t["ecl_on12"] - t["ecl_present"],
                on12_create=rows.get("on12", 0), create11=(APP,) * rows.get("device11", 0))
    args.update(kw)
    return cdb(**args)


def files(text):
    path = os.path.join(tempfile.mkdtemp(dir=TMP), "cdb.log")
    with open(path, "w") as f:
        f.write(text)
    return ["--reconcile", path, "--exe", EXE]


class V2Case(unittest.TestCase):
    def check(self, events=HYBRID, rows=HYBRID_ROWS, expect="hybrid", extra=(), cdb_args=None,
              cdb_text=None, inputs=None, **kw):
        mode = kw.pop("mode", expect)
        if inputs is None:
            inputs = files(cdb_text if cdb_text is not None else
                           cdb_for(events, rows, mode, **(cdb_args or {})))
        return run_checker(block(events, rows, mode=mode, **kw), expect,
                           extra=inputs + list(extra), sites_only=False)

    def accepted(self, result):
        rc, summary, out = result
        self.assertEqual(rc, 0, out)
        self.assertTrue(summary.startswith("ACCEPT "), summary)
        return summary

    def rejected(self, result, token):
        rc, _, out = result
        self.assertEqual(rc, 1, out)
        self.assertIn(token, out)


class V2Test(V2Case):
    def test_hybrid_accepts(self):
        self.accepted(self.check())

    def test_r4_accepts(self):
        self.accepted(self.check(R4, R4_ROWS, "r4"))

    def test_v1_needs_sites_only(self):
        self.rejected(self.check(begin_v=1), "schema")
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid", sites_only=False)
        self.assertEqual(rc, 1, out)
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid")
        self.assertTrue(summary.startswith("ACCEPT-SITES-ONLY"), out)

    def test_hybrid_and_r4_need_reconciliation(self):
        for events, rows, mode in ((HYBRID, HYBRID_ROWS, "hybrid"), (R4, R4_ROWS, "r4")):
            self.rejected(self.check(events, rows, mode, inputs=["--exe", EXE]), "reconcile")

    def test_exe_hash_checked(self):
        self.rejected(self.check(exe="ffffffffffffffff"), "begin line exe=")
        only_cdb = files(cdb_for(HYBRID, HYBRID_ROWS, "hybrid"))[:2]
        self.rejected(self.check(inputs=only_cdb), "--exe must name")

    def test_hybrid_as_native_rejected_even_with_zero_imports(self):
        self.rejected(self.check(expect="native", mode="hybrid"), "native-claim")

    def test_hybrid_relabelled_native_rejected(self):
        self.rejected(self.check(expect="native", mode="native"), "translated D3D11 work")

    def test_native_accepts(self):
        self.accepted(self.check(NATIVE, NATIVE_ROWS, "native"))

    def test_untagged_background_submission_rejected(self):
        stray = ("d3d12", "ExecuteCommandLists", "game", "q0", "worker", "outside",
                 "untagged/ours", 1, "8100a30b")
        self.rejected(self.check(HYBRID + [stray]), "unattributed-submission")

    def test_foreign_and_unknown_list_rejected(self):
        for origin in ("foreign:overlay.dll/foreign", "engine:present/unknown", "engine:other/ours"):
            event = ("d3d12", "ExecuteCommandLists", "game", "q0", "main", "outside", origin, 1, "8100a30c")
            self.rejected(self.check(HYBRID + [event]), "unattributed-submission")

    def test_stray_d3d11_call_rejected(self):
        stray = ("d3d11ctx", "ClearState", "game", "other2", "worker", "outside", "engine", 1, "8206e303")
        self.rejected(self.check(HYBRID + [stray]), "unattributed-d3d11")

    def test_dropped_lost_late_rejected(self):
        self.rejected(self.check(dropped=1), "end-dropped")
        self.rejected(self.check(lost=3), "lost=3")
        self.rejected(self.check(late=2), "after the block")

    def test_submission_after_the_late_line_is_a_total_mismatch(self):
        self.rejected(self.check(cdb_args={"engine": 545}), "includes submissions after the block")

    def test_truncated_log_rejected(self):
        self.rejected(self.check(late_line=False), "truncated")
        self.rejected(self.check(end=False, late_line=False), "end")

    def test_missing_engine_shutdown_rejected(self):
        log = block(HYBRID, HYBRID_ROWS).replace("R5NATIVE end", "R5NATIVE cut")
        self.rejected(run_checker(log, "hybrid"), "shutdown")

    def test_removed_lines_rejected(self):
        for removed, token in (("ev d3d11ctx Draw", "removed-row"), ("stack 82000001", "missing stack")):
            log = "\n".join(l for l in block(HYBRID, HYBRID_ROWS).splitlines() if removed not in l)
            self.rejected(run_checker(log, "hybrid"), token)

    def test_removed_required_family_rejected(self):
        self.rejected(self.check([EV_PRESENT, EV_CTX, EV_DEV]), "11On12 submission")
        self.rejected(self.check([EV_ON12, EV_CTX, EV_DEV]), "execute12")


class CreationAndArmingTest(V2Case):
    def test_unaccounted_device_rejected(self):
        self.rejected(self.check(cdb_args={"create11": (APP,)}), "device11 creations")
        self.rejected(self.check(R4, R4_ROWS, "r4", cdb_args={"create11": (APP, APP)}), "device11 creations")

    def test_internal_call_through_not_counted(self):
        inner = "d3d11!D3D11CreateDeviceImpl+0x5c (00007ffb`00000001)"
        self.accepted(self.check(R4, R4_ROWS, "r4", cdb_args={"create11": (APP, inner)}))

    def test_no_creation_hit_rejected(self):
        rows = dict(HYBRID_ROWS, on12=0)
        self.rejected(self.check(rows=rows, cdb_args={"on12_create": 0}), "no D3D11 device creation")

    def test_direct_core_device_rejected(self):
        self.rejected(self.check(cdb_args={"create11": (("core", "foreign!Make+0x10"),)}),
                      "device11 creations")

    def test_other_export_route_rejected(self):
        self.rejected(self.check(cdb_args={"create11": (("fromd3d12", "dxgi!Effect+0x10"),)}),
                      "device11 creations")

    def test_core_breakpoint_must_have_hit(self):
        self.rejected(self.check(cdb_args={"core": 0}), "D3D11CoreCreateDevice breakpoint")

    def test_tail_record_required_once(self):
        for tail in ((), ((0, 0), (0, 0))):
            self.rejected(self.check(cdb_args={"tail": tail}), "teardown tail record")

    def test_nonzero_tail_rejected(self):
        for tail, call in (((1, 0), "d3d11ctx ClearState x.dll+0x1 x1"),
                           ((0, 1), "d3d12 ExecuteCommandLists x.dll+0x1 x1")):
            self.rejected(self.check(cdb_args={"tail": (tail,), "tail_calls": (call,)}),
                          "calls after the late line")

    def test_tail_before_exit_hit_does_not_count(self):
        text = cdb_for(HYBRID, HYBRID_ROWS, "hybrid", tail=())
        text = text.replace("R5EXT exit=0", "R5TAIL d3d11=0 d3d12=0\nR5EXT exit=0")
        self.rejected(self.check(cdb_text=text), "teardown tail record")

    def test_unresolved_breakpoint_is_not_armed(self):
        self.rejected(self.check(cdb_args={"resolved": False}), "never armed")

    def test_engine_exit_hit_required(self):
        for codes in ((1,), ()):
            self.rejected(self.check(cdb_args={"exit_codes": codes}), "engine-exit")


class PresentTest(V2Case):
    def test_present_internal_accepts(self):
        self.accepted(self.check(HYBRID + [EV_DXGI]))

    def test_two_submissions_per_present_accepted(self):
        self.accepted(self.check(HYBRID + [EV_DXGI[:7] + (2 * 544 + 1,) + EV_DXGI[8:]]))

    def test_present_internal_above_twice_presents_plus_one_rejected(self):
        self.rejected(self.check(HYBRID + [EV_DXGI[:7] + (2 * 544 + 2,) + EV_DXGI[8:]]), "present-internal")

    def test_dxgi_outside_present_rejected(self):
        for origin in ("runtime:dxgi.dll/foreign", "runtime:dxgi.dll/dxgi", "present-internal/ours"):
            event = EV_DXGI[:6] + (origin, 1, "8100a30e")
            self.rejected(self.check(HYBRID + [event]), "unattributed-submission")
        call = EV_CTX[:6] + ("runtime:dxgi.dll", 1, "82000009")
        self.rejected(self.check(HYBRID + [call]), "unattributed-d3d11")


class PresentInternalD3D11Test(V2Case):
    DRAW = ("d3d11ctx", "DrawInstanced", "game", "imm", "main", "outside", "present-internal", 459, "8200d500")
    VIEW = ("d3d11dev", "CreateRenderTargetView", "game", "dev", "main", "outside", "present-internal",
            459, "83006500")

    def test_accepted_and_counted_on_r4_and_hybrid(self):
        for events, rows, mode in ((R4, R4_ROWS, "r4"), (HYBRID, HYBRID_ROWS, "hybrid")):
            summary = self.accepted(self.check(events + [self.DRAW, self.VIEW], rows, mode))
            self.assertIn("present_internal=0+918", summary)

    def test_dxgi_outside_present_rejected(self):
        for event in (self.DRAW, self.VIEW):
            outside = event[:6] + ("runtime:dxgi.dll",) + event[7:]
            self.rejected(self.check(R4 + [outside], R4_ROWS, "r4"), "unattributed-d3d11")

    def test_never_native(self):
        self.rejected(self.check(NATIVE + [self.DRAW], NATIVE_ROWS, "native"), "native-claim")

    def test_off_the_immediate_context_rejected(self):
        for context in ("def1", "other3", "diag1"):
            event = self.DRAW[:3] + (context,) + self.DRAW[4:]
            self.rejected(self.check(R4 + [event], R4_ROWS, "r4"), "off the immediate context")

    def test_other_modules_inside_present_keep_their_rules(self):
        for origin in ("foreign:x.dll", "tool:rtsshooks64.dll"):
            event = self.DRAW[:6] + (origin,) + self.DRAW[7:]
            self.rejected(self.check(R4 + [event], R4_ROWS, "r4"), "unattributed-d3d11")

    def test_live_query_rule_still_applies(self):
        query = ("d3d11ctx", "End", "game", "imm", "main", "outside", "present-internal", 1, "8200e500")
        self.rejected(self.check(HYBRID + [query]), "translated-query")
        self.accepted(self.check(R4 + [query], R4_ROWS, "r4"))


class RuntimeSwapchainTest(V2Case):
    QUERY = ("d3d11ctx", "End", "resize", "imm", "main", "outside", "runtime-swapchain", 1, "8201c500")
    CREATE = ("d3d11dev", "CreateQuery", "startup", "dev", "main", "outside", "runtime-swapchain", 9,
              "83015000")

    def test_accepted_on_r4_and_reported_apart(self):
        summary = self.accepted(self.check(R4 + [self.QUERY, self.CREATE], R4_ROWS, "r4"))
        self.assertIn("present_internal=0+0 runtime_swapchain=10", summary)

    def test_hybrid_and_native_reject(self):
        for event in (self.QUERY, self.CREATE):
            self.rejected(self.check(HYBRID + [event]), "unattributed-d3d11")
        self.rejected(self.check(NATIVE + [self.CREATE], NATIVE_ROWS, "native"), "native-claim")

    def test_dxgi_outside_the_scopes_rejected(self):
        for event in (self.QUERY, self.CREATE):
            outside = event[:6] + ("runtime:dxgi.dll",) + event[7:]
            self.rejected(self.check(R4 + [outside], R4_ROWS, "r4"), "unattributed-d3d11")

    def test_other_module_inside_the_scope_rejected(self):
        for origin in ("foreign:x.dll", "tool:rtsshooks64.dll", "driver:nvapi64_impl.dll"):
            event = self.QUERY[:6] + (origin,) + self.QUERY[7:]
            self.rejected(self.check(R4 + [event], R4_ROWS, "r4"), "unattributed-d3d11")

    def test_off_the_immediate_context_rejected(self):
        event = self.QUERY[:3] + ("def1",) + self.QUERY[4:]
        self.rejected(self.check(R4 + [event], R4_ROWS, "r4"), "off the immediate context")


class AllowanceTest(V2Case):
    def r4(self, events, extra=ALLOW):
        return self.check(R4 + events, R4_ROWS, "r4", extra=extra)

    def test_allowed_per_slot_and_reported(self):
        summary = self.accepted(self.r4([EV_RTSS, EV_NVAPI]))
        self.assertIn("nvapi64_impl.dll(driver)[CreateBuffer=2]", summary)
        self.assertIn("rtsshooks64.dll(tool)[ClearRenderTargetView=59]", summary)

    def test_nothing_allowed_by_default(self):
        self.rejected(self.r4([EV_RTSS], extra=()), "ClearRenderTargetView=59 REFUSED")

    def test_other_slot_of_allowed_module_rejected(self):
        for slot in ("Draw", "Dispatch", "ExecuteCommandList", "CopyResource"):
            event = EV_RTSS[:1] + (slot,) + EV_RTSS[2:]
            self.rejected(self.r4([event]), "unattributed-d3d11")
        swapped = EV_NVAPI[:1] + ("CreateTexture2D",) + EV_NVAPI[2:]
        self.rejected(self.r4([swapped]), "unattributed-d3d11")

    def test_bare_module_name_and_execute_slot_refused(self):
        for value in ("rtsshooks64.dll", "rtsshooks64.dll:ExecuteCommandList"):
            self.rejected(self.r4([], extra=["--allow-tools", value]), "want module:Slot")

    def test_submission_from_allowed_module_rejected(self):
        for origin in ("tool:rtsshooks64.dll/foreign", "driver:nvapi64_impl.dll/foreign"):
            event = EV_DXGI[:6] + (origin, 1, "8100a30f")
            self.rejected(self.check(HYBRID + [event], extra=ALLOW), "D3D12=1 REFUSED")

    def test_other_foreign_module_still_rejected(self):
        event = EV_CTX[:6] + ("foreign:other.dll", 1, "82000008")
        self.rejected(self.check(HYBRID + [event], extra=ALLOW), "unattributed-d3d11")

    def test_allowances_cannot_make_native(self):
        self.rejected(self.check(NATIVE + [EV_RTSS], NATIVE_ROWS, "native", extra=ALLOW), "native-claim")


class DiagnosticTest(V2Case):
    def test_requested_capture_reported_separately(self):
        summary = self.accepted(self.check(HYBRID + [EV_DIAG], extra=["--diag", "game/outside"]))
        self.assertIn("diagnostic=55", summary)

    def test_unrequested_capture_rejected(self):
        self.rejected(self.check(HYBRID + [EV_DIAG]), "no capture requested")

    def test_other_phase_view_or_thread_rejected(self):
        for event in (EV_DIAG[:2] + ("loading",) + EV_DIAG[3:], EV_DIAG[:5] + ("main",) + EV_DIAG[6:],
                      EV_DIAG[:4] + ("worker",) + EV_DIAG[5:]):
            self.rejected(self.check(HYBRID + [event], extra=["--diag", "game/outside"]), "diagnostic")


def ctx_event(slot, context="imm", family="d3d11ctx", count=1, origin="engine", stack="8200aaaa"):
    return (family, slot, "game", context, "main", "outside", origin, count, stack)


class TranslatedWorkTest(V2Case):
    def test_query_rejected_in_live(self):
        for event in (ctx_event("CreateQuery", "dev", "d3d11dev"), ctx_event("Begin"), ctx_event("End")):
            self.rejected(self.check(HYBRID + [event]), "translated-query")

    def test_deferred_list_rejected_in_live(self):
        pool = [ctx_event("FinishCommandList", "def1", stack="8200aaab"),
                ctx_event("ExecuteCommandList", stack="8200aaac")]
        self.rejected(self.check(HYBRID + pool), "recorded outside the capture")
        self.rejected(self.check(HYBRID + pool[1:], executed=[("def1", 1)]), "recorded by def1 executed")
        self.rejected(self.check(HYBRID + pool[1:], executed=[("unknown", 1)]), "recorded by unknown executed")

    def test_capture_slack_does_not_hide_a_translated_list(self):
        events = [ctx_event("FinishCommandList", "diag1", count=2, stack="8200aaab"),
                  ctx_event("ExecuteCommandList", stack="8200aaac")]
        self.rejected(self.check(HYBRID + events, executed=[("def1", 1)], extra=["--diag", "game/outside"]),
                      "recorded by def1 executed")

    def test_tool_and_driver_queries_and_lists_rejected(self):
        for origin in ("tool:imgui", "tool:overlay.dll", "driver:nvapi64_impl.dll"):
            extra = ["--allow-tools", "overlay.dll:Begin,nvapi64_impl.dll:Begin"]
            self.rejected(self.check(HYBRID + [ctx_event("Begin", origin=origin)], extra=extra),
                          "translated-query")
            listed = ctx_event("FinishCommandList", "def1", origin=origin, stack="8200aaab")
            self.rejected(self.check(HYBRID + [listed], extra=extra), "translated-list")

    def test_missing_executed_line_rejected(self):
        event = ctx_event("ExecuteCommandList", stack="8200aaac")
        self.rejected(self.check(HYBRID + [event], executed=[]), "executed-by-owner")

    def test_capture_list_accepted(self):
        capture = [ctx_event("FinishCommandList", "diag1", stack="8200aaab"),
                   ctx_event("ExecuteCommandList", stack="8200aaac")]
        self.accepted(self.check(HYBRID + capture, extra=["--diag", "game/outside"]))

    def test_translated_world_may_query(self):
        self.accepted(self.check(HYBRID + [ctx_event("Begin")], world="r4"))
        self.accepted(self.check(R4 + [ctx_event("Begin")], R4_ROWS, "r4"))

    def test_world_line_required(self):
        log = block(HYBRID, HYBRID_ROWS).replace(" world=static", "")
        rc, _, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("need one R5NATIVE active", out)


class ProbeStopTest(unittest.TestCase):
    def test_every_probe_stop_is_rejected(self):
        for stop in ("invalid_flags", "core_init", "cancelled", "allocator_missing", "stage_pair",
                     "blender_missing", "legacy_buffer", "texture_load", "pn_pair", "guard_missing",
                     "render_target", "m2c_reload_mismatch", "m2c_level", "m2c_neg_frame_none",
                     "device_reset", "stream_unallocated", "m2c_asset_error"):
            for expect in ("hybrid", "r4", "native"):
                log = synth(HYBRID_ROWS, mode="probe", stop=stop, end=False)
                rc, _, out = run_checker(log, expect)
                self.assertEqual(rc, 1, out)
                self.assertNotIn("unknown-stop", out)
                if expect != "native":
                    self.assertIn("probe-log", out)
                    self.assertIn("stop-marker", out)

    def test_removed_stop_site_is_unknown(self):
        for stop in ("deferred", "dynamic_stream", "quad_ib"):
            rc, _, out = run_checker(synth(HYBRID_ROWS, mode="probe", stop=stop, end=False), "hybrid")
            self.assertEqual(rc, 1)
            self.assertIn("unknown-stop", out)

    def test_negative_control_markers_rejected(self):
        for marker in ("! M2B error: luabind allocator not registered", "! M2B metadata fault=stage_pair",
                       "M2B negative blender removed=1", "MDIGEST error required_blender_missing x",
                       "! M2C error: legacy upload differs", "! M2C fault=m2c_asset_error",
                       "M2C negative constant id=1", "M2C mismatch material id=1",
                       "MCAT verdict=FAIL equal=1 errors=6"):
            log = block(HYBRID, HYBRID_ROWS) + "[22.12.26 01:00:00.000] [1] " + marker + "\n"
            rc, _, out = run_checker(log, "hybrid")
            self.assertEqual(rc, 1, out)
            self.assertIn("fatal-scan", out)


class ReconcileTest(unittest.TestCase):
    def setUp(self):
        self.totals = totals(HYBRID)

    def compare(self, text):
        return reconcile.compare(reconcile.parse_cdb(text), self.totals, HYBRID_ROWS)

    def test_equal(self):
        self.assertEqual(self.compare(cdb()), [])

    def test_missed_on12_submission(self):
        self.assertTrue(any("ecl_on12" in e for e in self.compare(cdb(on12=548))))

    def test_extra_device(self):
        self.assertTrue(any("on12 creations" in e for e in self.compare(cdb(on12_create=2))))

    def test_foreign_module(self):
        self.assertTrue(any("+foreign" in e for e in self.compare(cdb(extra=(("overlay!Submit", 1),)))))

    def test_symbol_warnings_split_lines(self):
        noise = "*** WARNING: Unable to verify checksum for x\n"
        text = cdb(create11=(noise + "d3d11!Impl",)).replace(
            "q=00000000000000aa", "q=" + noise + "00000000000000aa", 1)
        self.assertEqual(self.compare(text), [])

    def test_debug_layer_wrapper_frames_skipped(self):
        text = cdb().replace(THUNK, THUNK + "\nD3D12SDKLayers!NDebug::CCommandQueue::ExecuteCommandLists\n" + THUNK)
        self.assertEqual(self.compare(text), [])

    def test_debug_layer_replay_counted_once(self):
        held = cdb(engine=544, on12=546) + "\n".join([
            "R5EXT ecl q=00000000000000aa n=1", "Call Site",
            "D3D12Core!CCommandQueue<0>::ExecuteCommandLists",
            "D3D12SDKLayers!NDebug::CCommandQueue::DeferredCommand<void>", "R5EXT end", ""])
        totals_ = dict(self.totals, ecl_replay=1)
        self.assertEqual(reconcile.compare(reconcile.parse_cdb(held), totals_, HYBRID_ROWS), [])

    def test_present_submissions_matched_by_stack(self):
        ext = reconcile.parse_cdb(cdb(present=1))
        self.assertEqual((ext["present"], ext["other"]), (1, []))

    def test_never_armed(self):
        self.assertTrue(self.compare(cdb().replace("R5EXT armed", "")))


if __name__ == "__main__":
    unittest.main()

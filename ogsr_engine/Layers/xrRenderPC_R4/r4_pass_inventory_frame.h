#pragma once
#include "../../Include/r5_diag_gate.h"
// Opt-in R4 pass inventory, frame control and report (Claude Sonnet 5.5). Diagnostic only.
// Include after stdafx.h. Collection is in r4_pass_inventory.h; read that header for what seq means.
//
// Enable:
//   -r4_pass_inventory                  exact switch; everything stays off without it.
//   -r4_attach_dump_frames <i,j,...>    required, same list the attachment dump uses
//                                       (ImmersionReplay::PlayFrameIndex(), at most 16, decimal).
//                                       -r4_attach_dump_dir is NOT required and is not used.
// Off cost: PIX_EVENT scopes do one relaxed atomic load; no GPU work, no allocation, no file.
// A R4LAYOUT block follows "R4PASS end" (same frame window): one line per unique
// vertex layout actually bound at CBackend::Render, plus unknown/end lines; see
// r4_layout_inventory.h. R4PASS lines themselves are unchanged.
//
// Output is Msg lines in the engine log, one block per selected frame, in this order:
//   R4PASS begin play=<p> dev=<d>
//   R4PASS evt <n> seq=<begin>-<end|open> view=<main|pip|frame> ctx=<id> kind=<imm|def> thr=<t>
//              depth=<k> draws=<own> incl=<inclusive> <PIX name>            (sorted by begin seq)
//   R4PASS ctxdraws view=<v> ctx=<id> kind=<imm|def> total=<n> unscoped=<n>  (only non-zero)
//   R4PASS end play=<p> play_at_end=<q> dev=<d> events=<n> dropped=<n> open=<n> bad_ctx=<n>
// Init problems are logged as "R4PASS error init ..." and disable the tool.
// Parsing: split on spaces; "evt" lines carry key=value pairs and the last token is the event name.
// seq values are unique within a block, start at 1 and are a total CPU-order of scope boundaries.
// draws counts CBackend::Render calls issued (or recorded, for a deferred context) while the scope
// was the innermost open scope on its own context; incl adds all descendant scopes on that context.
// Limits (see r4_pass_inventory.h for the ordering caveat):
//  - Only existing PIX_EVENT names exist; no pass is invented. Unnamed work shows up as unscoped
//    draws, or not at all if it issues no counted draw (copies, clears, dispatches are not counted).
//  - Frame window: CRender::Begin to just before Present. Earlier and later events are not seen.
//    view=frame is any scope outside a CRender::Render call (forward, HUD, UI, post).
//  - A deferred-context scope is not linked to the immediate scope that spawned or executed it;
//    only the seq ranges allow a manual correlation. Its seq is recording order, not execution.
//  - The draw count follows the same sites as r4draw::submitted()/r4casters::submitted(); extra
//    mirror draws of -r4_final/-r4_twin, 11On12 bridge work and r5_compose draws are not counted.
//  - Event capacity is r4pass::kMaxEvents per frame; overflow is reported as dropped.
//  - Flush runs on the render thread after the frame window closes; scopes still open are printed
//    as "open". The play index is read at Begin; play_at_end reports a mismatch if it moved.
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <algorithm>
#include <string>
#include <vector>
#include <shellapi.h>
#include "r4_pass_inventory.h"
#include "r4_layout_inventory.h"
#include "../../xrGame/ImmersionReplay.h"

namespace r4pass {

struct Cfg {
    bool on = false;
    std::vector<int> frames;
    bool open = false;      // a frame window is currently active
    int play = -1;
    unsigned dev = 0;
    unsigned blocks = 0;
};
inline Cfg& cfg() { static Cfg c; return c; }

inline bool init() {
    Cfg& c = cfg();
    int argc = 0;
    wchar_t** argv = r5_diag_gate::argv(&argc);
    bool sw = false, hasFrames = false;
    std::wstring framesArg;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (!std::wcscmp(argv[i], L"-r4_pass_inventory")) sw = true;
            else if (!std::wcscmp(argv[i], L"-r4_attach_dump_frames") && i + 1 < argc) { framesArg = argv[i + 1]; hasFrames = true; }
        }
        LocalFree(argv);
    }
    if (!sw) return false;
    if (!hasFrames) { Msg("R4PASS error init -r4_pass_inventory needs -r4_attach_dump_frames; disabled"); return false; }
    size_t i = 0;
    while (i <= framesArg.size()) {
        size_t j = framesArg.find(L',', i);
        if (j == std::wstring::npos) j = framesArg.size();
        const std::wstring tok = framesArg.substr(i, j - i);
        wchar_t* end = nullptr;
        const long v = tok.empty() ? -1 : std::wcstol(tok.c_str(), &end, 10);
        if (tok.empty() || *end || v < 0 || v > 100000000 || c.frames.size() >= 16) {
            Msg("R4PASS error init bad frame list (decimal indices, at most 16); disabled");
            c.frames.clear();
            return false;
        }
        c.frames.push_back(static_cast<int>(v));
        i = j + 1;
    }
    Msg("R4PASS enabled frames=%u", unsigned(c.frames.size()));
    return true;
}

inline bool enabled() {
    static const bool on = (cfg().on = init());
    return on;
}

inline const char* viewName(unsigned v) { return v == kMain ? "main" : v == kPip ? "pip" : "frame"; }

// R4LAYOUT block, emitted after "R4PASS end" without touching any R4PASS line.
// One line per unique vertex layout bound at a CBackend::Render call while the
// window was active (detail, dynamic, instanced multi-stream and UI paths all
// note at their r4pass::draw site), plus an unknown line for draws with no usable
// declaration. Reconciliation: per view, layout totals + unknown total equals the
// R4PASS ctxdraws totals, because every note sits next to an r4pass::draw behind
// the same active check. See r4_layout_inventory.h for the parser contract.
inline void emitLayouts(const Cfg& c, bool complete) {
    uint32_t unknown[3] = {};
    uint32_t badCtx = 0, seen = 0;
    r4layout::totals(unknown, badCtx, seen);
    Msg("R4LAYOUT begin play=%d dev=%u%s", c.play, c.dev, complete ? "" : " incomplete=1");
    r4layout::visit([](const r4layout::Layout& l) {
        char strides[160]{};
        if (!l.stridesKnown)
            std::snprintf(strides, sizeof(strides), "?");
        else {
            char* p = strides;
            size_t left = sizeof(strides);
            for (unsigned i = 0; i < l.strideCount && left > 1; ++i) {
                const int w = std::snprintf(p, left, "%s%u", i ? "," : "", l.strides[i]);
                if (w <= 0) break;
                p += static_cast<size_t>(w) < left ? static_cast<size_t>(w) : left - 1;
                left = static_cast<size_t>(sizeof(strides) - static_cast<size_t>(p - strides));
            }
        }
        char elems[1024];
        {
            char* p = elems;
            size_t left = sizeof(elems);
            for (unsigned i = 0; i < l.elemCount && left > 1; ++i) {
                const r4layout::Elem& e = l.elems[i];
                const int w = std::snprintf(p, left, "%ss%u.%u.%s.%s%u.%c.%u", i ? "," : "",
                    e.stream, e.offset, level_geometry::typeName(e.type), level_geometry::usageName(e.usage),
                    e.usageIndex, e.slotClass ? 'i' : 'v', e.step);
                if (w <= 0) break;
                p += static_cast<size_t>(w) < left ? static_cast<size_t>(w) : left - 1;
                left = static_cast<size_t>(sizeof(elems) - static_cast<size_t>(p - elems));
            }
            if (!l.elemCount) std::snprintf(elems, sizeof(elems), "-");
        }
        Msg("R4LAYOUT layout %u hash=%08x nelem=%u nstream=%u sok=%u bad=%u main=%u pip=%u frame=%u total=%u strides=%s elems=%s",
            l.firstSeen, l.hash, l.elemCount, l.strideCount, l.stridesKnown ? 1u : 0u, l.bad,
            l.views[r4pass::kMain], l.views[r4pass::kPip], l.views[r4pass::kFrame],
            l.views[0] + l.views[1] + l.views[2], strides, elems);
    });
    Msg("R4LAYOUT unknown main=%u pip=%u frame=%u total=%u", unknown[r4pass::kMain], unknown[r4pass::kPip], unknown[r4pass::kFrame],
        unknown[0] + unknown[1] + unknown[2]);
    Msg("R4LAYOUT end play=%d dev=%u layouts=%u bad_ctx=%u", c.play, c.dev, seen, badCtx);
}

inline void flush(bool complete) {
    Cfg& c = cfg();
    State& s = st();
    s.active.store(false, std::memory_order_seq_cst); // stop new scopes and draws first
    const unsigned n = std::min<unsigned>(s.count.load(), kMaxEvents);
    const unsigned dropped = s.count.load() > kMaxEvents ? s.count.load() - kMaxEvents : 0u;
    std::vector<unsigned> order;
    order.reserve(n);
    std::vector<unsigned> incl(n);
    unsigned open = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (!s.ev[i].beginSeq.load()) continue; // allocated but never published
        order.push_back(i);
        incl[i] = s.ev[i].draws.load();
        if (!s.ev[i].endSeq.load()) ++open;
    }
    for (unsigned i : order) {
        const unsigned own = s.ev[i].draws.load();
        int p = s.ev[i].parent;
        for (unsigned guard = 0; p >= 0 && guard < kMaxEvents; ++guard) { incl[p] += own; p = s.ev[p].parent; }
    }
    std::sort(order.begin(), order.end(), [&](unsigned a, unsigned b) { return s.ev[a].beginSeq.load() < s.ev[b].beginSeq.load(); });
    Msg("R4PASS begin play=%d dev=%u%s", c.play, c.dev, complete ? "" : " incomplete=1");
    unsigned serial = 0;
    for (unsigned i : order) {
        const Event& e = s.ev[i];
        unsigned depth = 0;
        for (int p = e.parent; p >= 0 && depth < 64; p = s.ev[p].parent) ++depth;
        const unsigned endSeq = e.endSeq.load();
        char endTxt[16];
        if (endSeq) std::snprintf(endTxt, sizeof(endTxt), "%u", endSeq); else std::snprintf(endTxt, sizeof(endTxt), "open");
        Msg("R4PASS evt %u seq=%u-%s view=%s ctx=%u kind=%s thr=%u depth=%u draws=%u incl=%u %s", serial++, e.beginSeq.load(), endTxt,
            viewName(e.view), e.ctx, e.ctx == CHW::IMM_CTX_ID ? "imm" : "def", e.thread, depth, e.draws.load(), incl[i], e.name ? e.name : "?");
    }
    for (unsigned v = 0; v < kViews; ++v)
        for (unsigned ctx = 0; ctx < kMaxCtx; ++ctx) {
            const unsigned t = s.total[v][ctx].load();
            if (t) Msg("R4PASS ctxdraws view=%s ctx=%u kind=%s total=%u unscoped=%u", viewName(v), ctx, ctx == CHW::IMM_CTX_ID ? "imm" : "def", t, s.unscoped[v][ctx].load());
        }
    Msg("R4PASS end play=%d play_at_end=%d dev=%u events=%u dropped=%u open=%u bad_ctx=%u", c.play, ImmersionReplay::PlayFrameIndex(), Device.dwFrame,
        unsigned(order.size()), dropped + s.dropped.load(), open, s.badCtx.load());
    emitLayouts(c, complete);
    c.open = false;
    ++c.blocks;
}

// CRender::Begin. Starts a window when this replay frame is selected. At most 64 blocks per run.
inline void beginFrame() {
    if (!enabled()) return;
    Cfg& c = cfg();
    if (c.open) flush(false); // previous window never reached endFrame
    const int play = ImmersionReplay::PlayFrameIndex();
    if (c.blocks >= 64 || play < 0 || std::find(c.frames.begin(), c.frames.end(), play) == c.frames.end()) return;
    reset();
    r4layout::reset();
    c.play = play; c.dev = Device.dwFrame; c.open = true;
    st().active.store(true, std::memory_order_seq_cst);
}

// Just before Present in CRender::End.
inline void endFrame() {
    if (!cfg().on || !cfg().open) return;
    flush(true);
}

// Marks the view of everything opened inside CRender::Render (restored on exit, including early returns).
class ViewGuard {
    unsigned prev = kFrame;
    bool set = false;
public:
    explicit ViewGuard(bool pip) {
        if (!active()) return;
        State& s = st();
        prev = s.view.exchange(pip ? kPip : kMain, std::memory_order_relaxed);
        set = true;
    }
    ~ViewGuard() { if (set && active()) st().view.store(prev, std::memory_order_relaxed); }
    ViewGuard(const ViewGuard&) = delete;
    ViewGuard& operator=(const ViewGuard&) = delete;
};

} // namespace r4pass

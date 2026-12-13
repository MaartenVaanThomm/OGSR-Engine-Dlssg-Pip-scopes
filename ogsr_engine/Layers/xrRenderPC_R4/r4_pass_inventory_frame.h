#pragma once
// Opt-in R4 pass inventory, frame control and report (Claude Sonnet 5.5). Diagnostic only.
// Include after stdafx.h. Collection is in r4_pass_inventory.h; read that header for what seq means.
//
// Enable:
//   -r4_pass_inventory                  exact switch; everything stays off without it.
//   -r4_attach_dump_frames <i,j,...>    required, same list the attachment dump uses
//                                       (ImmersionReplay::PlayFrameIndex(), at most 16, decimal).
//                                       -r4_attach_dump_dir is NOT required and is not used.
// Off cost: PIX_EVENT scopes do one relaxed atomic load; no GPU work, no allocation, no file.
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
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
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

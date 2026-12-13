#pragma once
// Opt-in R4 pass inventory, core (Claude Sonnet 5.5). Diagnostic only; N0 pass-order record.
// Std-only on purpose: this header is included by dxPixEventWrapper.h (through stdafx.h) and by
// dx10R_Backend_Runtime.h. Reporting and enabling live in r4_pass_inventory_frame.h.
//
// What it records: every PIX_EVENT / PIX_EVENT_CTX scope that opens while a selected frame is
// active, with a process-wide sequence number at scope open and close, the context id the scope
// was opened on, a per-run thread tag, the view (main, pip or frame = outside CRender::Render),
// and the number of CBackend::Render draw calls issued while the scope was the innermost open
// scope on its context. Release builds previously compiled PIX_EVENT to __noop; with this header
// the macro constructs a Scope whose off cost is one relaxed atomic load and a branch.
//
// Ordering meaning: seq is the order in which the CPU reached the scope boundary, across threads.
// It is NOT GPU execution order. Immediate-context scopes are in GPU order because that context is
// recorded and executed in call order. Deferred-context scopes (ctx != immediate) are recorded
// into a command list that runs later at ExecuteCommandList; this tool does not observe that call
// (CBackend::submit lives in R_Backend.h, outside its files), so their seq says when the list was
// recorded, not when it executes.
#include <atomic>
#include <cstdint>

namespace r4pass {

constexpr unsigned kMaxEvents = 4096; // scopes per selected frame; extra ones are counted in dropped
constexpr unsigned kMaxCtx = 32;      // R__NUM_CONTEXTS is 10; larger ids are counted in badCtx
enum View : unsigned { kMain = 0, kPip = 1, kFrame = 2, kViews = 3 };

struct Event {
    const char* name = nullptr;           // string literal from the PIX_EVENT macro
    std::atomic<std::uint32_t> beginSeq{0};
    std::atomic<std::uint32_t> endSeq{0}; // 0 = still open when read
    std::atomic<std::uint32_t> draws{0};  // draws issued while this was the innermost scope on ctx
    std::int32_t parent = -1;             // enclosing open scope on the same ctx, or -1
    std::uint32_t ctx = 0;
    std::uint32_t thread = 0;
    std::uint32_t view = kFrame;
};

struct State {
    std::atomic<bool> active{false};
    std::atomic<std::uint32_t> gen{0};    // bumped at each frame start; stale scopes are ignored
    std::atomic<std::uint32_t> seq{0};
    std::atomic<std::uint32_t> count{0};  // events allocated (may exceed kMaxEvents)
    std::atomic<std::uint32_t> dropped{0};
    std::atomic<std::uint32_t> badCtx{0};
    std::atomic<std::uint32_t> view{kFrame};
    std::atomic<std::int32_t> cur[kMaxCtx];                 // innermost open scope per ctx
    std::atomic<std::uint32_t> total[kViews][kMaxCtx];       // all draws per view and ctx
    std::atomic<std::uint32_t> unscoped[kViews][kMaxCtx];    // draws with no open scope on ctx
    Event ev[kMaxEvents];
};
inline State& st() { static State s; return s; }

inline bool active() { return st().active.load(std::memory_order_relaxed); }

inline unsigned threadTag() {
    static std::atomic<unsigned> next{0};
    static thread_local unsigned tag = next.fetch_add(1, std::memory_order_relaxed) + 1;
    return tag;
}

// Clears all counters. Call only from the render thread before setting active.
inline void reset() {
    State& s = st();
    s.gen.fetch_add(1, std::memory_order_relaxed);
    s.seq.store(0, std::memory_order_relaxed);
    s.count.store(0, std::memory_order_relaxed);
    s.dropped.store(0, std::memory_order_relaxed);
    s.badCtx.store(0, std::memory_order_relaxed);
    s.view.store(kFrame, std::memory_order_relaxed);
    for (unsigned c = 0; c < kMaxCtx; ++c) s.cur[c].store(-1, std::memory_order_relaxed);
    for (unsigned v = 0; v < kViews; ++v)
        for (unsigned c = 0; c < kMaxCtx; ++c) { s.total[v][c].store(0, std::memory_order_relaxed); s.unscoped[v][c].store(0, std::memory_order_relaxed); }
    for (unsigned i = 0; i < kMaxEvents; ++i) {
        Event& e = s.ev[i];
        e.name = nullptr; e.beginSeq.store(0, std::memory_order_relaxed); e.endSeq.store(0, std::memory_order_relaxed);
        e.draws.store(0, std::memory_order_relaxed); e.parent = -1; e.ctx = 0; e.thread = 0; e.view = kFrame;
    }
}

// One CBackend::Render draw call was issued (or recorded, for a deferred context) on ctx.
inline void draw(std::uint32_t ctx) {
    State& s = st();
    if (!s.active.load(std::memory_order_relaxed)) return;
    if (ctx >= kMaxCtx) { s.badCtx.fetch_add(1, std::memory_order_relaxed); return; }
    const unsigned v = s.view.load(std::memory_order_relaxed);
    s.total[v][ctx].fetch_add(1, std::memory_order_relaxed);
    const std::int32_t c = s.cur[ctx].load(std::memory_order_relaxed);
    if (c >= 0) s.ev[c].draws.fetch_add(1, std::memory_order_relaxed);
    else s.unscoped[v][ctx].fetch_add(1, std::memory_order_relaxed);
}

// RAII scope behind PIX_EVENT / PIX_EVENT_CTX. A scope belongs to one context and one thread at a
// time (the same assumption the PIX wrapper makes); nothing here takes a lock.
class Scope {
    std::int32_t idx = -1;
    std::int32_t prev = -1;
    std::uint32_t ctx = 0;
    std::uint32_t gen = 0;
public:
    Scope(std::uint32_t context, const char* name) {
        State& s = st();
        if (!s.active.load(std::memory_order_relaxed)) return;
        if (context >= kMaxCtx) { s.badCtx.fetch_add(1, std::memory_order_relaxed); return; }
        const std::uint32_t n = s.count.fetch_add(1, std::memory_order_relaxed);
        if (n >= kMaxEvents) { s.dropped.fetch_add(1, std::memory_order_relaxed); return; }
        gen = s.gen.load(std::memory_order_relaxed);
        ctx = context; idx = static_cast<std::int32_t>(n);
        Event& e = s.ev[n];
        e.name = name; e.ctx = context; e.thread = threadTag();
        e.view = s.view.load(std::memory_order_relaxed);
        prev = s.cur[context].exchange(idx, std::memory_order_relaxed);
        e.parent = prev;
        e.beginSeq.store(s.seq.fetch_add(1, std::memory_order_seq_cst) + 1, std::memory_order_release);
    }
    ~Scope() {
        if (idx < 0) return;
        State& s = st();
        if (s.gen.load(std::memory_order_relaxed) != gen) return; // frame ended or restarted meanwhile
        s.ev[idx].endSeq.store(s.seq.fetch_add(1, std::memory_order_seq_cst) + 1, std::memory_order_release);
        s.cur[ctx].store(prev, std::memory_order_relaxed);
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

} // namespace r4pass

#pragma once
// Opt-in R4 vertex-layout inventory, N0 milestone 4 (Muse Spark 1.3). Diagnostic only.
//
// Supplements the level-only LEVELINV inventory: LEVELINV describes static level
// geometry as loaded from the level containers, while R4LAYOUT records the actual
// vertex layouts bound at every CBackend::Render call during selected
// -r4_pass_inventory frames, including detail, dynamic, instanced (multi-stream)
// and UI draws.
//
// Wiring (owned files only, no new build registration):
//   - ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h includes the local
//     D3D adapter (r4_layout_adapter.h) and hooks the three r4pass::draw sites,
//     plus set_Vertices_Forced for the multi-stream stride snapshot.
//   - ogsr_engine/Layers/xrRenderPC_R4/r4_pass_inventory_frame.h resets this state
//     in beginFrame() and emits the R4LAYOUT block in flush().
// This header is API-neutral on purpose (only <atomic>/<cstdint>/<mutex> plus
// Include/level_geometry.h for portable element type/usage names); every
// D3D/DXGI conversion lives strictly in the local adapter.
//
// Parser contract (all lines space-separated key=value pairs):
//   R4LAYOUT begin play=<p> dev=<d> [incomplete=1]
//   R4LAYOUT layout <ord> hash=<hex> nelem=<n> nstream=<s> sok=<0|1> bad=<b>
//       main=<m> pip=<p> frame=<f> total=<t> strides=<s0,s0..|?> elems=<e,...>
//     <ord> is first-seen order within the frame (never a pointer, never sorted
//     by pointer). strides lists one effective per-stream stride per used input
//     slot, or "?" when a forced multi-stream draw has no snapshot. Each elem
//     token is s<stream>.<offset>.<type>.<usage><usageIndex>.<v|i>.<step>, with
//     portable type/usage names from level_geometry (typeName/usageName);
//     class v = per-vertex, i = per-instance.
//   R4LAYOUT unknown main=<m> pip=<p> frame=<f> total=<t>
//     draws with no usable declaration (null decl, empty dcl, the Vcount UI path)
//     plus any draws that overflowed the unique-layout capacity, so reconciliation
//     below still holds.
//   R4LAYOUT end play=<p> dev=<d> layouts=<n> bad_ctx=<c>
// Reconciliation: for each view, the sum of layout totals plus the unknown total
// equals the R4PASS ctxdraws totals for that view, because every note site sits
// next to an r4pass::draw site behind the same active check.
// Limits: at most kMaxLayouts unique layouts per frame (overflow folds into the
// unknown line, never truncates silently); at most kMaxElems elements per layout
// (extra elements count into bad); input slots >= kMaxStreams count into bad;
// deferred-context notes record in recording order under one mutex, so ordinals
// are CPU order, not GPU execution order, exactly like r4pass seq.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "../../Include/level_geometry.h"

namespace r4layout {

constexpr unsigned kMaxLayouts = 64; // unique layouts per selected frame
constexpr unsigned kMaxStreams = 8; // effective stride slots recorded
constexpr unsigned kMaxCtx = 32; // mirrors r4pass::kMaxCtx; larger ids -> badCtx
constexpr unsigned kMaxElems = level_geometry::maxElements; // 32

// Portable per-element fields. type/usage follow level_geometry numbering so
// typeName()/usageName() render them; slotClass 0 = per-vertex, 1 = per-instance.
struct Elem {
    uint8_t stream = 0;
    uint8_t type = level_geometry::TypeUnknown;
    uint8_t usage = level_geometry::UsageUnknown;
    uint8_t usageIndex = 0;
    uint8_t slotClass = 0;
    uint8_t step = 0;
    uint16_t offset = 0;
};

struct Layout {
    uint32_t hash = 0;
    uint16_t elemCount = 0;
    uint8_t strideCount = 0;
    bool stridesKnown = false;
    uint32_t bad = 0; // unmapped format/semantic/class, APPEND offsets, truncation
    uint32_t firstSeen = 0; // 1-based ordinal within the frame; orders output
    Elem elems[kMaxElems];
    uint32_t strides[kMaxStreams] = {};
    uint32_t views[3] = {}; // indexed by r4pass view: 0 main, 1 pip, 2 frame
};

struct State {
    std::mutex m;
    uint32_t seen = 0;
    uint32_t ordinal = 0;
    uint32_t unknownViews[3] = {};
    uint32_t badCtx = 0;
    Layout layouts[kMaxLayouts];
    uint32_t boundStrides[kMaxCtx][kMaxStreams] = {};
    uint8_t boundCount[kMaxCtx] = {};
    bool boundValid[kMaxCtx] = {};
};

inline State& st()
{
    static State s;
    return s;
}

inline uint32_t hashBytes(uint32_t h, const void* data, size_t n)
{
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i)
    {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

// Clears per-frame layouts, counts and the forced stride snapshots. Call only
// from the render thread at frame-window start (same place r4pass::reset runs).
inline void reset()
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    s.seen = 0;
    s.ordinal = 0;
    s.unknownViews[0] = s.unknownViews[1] = s.unknownViews[2] = 0;
    s.badCtx = 0;
    for (auto& l : s.layouts)
        l = Layout{};
    std::memset(s.boundStrides, 0, sizeof(s.boundStrides));
    std::memset(s.boundCount, 0, sizeof(s.boundCount));
    std::memset(s.boundValid, 0, sizeof(s.boundValid));
}

// Remembers a set_Vertices_Forced multi-stream binding for one context so the
// later Render note can report effective per-stream strides. CBackend keeps only
// the single-stream vb/vb_stride members, so without this snapshot forced draws
// (instanced flora) would report a wrong single stride.
inline void noteBound(unsigned ctx, unsigned count, const uint32_t* strides)
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    if (ctx >= kMaxCtx || strides == nullptr)
    {
        if (ctx >= kMaxCtx)
            ++s.badCtx;
        return;
    }
    if (count == 0 || count > kMaxStreams)
    {
        s.boundValid[ctx] = false; // unrepresentable: strides reported unknown
        s.boundCount[ctx] = 0;
        return;
    }
    s.boundCount[ctx] = static_cast<uint8_t>(count);
    std::memcpy(s.boundStrides[ctx], strides, count * sizeof(uint32_t));
    s.boundValid[ctx] = true;
}

// Records one indexed/non-indexed Render draw under the given r4pass view.
// Identity covers element contents plus effective strides only: no pointers, no
// addresses, so equal layouts from different declarations share one record and
// output order (firstSeen) never depends on pointer values. Layout overflow
// folds into the unknown line so per-view totals still reconcile with R4PASS.
inline void note(unsigned view, unsigned ctx, const Elem* elems, unsigned n, uint32_t vb_stride, bool forced, uint32_t bad)
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    if (ctx >= kMaxCtx)
    {
        ++s.badCtx;
        return;
    }
    if (view > 2)
        view = 2;
    if (n > kMaxElems)
        n = kMaxElems;

    uint32_t strides[kMaxStreams] = {};
    uint8_t sc = 0;
    bool known = true;
    if (forced)
    {
        if (s.boundValid[ctx])
        {
            sc = s.boundCount[ctx];
            std::memcpy(strides, s.boundStrides[ctx], sc * sizeof(uint32_t));
        }
        else
            known = false;
    }
    else
    {
        strides[0] = vb_stride;
        sc = 1;
    }

    uint32_t h = 2166136261u;
    h = hashBytes(h, elems, n * sizeof(Elem));
    h = hashBytes(h, strides, sc * sizeof(uint32_t));
    h = hashBytes(h, &sc, sizeof(sc));
    h = hashBytes(h, &known, sizeof(known));

    for (uint32_t i = 0; i < s.seen; ++i)
    {
        Layout& l = s.layouts[i];
        if (l.hash == h && l.elemCount == n && l.strideCount == sc && l.stridesKnown == known &&
            std::memcmp(l.elems, elems, n * sizeof(Elem)) == 0 && std::memcmp(l.strides, strides, sc * sizeof(uint32_t)) == 0)
        {
            ++l.views[view];
            return;
        }
    }
    if (s.seen >= kMaxLayouts)
    {
        ++s.unknownViews[view]; // overflow stays countable for reconciliation
        return;
    }
    Layout& l = s.layouts[s.seen++];
    l.hash = h;
    l.elemCount = static_cast<uint16_t>(n);
    l.strideCount = sc;
    l.stridesKnown = known;
    l.bad = bad;
    l.firstSeen = ++s.ordinal;
    std::memcpy(l.elems, elems, n * sizeof(Elem));
    std::memcpy(l.strides, strides, sc * sizeof(uint32_t));
    l.views[view] = 1;
}

// Records a draw with no usable declaration (null decl, empty dcl, UI Vcount path).
inline void noteUnknown(unsigned view, unsigned ctx)
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    if (ctx >= kMaxCtx)
    {
        ++s.badCtx;
        return;
    }
    ++s.unknownViews[view > 2 ? 2 : view];
}

// Frame-end snapshot for the R4LAYOUT report: per-view unknown totals, bad
// context count and stored layout count. Layout records themselves are visited
// with visit() below; both lock the same mutex, so the report is race-free.
inline void totals(uint32_t (&unknownViews)[3], uint32_t& badCtx, uint32_t& seen)
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    unknownViews[0] = s.unknownViews[0];
    unknownViews[1] = s.unknownViews[1];
    unknownViews[2] = s.unknownViews[2];
    badCtx = s.badCtx;
    seen = s.seen;
}

template <typename F> inline void visit(F&& f)
{
    State& s = st();
    std::lock_guard<std::mutex> g(s.m);
    for (uint32_t i = 0; i < s.seen; ++i)
        f(s.layouts[i]);
}

} // namespace r4layout

#pragma once
// N0 TREEINV helpers: stable identity for instanced-tree batches
// (docs/DX12_NATIVE_PLAN.md N0). LEVELINV/R4DRAW cannot identify instanced
// batches (they classify them as "instanced" fallbacks without geometry
// identity), so every FTreeVisual::DoRenderInstanced call emits one TREEINV
// side record in context call order when both r4pass::active() (a selected
// pass frame) and r4level::active (the level-inventory capture frame) hold.
// Otherwise two loads cost nothing and nothing is logged.
//
// Portable (standard headers only, no D3D/DXGI/Vulkan/xrCore types): the R4
// adapter in FtreeVisual.cpp fills r4level::GeometryRef/Selection and calls
// Msg. Hashing covers the ordered per-instance payload only: the first
// kInstanceFloats floats of each FloraVertData entry (the 4xfloat4 the shader
// consumes); the trailing stride-padding floats are excluded, and pointer
// values (entry addresses) are never hashed, only their contents.
//
// Parser contract: fixed lines
//   TREEINV tree <view> <frame> <ctx> <ord> <kind> <vb> <ib> <vbase> <ibase>
//       <shader> <countV> <startI> <pc> <lod> <lodcount> <swoff> <swverts>
//       <swtris> <inst> <digest> <name>
// view: main|pip|frame (r4pass view at call time). frame: Device.dwFrame.
// ctx: backend context id. ord: per-(frame,ctx) call order starting at 0.
// kind: st|pm (lod>=0 means pm). vb/ib: level container ids. vbase/ibase:
// member base offsets. shader: level shader id (0 = unknown). countV/startI/pc:
// actual call args (PM passes slide-window values). lod/lodcount/swoff/swverts/
// swtris: selected PM LOD (Selection convention: lod -1 and zeros when not
// progressive). inst: batch size. digest: FNV-1a over the ordered payloads,
// unknown when empty. name: visual debug name truncated to 63 chars (the digest
// covers the full name), unknown when empty; last field, read to end of line.
// Limits: the reducer joins to R4DRAW/R4CAST "instanced" fallbacks via
// view/ctx/ord privately (no R4DRAW ordinal is emitted here); cascade is not
// carried, only ctx; ordinals assume one recorder thread per context; Msg order
// across contexts is call order, not execution order.
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "../xrRenderPC_R4/r4_level_inventory.h"

namespace r4treeinv {
constexpr unsigned kUnknown = r4level::unknown;
constexpr unsigned kNameChars = 64; // incl. NUL; digest covers the full name
constexpr unsigned kCtxMax = 32; // backend contexts; larger ids skip the record
constexpr unsigned kInstanceFloats = 16; // of 20 FloraVertData floats; tail is stride padding

// FNV-1a 32-bit; stable across runs and hosts for identical bytes.
inline unsigned hashBytes(unsigned h, const void* data, size_t n) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}
inline unsigned digest(const char* s) {
    if (!s || !*s) return kUnknown;
    unsigned h = 2166136261u;
    for (; *s; ++s) { h ^= static_cast<unsigned char>(*s); h *= 16777619u; }
    return h;
}
inline unsigned hashFloats(unsigned h, const float* f, unsigned n) {
    return hashBytes(h, f, n * sizeof(float));
}

// Per-context per-frame call ordinals. One recorder thread per context (one
// CBackend per command list) makes the frame rollover race-free in practice.
struct Ordinals {
    std::atomic<unsigned> frame[kCtxMax];
    std::atomic<unsigned> seq[kCtxMax];
};
inline Ordinals& ordinals() { static Ordinals o; return o; }
inline unsigned nextOrdinal(unsigned ctx, unsigned frame) {
    Ordinals& o = ordinals();
    if (ctx >= kCtxMax) return 0;
    if (o.frame[ctx].load(std::memory_order_relaxed) != frame) {
        o.frame[ctx].store(frame, std::memory_order_relaxed);
        o.seq[ctx].store(0, std::memory_order_relaxed);
    }
    return o.seq[ctx].fetch_add(1, std::memory_order_relaxed);
}
} // namespace r4treeinv

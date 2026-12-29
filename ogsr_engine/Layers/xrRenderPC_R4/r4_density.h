#pragma once
#include "../../Include/r5_diag_gate.h"

// A submission-pressure control. Repeat exactly the same indexed geometry
// immediately, without rerunning traversal, changing visible objects or
// synthesizing any new caster. A depth test may reject the extra fragments.
// This is deliberately separate from instancing or actual scene density.
#include "../../Include/r4_stationary.h"

namespace r4density {
inline unsigned factor() {
    static const unsigned value = [] {
        wchar_t text[8]{};
        if (r5_diag_gate::envW(L"OGSR_R4_DENSITY", text, 8) != 1 ||
            (text[0] != L'1' && text[0] != L'2' && text[0] != L'4' && text[0] != L'8'))
            return 0u;
        return unsigned(text[0] - L'0');
    }();
    return value;
}

// A sun job can run inline or on a worker. Its graph is synchronous and
// owns one context for its lifetime. Never consult a global current view.
// One writer per (view,cascade) between frame joins. Flush on the main
// thread after all command lists have played, outside the timed interval.
inline unsigned visits[256][2][4]{};
inline void finish(unsigned frame) {
    if (!factor() || !r4_stationary::startFrame || frame - r4_stationary::startFrame != 325) return;
    for (unsigned i = 0; i != 256; ++i)
        for (unsigned v = 0; v != 2; ++v) {
            const auto& row = visits[i][v];
            Msg("R4DENSITY %u %s %u %u %u %u %u", r4_stationary::startFrame + 64 + i,
                v ? "main" : "pip", factor(), row[0], row[1], row[2], row[3]);
        }
}
struct Scope;
inline thread_local Scope* active = nullptr;
struct Scope {
    Scope* previous;
    unsigned frame, multiplier, calls = 0;
    bool pip, normal = false;
    int cascade;
    Scope(unsigned f, bool p, int c)
        : previous(active), frame(f), multiplier(factor()), pip(p), cascade(c) {
        active = multiplier && r4_stationary::startFrame &&
            f >= r4_stationary::startFrame && f - r4_stationary::startFrame < 400 ? this : nullptr;
    }
    Scope(const Scope&) = delete;
    ~Scope() {
        active = previous;
        if (multiplier && r4_stationary::startFrame) {
            const unsigned offset = frame - r4_stationary::startFrame - 64;
            if (offset < 256) {
                unsigned& slot = visits[offset][pip ? 0 : 1][cascade + 1];
                slot = slot ? ~0u : calls;
            }
        }
    }
};
inline void extra(ID3D11DeviceContext* ctx, unsigned count, unsigned start, int base) {
    if (!active || !active->normal) return;
    ++active->calls;
    for (unsigned i = 1; i < active->multiplier; ++i)
        ctx->DrawIndexed(count, start, base);
}
}

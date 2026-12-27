// Reflection pass helpers without a device. Author: Claude Opus 5.6.
#pragma once

#include <algorithm>
#include <cmath>

namespace level_ssr
{
struct Rect
{
    long left = 0, top = 0, right = 0, bottom = 0;
};

// The trace runs at 1/divisor of the picture (ssfx_ssr_1 x), so the scope's
// scissor shrinks with it: CRender::ApplyPipScissorScaled, 4 px of margin.
inline Rect traceScissor(const Rect& scissor, float divisor, long width, long height)
{
    const float div = (std::max)(1.f, divisor);
    const auto low = [&](long v) { return (std::max)(0L, static_cast<long>(std::floor(static_cast<float>(v) / div)) - 4); };
    const auto high = [&](long v, long limit) {
        return (std::min)(limit, static_cast<long>(std::ceil(static_cast<float>(v) / div)) + 4);
    };
    return {low(scissor.left), low(scissor.top), high(scissor.right, width), high(scissor.bottom, height)};
}
} // namespace level_ssr

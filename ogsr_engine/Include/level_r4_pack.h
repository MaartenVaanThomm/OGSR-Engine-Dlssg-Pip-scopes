#pragma once
// R4 keeps a model's normal, tangent and binormal as bytes (FSkinned.cpp:22-54,
// q_N after normalize_safe) and its shader reads 2 * q / 255 - 1 (skin.h). The
// Vulkan route feeds its float vertices the same values (omission review S06, S07).
// Std only; tests/test_level_r4_pack.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <cmath>
#include <limits>

namespace level_r4_pack
{
inline void direction(const float (&in)[3], float (&out)[3])
{
    float n[3]{in[0], in[1], in[2]};
    // A nonfinite vector is left as it is for the validator to reject: no byte holds it.
    if (!std::isfinite(n[0]) || !std::isfinite(n[1]) || !std::isfinite(n[2]))
    {
        for (int i = 0; i < 3; ++i)
            out[i] = n[i];
        return;
    }
    const float magnitude = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (magnitude > std::numeric_limits<float>::min())
    {
        const float scale = std::sqrt(1.f / magnitude);
        for (float& v : n)
            v *= scale;
    }
    for (int i = 0; i < 3; ++i)
    {
        const int q = static_cast<int>(std::floor((n[i] + 1.f) * 127.5f));
        out[i] = 2.f * static_cast<float>(q < 0 ? 0 : (q > 255 ? 255 : q)) / 255.f - 1.f;
    }
}
inline void direction(float (&v)[3]) { direction(v, v); }
} // namespace level_r4_pack

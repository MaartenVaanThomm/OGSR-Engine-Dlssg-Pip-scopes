#pragma once
// Interactive draw policy by GPT-6.3 Astra (Codex).
#include <cstdint>
#include <initializer_list>
#include <string_view>

namespace level_preview
{
// Only a complete, unsupported draw that has not entered a stream can
// be omitted. Never resume from a partially published packet or a failed
// resource, validation or submission operation.
enum class Issue { Shader, RenderState, Projection, PassLayout };

constexpr bool canOmit(bool interactive, Issue issue) noexcept
{
    if (!interactive)
        return false;
    switch (issue) {
    case Issue::Shader:
    case Issue::RenderState:
    case Issue::Projection:
    case Issue::PassLayout:
        return true;
    }
    return false;
}

// Keep diagnostics bounded even when the same effect is visible every
// frame. A hash collision can only affect the reporting cadence.
struct Reports {
    std::uint32_t counts[256]{};

    std::uint32_t sample(std::string_view family, std::string_view reason,
        std::string_view vs, std::string_view ps) noexcept
    {
        std::uint32_t hash = 2166136261u;
        for (auto part : {family, reason, vs, ps})
            for (unsigned char c : part)
                hash = (hash ^ c) * 16777619u;
        const auto count = ++counts[hash & 255u];
        return (count & (count - 1u)) == 0u ? count : 0u;
    }
};
}

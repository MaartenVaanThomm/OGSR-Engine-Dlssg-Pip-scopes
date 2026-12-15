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

// Inspect complete first-person passes before the producer counts an
// offer. Missing shaders and invalid geometry are handled by the caller.
constexpr const char* equipmentShaderIssue(std::string_view vs, std::string_view ps,
    bool rigid, bool hull, bool domain) noexcept
{
    if (ps != "deffer_base_hud_bump-hq")
        return "equipment_ps_unsupported";
    if (vs != (rigid ? "deffer_model_hud_bump-hq_0" : "deffer_model_hud_bump-hq_1"))
        return "equipment_vs_unsupported";
    if (hull || domain)
        return "equipment_tess_unsupported";
    return nullptr;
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

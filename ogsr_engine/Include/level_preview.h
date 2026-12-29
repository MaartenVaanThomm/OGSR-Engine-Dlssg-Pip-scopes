#pragma once
// Interactive draw policy by GPT-6.3 Astra (Codex).
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>

namespace level_preview
{
// Recovery is limited to CPU scratch before a view is published. A rejected
// draw is never submitted. Replay and backend failures stay strict.
enum class Issue { Shader, RenderState, Projection, PassLayout, DrawInput, OptionalStream };

constexpr bool canOmit(bool interactive, Issue issue) noexcept
{
    if (!interactive)
        return false;
    switch (issue) {
    case Issue::Shader:
    case Issue::RenderState:
    case Issue::Projection:
    case Issue::PassLayout:
    case Issue::DrawInput:
    case Issue::OptionalStream:
        return true;
    }
    return false;
}

// Only the latest geometry can lack its material. Other entries (e.g.
// non-rigid candidates counted by the rigid collector) stay accounted for.
template<class Draws>
bool discardUnbound(bool interactive, Draws& draws, std::size_t bindings,
    std::uint32_t& selected, std::uint32_t& offered, std::uint64_t other = 0)
{
    if (!canOmit(interactive, Issue::DrawInput) || draws.empty() ||
        draws.size() != selected || bindings != draws.size() - 1 ||
        selected + other != offered)
        return false;
    draws.pop_back();
    --selected;
    --offered;
    return true;
}

// The original validator must accept the same header after clearing only
// the optional payload. Never repair control flags, generations or matrices.
template<class Validate, class Report, class... Lists>
bool validateOptional(bool interactive, Validate validate, Report report, Lists&... lists)
{
    if (validate())
        return true;
    if (!canOmit(interactive, Issue::OptionalStream) || (lists.empty() && ...))
        return false;
    (lists.clear(), ...);
    if (!validate())
        return false;
    report();
    return true;
}

// particles_xadd.s uses t_base for the visible sprite and t_second for
// distortion. With a single source texture, the script compiler supplies
// "null" for t_second. Only the special pass can have this empty binding.
constexpr bool optionalParticleDistortion(bool distortion, std::string_view shader,
    std::string_view textures, std::size_t stages, std::uint32_t slot, bool bound) noexcept
{
    return distortion && shader == "particles\\xadd" && !textures.empty() &&
        textures.find(',') == std::string_view::npos && stages == 1 && slot == 0 && !bound;
}

// First-person pairs M3 added to equipmentShaderIssue(); hybrid keeps M1's refusal.
constexpr const char* equipmentAddedInM3(std::string_view ps, bool rigid, unsigned influences) noexcept
{
    if (ps == "particle_hard" || ps == "particle_alphaonly" ||
        ps == "models_compscreen" || ps == "deffer_base_hud_flat" || ps == "deffer_base_hud_aref_flat" || ps == "deffer_base_hud_aref_bump-hq")
        return "equipment_ps_unsupported";
    if (ps == "deffer_base_hud_bump-hq" && !rigid && influences != 1u)
        return "equipment_influences_unsupported";
    return nullptr;
}

// Inspect complete first-person passes before the producer counts an
// offer. Missing shaders and invalid geometry are handled by the caller.
constexpr const char* equipmentShaderIssue(std::string_view vs, std::string_view ps,
    bool rigid, bool hull, bool domain, unsigned influences = 1u) noexcept
{
    // OGSR uses ordinary model materials in the first-person viewport.
    // The suffix is the actual skin layout, with zero reserved for rigid.
    std::string_view prefix;
    if (ps == "particle_hard" || ps == "particle_alphaonly")
    {
        if (rigid || influences != (ps == "particle_hard" ? 1u : 2u))
            return "equipment_influences_unsupported";
        prefix = "model_distort_";
    }
    else if (ps == "deffer_base_hud_bump-hq" || ps == "deffer_base_hud_aref_bump-hq")
        prefix = "deffer_model_hud_bump-hq_";
    else if (ps == "deffer_base_hud_flat" || ps == "deffer_base_hud_aref_flat")
        prefix = "deffer_model_hud_flat_";
    else if (ps == "deffer_base_bump-hq")
        prefix = "deffer_model_bump-hq_";
    else if (ps == "deffer_base_flat" || ps == "models_compscreen")
        prefix = "deffer_model_flat_";
    else
        return "equipment_ps_unsupported";
    if (!rigid && (influences == 0 || influences > 4))
        return "equipment_influences_unsupported";
    if (vs.size() != prefix.size() + 1 || !vs.starts_with(prefix) ||
        vs.back() != static_cast<char>('0' + (rigid ? 0u : influences)))
        return "equipment_vs_unsupported";
    if (hull || domain)
        return "equipment_tess_unsupported";
    return nullptr;
}

// Keep diagnostics bounded even when the same effect is visible every
// frame. A hash collision can only affect the reporting cadence.
struct Reports {
    struct Bucket { std::uint32_t key = 0, count = 0; };
    Bucket buckets[256]{};

    void reset() noexcept
    {
        for (auto& bucket : buckets)
            bucket = {};
    }

    std::uint32_t sample(std::string_view family, std::string_view reason,
        std::string_view vs, std::string_view ps, std::string_view source = {}) noexcept
    {
        std::uint32_t hash = 2166136261u;
        for (auto part : {family, reason, vs, ps, source}) {
            for (unsigned char c : part)
                hash = (hash ^ c) * 16777619u;
            hash *= 16777619u;
        }
        // Separate colliding low bytes without allocations. Once full,
        // new signatures share a bounded overflow counter.
        for (unsigned i = 0; i < 255; ++i) {
            auto& bucket = buckets[(hash + i) % 255u];
            if (bucket.count != 0 && bucket.key != hash)
                continue;
            bucket.key = hash;
            const auto count = ++bucket.count;
            return (count & (count - 1u)) == 0u ? count : 0u;
        }
        const auto count = ++buckets[255].count;
        return (count & (count - 1u)) == 0u ? count : 0u;
    }
};
}

#pragma once
// N7 M4 PDA screen zero-alpha skip contract (level_pda_visibility).
// Standalone standard C++20 header (C++ standard library only): no D3D/DXGI/
// Vulkan/engine types appear here. The R4 transparent harvest owns the live
// D3D read (SimulatorStates::UpdateDesc into local descriptors, exactly like
// the wallmark bridge) and maps the words into the plain structs below; every
// decision here is then pure CPU over those words, so the unit tests cover
// each gate without any device or game state.
//
// A models_pda_screen pass is provably invisible only when ALL of these hold
// (see models_pda.s, models_pda_screen.ps and the cl_pda_params binder):
// the exact rigid VS/PS pair on an MT_SKELETON_GEOMDEF_ST/PM visual with
// rigidSingle() set (zero influences alone proves nothing: influenceOf
// yields 0 for any non-skeleton), no hull/domain stage, finite
// live params, get_pda_screen_vision() exactly 0 (the problems_main alpha),
// no loading branch (m_affects.a is P.z and m_affects.x is P.x, so NOT
// (P.z > 0 and P.x >= 0.08)), ps_ssfx_hud_drops_1.y <= 0 (else extra_col
// adds white), RGB blend exactly SRC_ALPHA/INV_SRC_ALPHA over ADD with no
// alpha-to-coverage (source rgb times 0 plus dest times 1), an alpha path
// that keeps dest alpha when source alpha is 0 (SRC_ALPHA/INV_SRC_ALPHA over
// ADD collapses to dest, or the alpha channel masked out), and no depth or
// stencil writes. An active screen or any wrong permutation fails closed
// with a Reason naming the first failed gate; the bridge turns that into the
// bounded LEVELTRANSREJECT diagnostic. PDA is never Scope: this predicate
// only ever skips, and only with proof.
//
// Author: Muse Spark 1.3 (Meta, T3 Code).

#include <cmath>
#include <cstdint>
#include <string_view>

namespace level_pda_visibility {

// Exact compiled names: the rigid permutation of the models_pda screen
// pass (VS carries the _0 skinning suffix, like the other rigid pairs).
inline constexpr std::string_view kVsName = "models_pda_screen_0";
inline constexpr std::string_view kPsName = "models_pda_screen";

// Loading-branch threshold from models_pda_screen.ps:
// (m_affects.a > 0 && m_affects.x >= 0.08) selects the opaque loader.
inline constexpr float kLoadingThreshold = 0.08f;

// Render-target write-mask words (D3D11_COLOR_WRITE_ENABLE_* values).
inline constexpr std::uint8_t kWriteRgb = 0x07;
inline constexpr std::uint8_t kWriteAll = 0x0F;
inline constexpr std::uint8_t kAlphaBit = 0x08;

// First failed gate, in check order. kOk means provably zero alpha.
enum class Reason : std::uint32_t {
    kOk = 0,
    kNotPdaPair,
    kNotRigid,
    kInfluences,
    kHullDomain,
    kParamsNotFinite,
    kVisionActive,
    kLoadingBranch,
    kDropsActive,
    kCoverage,
    kRgbBlend,
    kAlphaPreserve,
    kDepthWrite,
    kStencilMutates,
};

// Portable blend words mapped by the bridge from the live D3D descriptor.
enum class BlendArg : std::uint8_t { kZero, kOne, kSrcAlpha, kInvSrcAlpha, kOther };
enum class BlendOp : std::uint8_t { kAdd, kOther };

// Portable skeleton proof mapped by the bridge from the live visual: only
// an MT_SKELETON_GEOMDEF_ST/PM visual with rigidSingle() set counts, so a
// zero influence count alone (which influenceOf also yields for ANY
// non-skeleton visual) can never pass. The bridge dynamic_casts exactly like
// the harvest's influenceOf.
enum class Skeleton : std::uint8_t { kRigidSingle, kOther };

struct BlendProof {
    bool blendEnable = false;
    BlendArg src = BlendArg::kOther;
    BlendArg dst = BlendArg::kOther;
    BlendOp op = BlendOp::kOther;
    BlendArg srcAlpha = BlendArg::kOther;
    BlendArg dstAlpha = BlendArg::kOther;
    BlendOp opAlpha = BlendOp::kOther;
    bool alphaToCoverage = false;
    std::uint8_t writeMask = 0;
};

struct DepthProof {
    bool writeZero = false;
    bool stencilMutates = false;
};

struct Params {
    float pdaX = 0.f;   // get_pda_params().x, feeds m_affects.x
    float pdaY = 0.f;   // get_pda_params().y, feeds m_affects.y
    float pdaZ = 0.f;   // get_pda_params().z, feeds m_affects.a
    float vision = 0.f; // get_pda_screen_vision(), feeds m_affects.z
    float dropsY = 0.f; // ps_ssfx_hud_drops_1.y, drop cover times rain
};

inline bool isPdaPair(std::string_view vs, std::string_view ps) noexcept {
    return vs == kVsName && ps == kPsName;
}

inline const char* reasonName(Reason r) noexcept {
    switch (r) {
    case Reason::kOk: return "ok";
    case Reason::kNotPdaPair: return "not_pda_pair";
    case Reason::kNotRigid: return "not_rigid";
    case Reason::kInfluences: return "influences";
    case Reason::kHullDomain: return "hull_domain";
    case Reason::kParamsNotFinite: return "params_not_finite";
    case Reason::kVisionActive: return "vision_active";
    case Reason::kLoadingBranch: return "loading_branch";
    case Reason::kDropsActive: return "drops_active";
    case Reason::kCoverage: return "alpha_coverage";
    case Reason::kRgbBlend: return "rgb_blend";
    case Reason::kAlphaPreserve: return "alpha_preserve";
    case Reason::kDepthWrite: return "depth_write";
    case Reason::kStencilMutates: return "stencil_mutates";
    }
    return "unknown";
}

// Every gate in order; writes the first failure and returns false, or kOk
// and true when the draw is provably zero-alpha with zero depth/stencil
// writes. Never throws.
inline bool provenZero(std::string_view vs, std::string_view ps, Skeleton skeleton,
    std::uint32_t influences, bool hasHullOrDomain, const Params& p, const BlendProof& b,
    const DepthProof& d, Reason& out) noexcept {
    if (!isPdaPair(vs, ps)) {
        out = Reason::kNotPdaPair;
        return false;
    }
    if (skeleton != Skeleton::kRigidSingle) {
        out = Reason::kNotRigid;
        return false;
    }
    if (influences != 0u) {
        out = Reason::kInfluences;
        return false;
    }
    if (hasHullOrDomain) {
        out = Reason::kHullDomain;
        return false;
    }
    if (!std::isfinite(p.pdaX) || !std::isfinite(p.pdaY) || !std::isfinite(p.pdaZ) ||
        !std::isfinite(p.vision) || !std::isfinite(p.dropsY)) {
        out = Reason::kParamsNotFinite;
        return false;
    }
    if (p.vision != 0.f) {
        out = Reason::kVisionActive;
        return false;
    }
    if (p.pdaZ > 0.f && p.pdaX >= kLoadingThreshold) {
        out = Reason::kLoadingBranch;
        return false;
    }
    if (p.dropsY > 0.f) {
        out = Reason::kDropsActive;
        return false;
    }
    if (b.alphaToCoverage) {
        out = Reason::kCoverage;
        return false;
    }
    if (!b.blendEnable || b.src != BlendArg::kSrcAlpha || b.dst != BlendArg::kInvSrcAlpha ||
        b.op != BlendOp::kAdd) {
        out = Reason::kRgbBlend;
        return false;
    }
    // Alpha must keep dest when source alpha is 0: either the channel is
    // masked out, or SRC_ALPHA/INV_SRC_ALPHA over ADD collapses to dest.
    const bool alphaMasked = (b.writeMask & kAlphaBit) == 0;
    const bool alphaCollapses = b.srcAlpha == BlendArg::kSrcAlpha &&
        b.dstAlpha == BlendArg::kInvSrcAlpha && b.opAlpha == BlendOp::kAdd;
    if (!alphaMasked && !alphaCollapses) {
        out = Reason::kAlphaPreserve;
        return false;
    }
    if (!d.writeZero) {
        out = Reason::kDepthWrite;
        return false;
    }
    if (d.stencilMutates) {
        out = Reason::kStencilMutates;
        return false;
    }
    out = Reason::kOk;
    return true;
}

} // namespace level_pda_visibility

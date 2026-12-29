#pragma once
// Portable static gloss contract for the deferred path (N7 M1 static gloss
// v1). Self-contained (C++ standard library only, C++20): no D3D/DXGI/
// Vulkan/engine types. It classifies the exact deferred PS variant names
// into gloss modes, names the texture stages one mode samples and
// validates one Binding against the resolved image count. It never touches
// D3D, never reads textures and never guesses: unknown PS names, unknown
// modes and invalid bindings fail closed with no partial writes.
// Static gloss by GLM 5.3 Flash (Z.ai, T3 Code).
// Static parallax v1 (N7 M1) by Muse Spark (Meta, T3 Code).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace level_gloss {

// The supported static gloss modes. The numeric values are the LEVELGBGLOSS
// mode words, so they must never change.
enum class Mode : uint32_t { Flat = 1, Foliage = 2, Bump = 3, Detail = 4, DetailBump = 5, Terrain = 6, TerrainFlat = 7 };

// The supported static parallax classes. The numeric values are the
// LEVELGBPOM mode words, so they must never change.
enum class Parallax : uint32_t { None = 0, Classic = 1, Steep = 2 };

// Sentinel image id for every unused slot in Binding::images.
inline constexpr uint32_t unused = 0xffffffffu;

// One static gloss binding for one accepted deferred draw. images holds the
// resolved catalog image ids of the required texture stages in slot order
// (stages() below), exactly the unused sentinel where the mode needs no
// stage. scale carries the real stage-0 m_detail_scale where the mode
// scales UVs (detail and terrain) and dry/wet the real ps_ssfx_florafixes_1
// z/w weights on Foliage. foliageNormal carries the resolved catalog image
// id of the Foliage surface-normal texture (pixel stage 1 of the same pass,
// looked up at bind time only): a real image id below the image count on
// Foliage, exactly the unused sentinel on every other mode. detailImage
// carries the resolved detail catalog image id (pixel stage 3 on DetailBump,
// pixel stage 1 on detail Flat) and detailCorrection the second detail id
// (pixel stage 5 on DetailBump only); flatDetailScale carries the real
// stage-0 m_detail_scale on detail Flat. Reused images across slots stay
// allowed. parallax carries the static parallax class (see parallaxFor),
// heightImage the resolved pixel-stage-2 height catalog image id (unused
// unless Classic/Steep), parallaxHeight the real ps_r2_df_parallax_h on
// Classic only (exactly 0 elsewhere) and pom the real ps_ssfx_pom xyzw on
// Steep only (all exactly 0 elsewhere).
struct Binding { Mode mode{}; uint32_t images[4]{unused, unused, unused, unused}; float scale = 1.f; float dry = 0.f; float wet = 0.f; uint32_t foliageNormal = unused; uint32_t detailImage = unused; uint32_t detailCorrection = unused; float flatDetailScale = 0.f; Parallax parallax = Parallax::None; uint32_t heightImage = unused; float parallaxHeight = 0.f; float pom[4]{}; uint32_t puddleMask = unused; };

// Exact static PS combinations produced by uber_deffer.cpp and the two
// terrain passes. Keep mode and height selection together. The non-lightmapped
// aref_bump-hq is the fork's dedicated foliage shader, without parallax.
// OGSR PiP Scopes variants by GPT-6.3 Astra (Codex).
struct Variant {
    std::string_view name;
    Mode mode;
    Parallax parallax;
    bool flatDetail = false;
};

// OGSR interactive terrain by GPT-6.3 Astra (Codex). Both terrain_high
// pixel shaders include the same four-channel material. Unlike ordinary
// object POM, their heights are in terrain detail alpha, never a t2 height
// map. N7 uses the terrain material and its four t6..t9 normal/gloss maps.
// Keep the stricter reference inventory separate.
inline const Variant* findVariant(std::string_view ps, bool interactive = false) {
    if (interactive) {
        static constexpr Variant high[] = {
            {"deffer_terrain_high_flat_d", Mode::Terrain, Parallax::None},
            {"deffer_terrain_high_flat", Mode::Terrain, Parallax::None},
        };
        for (const auto& entry : high)
            if (ps == entry.name)
                return &entry;
    }
    static constexpr Variant variants[] = {
        {"deffer_base_flat", Mode::Flat, Parallax::None},
        {"deffer_base_flat_d", Mode::Flat, Parallax::None, true},
        {"deffer_base_bump", Mode::Bump, Parallax::None},
        {"deffer_base_bump-hq", Mode::Bump, Parallax::Classic},
        {"deffer_base_bump_d-hq", Mode::Detail, Parallax::Classic},
        {"deffer_base_bump_db-hq", Mode::DetailBump, Parallax::Classic},
        {"deffer_base_steep-hq", Mode::Bump, Parallax::Steep},
        {"deffer_base_steep_d-hq", Mode::Detail, Parallax::Steep},
        {"deffer_base_steep_db-hq", Mode::DetailBump, Parallax::Steep},
        {"deffer_base_lmh_flat", Mode::Flat, Parallax::None},
        {"deffer_base_lmh_flat_d", Mode::Flat, Parallax::None, true},
        {"deffer_base_lmh_bump", Mode::Bump, Parallax::None},
        {"deffer_base_lmh_bump-hq", Mode::Bump, Parallax::Classic},
        {"deffer_base_lmh_bump_d-hq", Mode::Detail, Parallax::Classic},
        {"deffer_base_lmh_bump_db-hq", Mode::DetailBump, Parallax::Classic},
        {"deffer_base_lmh_steep-hq", Mode::Bump, Parallax::Steep},
        {"deffer_base_lmh_steep_d-hq", Mode::Detail, Parallax::Steep},
        {"deffer_base_lmh_steep_db-hq", Mode::DetailBump, Parallax::Steep},
        {"deffer_base_aref_flat", Mode::Flat, Parallax::None},
        {"deffer_base_aref_flat_d", Mode::Flat, Parallax::None, true},
        {"deffer_base_aref_bump", Mode::Bump, Parallax::None},
        {"deffer_base_aref_bump-hq", Mode::Foliage, Parallax::None},
        {"deffer_base_aref_bump_d-hq", Mode::Detail, Parallax::Classic},
        {"deffer_base_aref_bump_db-hq", Mode::DetailBump, Parallax::Classic},
        {"deffer_base_aref_steep-hq", Mode::Bump, Parallax::Steep},
        {"deffer_base_aref_steep_d-hq", Mode::Detail, Parallax::Steep},
        {"deffer_base_aref_steep_db-hq", Mode::DetailBump, Parallax::Steep},
        {"deffer_base_lmh_aref_flat", Mode::Flat, Parallax::None},
        {"deffer_base_lmh_aref_flat_d", Mode::Flat, Parallax::None, true},
        {"deffer_base_lmh_aref_bump", Mode::Bump, Parallax::None},
        {"deffer_base_lmh_aref_bump-hq", Mode::Bump, Parallax::Classic},
        {"deffer_base_lmh_aref_bump_d-hq", Mode::Detail, Parallax::Classic},
        {"deffer_base_lmh_aref_bump_db-hq", Mode::DetailBump, Parallax::Classic},
        {"deffer_base_lmh_aref_steep-hq", Mode::Bump, Parallax::Steep},
        {"deffer_base_lmh_aref_steep_d-hq", Mode::Detail, Parallax::Steep},
        {"deffer_base_lmh_aref_steep_db-hq", Mode::DetailBump, Parallax::Steep},
        {"deffer_impl_flat_d", Mode::Terrain, Parallax::None},
        {"deffer_impl_flat", Mode::TerrainFlat, Parallax::None},
    };
    for (const auto& entry : variants)
        if (ps == entry.name)
            return &entry;
    return nullptr;
}

inline bool classify(std::string_view ps, Mode& out) {
    const auto* variant = findVariant(ps);
    if (!variant)
        return false;
    out = variant->mode;
    return true;
}

// The texture stages one mode samples, in slot order with the unused
// sentinel in every slot the mode does not need; false on an unknown mode,
// out untouched. Flat, Foliage and TerrainFlat sample no stage: Flat writes
// the constant 2/255, Foliage lerps dry/wet with the real view wetness and
// TerrainFlat resolves to 0.001f per LQ without a texture. Bump samples
// pixel stage 1 red. Detail samples stages 1 and 3 (red*alpha*2),
// DetailBump stages 1 and 4 (red*red*2), Terrain stages 6..9 (the dot of
// red with the normalized existing t1 RGBA mask, guarded against a zero
// sum). The base UV is the original mesh UV for bump and the scaled UV for
// detail and terrain; gloss only, normals and RGB stay untouched.
inline bool stages(Mode mode, uint32_t (&out)[4]) {
    switch (mode) {
    case Mode::Flat:
    case Mode::Foliage:
    case Mode::TerrainFlat:
        out[0] = out[1] = out[2] = out[3] = unused;
        return true;
    case Mode::Bump:
        out[0] = 1;
        out[1] = out[2] = out[3] = unused;
        return true;
    case Mode::Detail:
        out[0] = 1;
        out[1] = 3;
        out[2] = out[3] = unused;
        return true;
    case Mode::DetailBump:
        out[0] = 1;
        out[1] = 4;
        out[2] = out[3] = unused;
        return true;
    case Mode::Terrain:
        out[0] = 6;
        out[1] = 7;
        out[2] = 8;
        out[3] = 9;
        return true;
    default:
        return false;
    }
}

// Fail-closed validation of one binding against the resolved image count:
// a known mode whose used slots (the stages() layout) hold image ids that
// are not the unused sentinel and stay strictly below imageCount, while
// every unused slot is exactly the unused sentinel; reused images across
// slots stay allowed. scale must be finite and > 0 on Detail, DetailBump
// and Terrain and exactly 1 on every other known mode; dry and wet must be
// finite inside [0, 1] on Foliage and exactly 0 on every other known mode.
// An unknown mode is invalid.
inline bool validate(const Binding& binding, std::size_t imageCount) {
    uint32_t stage[4];
    if (!stages(binding.mode, stage))
        return false;
    for (std::size_t i = 0; i < 4; ++i) {
        if (stage[i] != unused) {
            if (binding.images[i] == unused ||
                static_cast<size_t>(binding.images[i]) >= imageCount)
                return false;
        } else if (binding.images[i] != unused) {
            return false;
        }
    }
    switch (binding.mode) {
    case Mode::Detail:
    case Mode::DetailBump:
    case Mode::Terrain:
        if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
            return false;
        break;
    default:
        if (binding.scale != 1.f)
            return false;
        break;
    }
    if (binding.mode == Mode::Foliage) {
        if (!std::isfinite(binding.dry) || binding.dry < 0.f || binding.dry > 1.f)
            return false;
        if (!std::isfinite(binding.wet) || binding.wet < 0.f || binding.wet > 1.f)
            return false;
    } else if (binding.dry != 0.f || binding.wet != 0.f) {
        return false;
    }
    return true;
}

// Surface validation: the gloss-only validate() above plus the foliageNormal
// contract. validate() itself never looks at foliageNormal. On Foliage the
// normal must be a real image id strictly below imageCount; on every other
// mode it must be exactly the unused sentinel.
inline bool validateSurface(const Binding& binding, std::size_t imageCount) {
    if (!validate(binding, imageCount))
        return false;
    if (binding.mode == Mode::Foliage) {
        if (binding.foliageNormal == unused ||
            static_cast<size_t>(binding.foliageNormal) >= imageCount)
            return false;
    } else if (binding.foliageNormal != unused) {
        return false;
    }
    return true;
}

// Detail validation on top of validateSurface: validate() and
// validateSurface() above are unchanged and never look at detailImage,
// detailCorrection or flatDetailScale. DetailBump (mode 5) requires both
// detailImage and detailCorrection to be real image ids strictly below
// imageCount with flatDetailScale exactly 0; either id may reuse any other
// id. Flat (mode 1) accepts either the plain form (both ids unused, scale
// exactly 0) or the detail form (detailImage real and below imageCount with
// a finite positive flatDetailScale, detailCorrection unused). Every other
// mode, including Detail (mode 4, whose real detail already lives in
// images[1]), requires both ids unused and flatDetailScale exactly 0.
inline bool validateDetail(const Binding& binding, std::size_t imageCount) {
    if (!validateSurface(binding, imageCount))
        return false;
    switch (binding.mode) {
    case Mode::DetailBump:
        if (binding.detailImage == unused ||
            static_cast<size_t>(binding.detailImage) >= imageCount)
            return false;
        if (binding.detailCorrection == unused ||
            static_cast<size_t>(binding.detailCorrection) >= imageCount)
            return false;
        return binding.flatDetailScale == 0.f;
    case Mode::Flat:
        if (binding.detailCorrection != unused)
            return false;
        if (binding.detailImage == unused)
            return binding.flatDetailScale == 0.f;
        if (static_cast<size_t>(binding.detailImage) >= imageCount)
            return false;
        return std::isfinite(binding.flatDetailScale) && binding.flatDetailScale > 0.f;
    default:
        return binding.detailImage == unused &&
               binding.detailCorrection == unused &&
               binding.flatDetailScale == 0.f;
    }
}

inline bool flatDetail(std::string_view ps) {
    const auto* variant = findVariant(ps);
    return variant && variant->flatDetail;
}

// classify() remains mandatory. Unknown names have no height stage.
inline Parallax parallaxFor(std::string_view ps) {
    const auto* variant = findVariant(ps);
    return variant ? variant->parallax : Parallax::None;
}

// Also validates all surface and detail fields. A parallax binding requires
// a real height image and the class-specific live parameters.
// M4 A6: native-only takes the console's whole POM range; R4 and hybrid keep
// the earlier lower bounds. The renderer sets this once at create.
inline bool nativeRanges = false;

inline bool validateParallax(const Binding& binding, std::size_t imageCount) {
    if (!validateDetail(binding, imageCount))
        return false;
    switch (binding.parallax) {
    case Parallax::None:
        return binding.heightImage == unused &&
               binding.parallaxHeight == 0.f &&
               binding.pom[0] == 0.f && binding.pom[1] == 0.f &&
               binding.pom[2] == 0.f && binding.pom[3] == 0.f;
    case Parallax::Classic:
    case Parallax::Steep: {
        if (binding.mode != Mode::Bump && binding.mode != Mode::Detail &&
            binding.mode != Mode::DetailBump)
            return false;
        if (binding.heightImage == unused ||
            static_cast<size_t>(binding.heightImage) >= imageCount)
            return false;
        if (binding.parallax == Parallax::Classic) {
            if (!std::isfinite(binding.parallaxHeight) ||
                binding.parallaxHeight < 0.f || binding.parallaxHeight > 0.5f)
                return false;
            return binding.pom[0] == 0.f && binding.pom[1] == 0.f &&
                   binding.pom[2] == 0.f && binding.pom[3] == 0.f;
        }
        if (binding.parallaxHeight != 0.f)
            return false;
        if (!std::isfinite(binding.pom[0]) || binding.pom[0] < (nativeRanges ? 0.f : 1.f) ||
            binding.pom[0] > 36.f)
            return false;
        if (!std::isfinite(binding.pom[1]) || binding.pom[1] < 0.f ||
            (!nativeRanges && binding.pom[1] == 0.f) ||
            binding.pom[1] > 60.f)
            return false;
        if (!std::isfinite(binding.pom[2]) || binding.pom[2] < 0.f ||
            binding.pom[2] > 1.f)
            return false;
        if (!std::isfinite(binding.pom[3]) || binding.pom[3] < 0.f ||
            binding.pom[3] > 1.f)
            return false;
        return true;
    }
    default:
        return false;
    }
}

// r_alphatest_threshold as native reads it: inside [0, 1], so a value just past
// either end does not stop the scene. A non-finite value stays and fails.
inline float alphaRef(float threshold) noexcept {
    if (!nativeRanges)
        return threshold; // hybrid keeps the raw value, which its validators refuse
    if (!std::isfinite(threshold))
        return threshold;
    return threshold < 0.f ? 0.f : (threshold > 1.f ? 1.f : threshold);
}

// The sun's specular word where native tests whether the sun is active. An
// all-zero ssfx_gloss_minmax (or a black sun under method 0) would switch the
// sun pass off and stop the native frame; a value just past eps keeps it.
inline float nativeSunSpec(float spec, float eps) noexcept {
    return spec > eps ? spec : eps * 2.f;
}

} // namespace level_gloss

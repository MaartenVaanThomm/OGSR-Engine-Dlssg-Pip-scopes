#include "mini_test.h"

#include "../ogsr_engine/Include/level_gloss.h"
#include "../ogsr_engine/Include/level_view.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

// CPU-only tests for the static gloss contract in level_gloss.h: every
// exact PS selector classifies to its one mode, whole-name case-sensitive
// matching rejects near misses without partial writes, unknown modes fail
// closed, the stage layouts match the contract slot order with the unused
// sentinel, and validate enforces the used/unused image slots against the
// image count, the per-mode scale and dry/wet rules (inclusive boundaries
// one ulp wide, nonfinite rejected) and keeps reused images allowed. The
// expected selectors and layouts are restated here on purpose: the test
// pins the frozen contract, not the header's own tables. No D3D/device/
// game state involved.
// Tests by GLM 5.3 Flash (Z.ai, T3 Code).

namespace
{
using level_gloss::Binding;
using level_gloss::Mode;
using level_gloss::unused;

constexpr uint32_t kSlotSentinel = 0xfeedfaceu;
constexpr Mode kModeSentinel = static_cast<Mode>(0xfeedu);

// The frozen contract selector set: all 23 exact PS variant names and the
// one mode each must classify to.
struct Selector { const char* ps; Mode mode; };
constexpr Selector kSelectors[] = {
    {"deffer_base_flat", Mode::Flat},
    {"deffer_base_flat_d", Mode::Flat},
    {"deffer_base_lmh_flat", Mode::Flat},
    {"deffer_base_lmh_flat_d", Mode::Flat},
    {"deffer_base_aref_flat", Mode::Flat},
    {"deffer_base_aref_bump-hq", Mode::Foliage},
    {"deffer_base_bump", Mode::Bump},
    {"deffer_base_bump-hq", Mode::Bump},
    {"deffer_base_aref_bump", Mode::Bump},
    {"deffer_base_lmh_bump", Mode::Bump},
    {"deffer_base_lmh_bump-hq", Mode::Bump},
    {"deffer_base_steep-hq", Mode::Bump},
    {"deffer_base_lmh_steep-hq", Mode::Bump},
    {"deffer_base_bump_d-hq", Mode::Detail},
    {"deffer_base_lmh_bump_d-hq", Mode::Detail},
    {"deffer_base_steep_d-hq", Mode::Detail},
    {"deffer_base_bump_db-hq", Mode::DetailBump},
    {"deffer_base_aref_bump_db-hq", Mode::DetailBump},
    {"deffer_base_lmh_bump_db-hq", Mode::DetailBump},
    {"deffer_base_steep_db-hq", Mode::DetailBump},
    {"deffer_base_lmh_steep_db-hq", Mode::DetailBump},
    {"deffer_impl_flat_d", Mode::Terrain},
    {"deffer_impl_flat", Mode::TerrainFlat},
};
constexpr std::size_t kSelectorCount = sizeof(kSelectors) / sizeof(kSelectors[0]);

// Whole-name matching: none of these is a supported selector - family
// lookalikes, missing or broken suffixes, case flips, padding, path or
// extension decorations and unrelated real PS names (deffer_terrain_high_
// flat carries the pinned material word but is not a gloss selector).
constexpr const char* kNearMisses[] = {
    "",
    "deffer",
    "deffer_base",
    "deffer_base_",
    "deffer_base_flatx",
    "deffer_base_flat_",
    "deffer_base_flat-hq",
    "deffer_base_flat.ps",
    "deffer_base_flat ",
    " deffer_base_flat",
    "DEFFER_BASE_FLAT",
    "Deffer_Base_Flat",
    "deffer_base_flat_d_d",
    "deffer_base_flat_dx",
    "deffer_base_lm_flat",
    "deffer_base_lmhflat",
    "deffer_base_aref_flatx",
    "deffer_base_aref_flat_d",
    "deffer_base_aref_bump_hq",
    "deffer_base_aref_bump--hq",
    "deffer_base-aref_bump-hq",
    "deffer_base_aref_bump-hqx",
    "deffer_base_aref_bump-hq.ps",
    "deffer_base_aref_bump-HQ",
    "deffer_base_bump-h",
    "deffer_base_bumphq",
    "deffer_base_bump_d",
    "deffer_base_bump_db",
    "deffer_base_bump_d-hq_",
    "deffer_base_bump_d-hq2",
    "deffer_base_bump_dd-hq",
    "deffer_base_lmh_bump_d",
    "deffer_base_lmh_bump_d-hqq",
    "deffer_base_aref_bump_db",
    "deffer_base_lmh_bump_db-hq_",
    "deffer_base_steep",
    "deffer_base_steep_d",
    "deffer_base_steep_db",
    "deffer_base_steep-hqq",
    "deffer_base_lmh_steep-hq_",
    "deffer_base_lmh_steep_db-hqq",
    "deffer_impl",
    "deffer_impl_flat_",
    "deffer_impl_flat_dd",
    "deffer_impl_flat_dx",
    "deffer_impl_flat.ps",
    "deffer_impl_flat_d_d",
    "deffer_terrain_high_flat",
    "s_load",
    "model_distort4_glass",
    "deffer_base_lmap",
};

// The contract stage layout restated independently of the header: slot
// order with the unused sentinel in every slot the mode does not need.
void ContractStages(Mode mode, uint32_t (&out)[4])
{
    switch (mode)
    {
    case Mode::Bump:
        out[0] = 1; out[1] = unused; out[2] = unused; out[3] = unused;
        break;
    case Mode::Detail:
        out[0] = 1; out[1] = 3; out[2] = unused; out[3] = unused;
        break;
    case Mode::DetailBump:
        out[0] = 1; out[1] = 4; out[2] = unused; out[3] = unused;
        break;
    case Mode::Terrain:
        out[0] = 6; out[1] = 7; out[2] = 8; out[3] = 9;
        break;
    case Mode::Flat:
    case Mode::Foliage:
    case Mode::TerrainFlat:
    default:
        out[0] = unused; out[1] = unused; out[2] = unused; out[3] = unused;
        break;
    }
}

// The number of used slots of one mode's layout (0 on an unknown mode).
std::size_t UsedSlotCount(Mode mode)
{
    uint32_t stage[4];
    if (!level_gloss::stages(mode, stage))
        return 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < 4; ++i)
        if (stage[i] != unused)
            ++n;
    return n;
}

// A binding that must pass validate for its mode: used slots carry the
// in-range image ids 0..n-1, scale and dry/wet follow the per-mode rules.
Binding ValidBinding(Mode mode)
{
    Binding b{};
    b.mode = mode;
    uint32_t stage[4];
    if (level_gloss::stages(mode, stage))
    {
        for (std::size_t i = 0; i < 4; ++i)
            if (stage[i] != unused)
                b.images[i] = static_cast<uint32_t>(i);
    }
    switch (mode)
    {
    case Mode::Detail:
    case Mode::DetailBump:
    case Mode::Terrain:
        b.scale = 2.5f;
        break;
    case Mode::Foliage:
        b.dry = 0.25f;
        b.wet = 0.75f;
        break;
    default:
        break;
    }
    return b;
}

// The smallest image count validate must accept for a binding from
// ValidBinding: one past its largest used image id (0 for textureless).
std::size_t MinimalImageCount(Mode mode)
{
    return UsedSlotCount(mode);
}

} // namespace

TEST(LevelGloss, ContractConstantsArePinned)
{
    // The mode values are the LEVELGBGLOSS words and must never move.
    struct ModeWord { Mode mode; uint32_t word; };
    constexpr ModeWord kModeWords[] = {
        {Mode::Flat, 1u}, {Mode::Foliage, 2u}, {Mode::Bump, 3u},
        {Mode::Detail, 4u}, {Mode::DetailBump, 5u}, {Mode::Terrain, 6u},
        {Mode::TerrainFlat, 7u},
    };
    for (const ModeWord& mw : kModeWords)
        CHECK_EQ(static_cast<uint32_t>(mw.mode), mw.word);
    uint32_t wantUnused = 0xffffffffu;
    CHECK_EQ(level_gloss::unused, wantUnused);

    // The default binding is fail closed: no mode, all slots unused.
    const Binding b{};
    for (uint32_t image : b.images)
        CHECK_EQ(image, unused);
    CHECK_EQ(b.scale, 1.f);
    CHECK_EQ(b.dry, 0.f);
    CHECK_EQ(b.wet, 0.f);
    CHECK(!level_gloss::validate(b, 0));
    CHECK(!level_gloss::validate(b, 1000000));
}

TEST(LevelGloss, EveryExactSelectorClassifiesToItsMode)
{
    std::size_t seen = 0;
    for (const Selector& s : kSelectors)
    {
        Mode out = kModeSentinel;
        CHECK(level_gloss::classify(s.ps, out));
        CHECK_EQ(static_cast<uint32_t>(out), static_cast<uint32_t>(s.mode));
        ++seen;
    }
    const std::size_t wantSelectorCount = 23;
    CHECK_EQ(seen, wantSelectorCount);
    CHECK_EQ(seen, kSelectorCount);
}

TEST(LevelGloss, NearMissesFailWithoutPartialWrites)
{
    for (const char* ps : kNearMisses)
    {
        Mode out = kModeSentinel;
        CHECK(!level_gloss::classify(ps, out));
        CHECK_EQ(static_cast<uint32_t>(out), static_cast<uint32_t>(kModeSentinel));
    }
    // The near-miss list must stay disjoint from the supported selectors,
    // so no name counts as both accepted and rejected.
    for (const char* ps : kNearMisses)
        for (const Selector& s : kSelectors)
            CHECK(std::string_view(ps) != std::string_view(s.ps));
}

TEST(LevelGloss, SelectorModeDrivesTheContractStageLayout)
{
    for (const Selector& s : kSelectors)
    {
        Mode mode = kModeSentinel;
        CHECK(level_gloss::classify(s.ps, mode));
        uint32_t got[4] = {kSlotSentinel, kSlotSentinel, kSlotSentinel, kSlotSentinel};
        CHECK(level_gloss::stages(mode, got));
        uint32_t want[4];
        ContractStages(mode, want);
        for (std::size_t i = 0; i < 4; ++i)
            CHECK_EQ(got[i], want[i]);
    }
}

TEST(LevelGloss, StageLayoutsMatchTheContract)
{
    const Mode known[] = {Mode::Flat, Mode::Foliage, Mode::Bump, Mode::Detail,
                          Mode::DetailBump, Mode::Terrain, Mode::TerrainFlat};
    for (Mode mode : known)
    {
        uint32_t got[4] = {kSlotSentinel, kSlotSentinel, kSlotSentinel, kSlotSentinel};
        CHECK(level_gloss::stages(mode, got));
        uint32_t want[4];
        ContractStages(mode, want);
        for (std::size_t i = 0; i < 4; ++i)
            CHECK_EQ(got[i], want[i]);
    }
    // Unknown modes fail without touching the output slots.
    const Mode unknown[] = {static_cast<Mode>(0u), static_cast<Mode>(8u),
                            static_cast<Mode>(9u), static_cast<Mode>(0xffffffffu)};
    for (Mode mode : unknown)
    {
        uint32_t got[4] = {1u, 2u, 3u, 4u};
        CHECK(!level_gloss::stages(mode, got));
        CHECK_EQ(got[0], 1u);
        CHECK_EQ(got[1], 2u);
        CHECK_EQ(got[2], 3u);
        CHECK_EQ(got[3], 4u);
    }
}

TEST(LevelGloss, ValidationAcceptsOneValidBindingPerMode)
{
    const Mode known[] = {Mode::Flat, Mode::Foliage, Mode::Bump, Mode::Detail,
                          Mode::DetailBump, Mode::Terrain, Mode::TerrainFlat};
    for (Mode mode : known)
    {
        const Binding b = ValidBinding(mode);
        CHECK(level_gloss::validate(b, MinimalImageCount(mode)));
        CHECK(level_gloss::validate(b, MinimalImageCount(mode) + 1));
        CHECK(level_gloss::validate(b, 1000000));
        // Textureless modes stay valid with no images at all.
        if (UsedSlotCount(mode) == 0)
            CHECK(level_gloss::validate(b, 0));
    }
}

TEST(LevelGloss, ValidationRejectsUnknownModes)
{
    const Mode unknown[] = {Mode{}, static_cast<Mode>(0u), static_cast<Mode>(8u),
                            static_cast<Mode>(9u), static_cast<Mode>(0xffffffffu)};
    for (Mode mode : unknown)
    {
        Binding b = ValidBinding(Mode::Bump);
        b.mode = mode;
        CHECK(!level_gloss::validate(b, 4));
    }
}

TEST(LevelGloss, ValidationEnforcesUsedAndUnusedSlots)
{
    // A used slot never carries the unused sentinel.
    Binding b = ValidBinding(Mode::Bump);
    b.images[0] = unused;
    CHECK(!level_gloss::validate(b, 1));

    // Used image ids are bounded by the image count, exactly one past the
    // largest id is the accepted boundary.
    b = ValidBinding(Mode::Bump);
    CHECK(level_gloss::validate(b, 1));
    CHECK(!level_gloss::validate(b, 0));
    b = ValidBinding(Mode::Terrain);
    CHECK(level_gloss::validate(b, 4));
    CHECK(!level_gloss::validate(b, 3));

    // A non-sentinel word in an unused slot fails, on every layout shape.
    b = ValidBinding(Mode::Detail);
    b.images[2] = 0u;
    CHECK(!level_gloss::validate(b, MinimalImageCount(Mode::Detail)));
    b = ValidBinding(Mode::Detail);
    b.images[3] = 5u;
    CHECK(!level_gloss::validate(b, MinimalImageCount(Mode::Detail)));
    b = ValidBinding(Mode::DetailBump);
    b.images[2] = 1u;
    CHECK(!level_gloss::validate(b, MinimalImageCount(Mode::DetailBump)));
    b = ValidBinding(Mode::Bump);
    b.images[1] = 2u;
    CHECK(!level_gloss::validate(b, MinimalImageCount(Mode::Bump)));
    b = ValidBinding(Mode::TerrainFlat);
    b.images[0] = 0u;
    CHECK(!level_gloss::validate(b, 0));
    b = ValidBinding(Mode::Flat);
    b.images[3] = 1u;
    CHECK(!level_gloss::validate(b, 0));
    b = ValidBinding(Mode::Foliage);
    b.images[1] = 3u;
    CHECK(!level_gloss::validate(b, 0));
}

TEST(LevelGloss, ValidationKeepsReusedImagesAllowed)
{
    Binding b = ValidBinding(Mode::Terrain);
    b.images[0] = b.images[1] = b.images[2] = b.images[3] = 2u;
    CHECK(level_gloss::validate(b, 3));

    b = ValidBinding(Mode::Detail);
    b.images[0] = b.images[1] = 1u;
    CHECK(level_gloss::validate(b, 2));

    b = ValidBinding(Mode::Bump);
    CHECK(level_gloss::validate(b, 1));
}

TEST(LevelGloss, ScaleIsFinitePositiveOnlyOnScalingModes)
{
    const Mode scaling[] = {Mode::Detail, Mode::DetailBump, Mode::Terrain};
    const float accepted[] = {2.5f, 100.f, std::nextafterf(0.f, 1.f), 1e-30f};
    const float rejected[] = {0.f, -1.f, -1e-30f, std::nextafterf(0.f, -1.f),
                              std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity(),
                              -std::numeric_limits<float>::infinity()};
    for (Mode mode : scaling)
    {
        const std::size_t images = MinimalImageCount(mode);
        for (float scale : accepted)
        {
            Binding b = ValidBinding(mode);
            b.scale = scale;
            CHECK(level_gloss::validate(b, images));
        }
        for (float scale : rejected)
        {
            Binding b = ValidBinding(mode);
            b.scale = scale;
            CHECK(!level_gloss::validate(b, images));
        }
    }

    // Every other known mode pins scale to exactly 1.
    const Mode fixed[] = {Mode::Flat, Mode::Foliage, Mode::Bump, Mode::TerrainFlat};
    for (Mode mode : fixed)
    {
        const std::size_t images = MinimalImageCount(mode);
        Binding b = ValidBinding(mode);
        b.scale = 1.f;
        CHECK(level_gloss::validate(b, images));
        const float fixedRejected[] = {std::nextafterf(1.f, 0.f), std::nextafterf(1.f, 2.f), 2.f, 0.f, -1.f,
                                       std::numeric_limits<float>::quiet_NaN(),
                                       std::numeric_limits<float>::infinity()};
        for (float scale : fixedRejected)
        {
            b = ValidBinding(mode);
            b.scale = scale;
            CHECK(!level_gloss::validate(b, images));
        }
    }
}

TEST(LevelGloss, DryWetAreInclusiveUnitWeightsOnFoliageOnly)
{
    // Foliage takes finite dry/wet inside the closed [0, 1] interval.
    const std::size_t images = MinimalImageCount(Mode::Foliage);
    const float accepted[][2] = {{0.f, 0.f}, {0.f, 1.f}, {1.f, 0.f}, {1.f, 1.f},
                                 {0.25f, 0.75f}};
    for (const auto& pair : accepted)
    {
        Binding b = ValidBinding(Mode::Foliage);
        b.dry = pair[0];
        b.wet = pair[1];
        CHECK(level_gloss::validate(b, images));
    }
    const float rejected[] = {std::nextafterf(0.f, -1.f), std::nextafterf(1.f, 2.f), -0.5f, 1.5f,
                              std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity(),
                              -std::numeric_limits<float>::infinity()};
    for (float dry : rejected)
    {
        Binding b = ValidBinding(Mode::Foliage);
        b.dry = dry;
        CHECK(!level_gloss::validate(b, images));
        b = ValidBinding(Mode::Foliage);
        b.wet = dry;
        CHECK(!level_gloss::validate(b, images));
    }

    // Every other known mode pins dry and wet to exactly zero, nonfinite
    // included: NaN and infinities are not zero.
    const Mode others[] = {Mode::Flat, Mode::Bump, Mode::Detail, Mode::DetailBump,
                           Mode::Terrain, Mode::TerrainFlat};
    for (Mode mode : others)
    {
        const std::size_t count = MinimalImageCount(mode);
        Binding b = ValidBinding(mode);
        CHECK(level_gloss::validate(b, count));
        b.dry = std::nextafterf(0.f, 1.f);
        CHECK(!level_gloss::validate(b, count));
        b = ValidBinding(mode);
        b.wet = 0.5f;
        CHECK(!level_gloss::validate(b, count));
        b = ValidBinding(mode);
        b.dry = std::numeric_limits<float>::quiet_NaN();
        CHECK(!level_gloss::validate(b, count));
        b = ValidBinding(mode);
        b.wet = std::numeric_limits<float>::infinity();
        CHECK(!level_gloss::validate(b, count));
        b = ValidBinding(mode);
        b.dry = -1.f;
        CHECK(!level_gloss::validate(b, count));
    }
}

TEST(LevelGloss, ValidateIgnoresFoliageNormal)
{
    // validate() is gloss-only: the foliageNormal field never changes its
    // verdict on any mode.
    Binding foliage = ValidBinding(Mode::Foliage);
    CHECK(level_gloss::validate(foliage, MinimalImageCount(Mode::Foliage)));
    foliage.foliageNormal = 0u;
    CHECK(level_gloss::validate(foliage, 1));
    foliage.foliageNormal = 12345u;
    CHECK(level_gloss::validate(foliage, 20000));
    foliage.foliageNormal = unused;
    CHECK(level_gloss::validate(foliage, MinimalImageCount(Mode::Foliage)));

    Binding bump = ValidBinding(Mode::Bump);
    CHECK(level_gloss::validate(bump, MinimalImageCount(Mode::Bump)));
    bump.foliageNormal = 0u;
    CHECK(level_gloss::validate(bump, MinimalImageCount(Mode::Bump)));
}

TEST(LevelGloss, ValidateSurfaceDefaultsToUnset)
{
    // The default binding carries foliageNormal == unused.
    const Binding b{};
    CHECK_EQ(b.foliageNormal, unused);
}

TEST(LevelGloss, ValidateSurfaceAcceptsOneValidFoliageNormal)
{
    // Foliage with a real in-range normal passes, on textureless and larger
    // image counts alike.
    Binding b = ValidBinding(Mode::Foliage);
    b.foliageNormal = 0u;
    CHECK(level_gloss::validateSurface(b, 1));
    CHECK(level_gloss::validateSurface(b, 2));
    CHECK(level_gloss::validateSurface(b, 1000000));

    // Reused normal image ids stay allowed: Foliage samples no images[] slot
    // so any catalog id below the count is fine.
    b.foliageNormal = 3u;
    CHECK(level_gloss::validateSurface(b, 4));
}

TEST(LevelGloss, ValidateSurfaceRejectsBadFoliageNormals)
{
    // The unset sentinel is invalid on Foliage even though validate() accepts
    // the same binding.
    Binding b = ValidBinding(Mode::Foliage);
    CHECK_EQ(b.foliageNormal, unused);
    CHECK(level_gloss::validate(b, MinimalImageCount(Mode::Foliage)));
    CHECK(!level_gloss::validateSurface(b, MinimalImageCount(Mode::Foliage)));
    CHECK(!level_gloss::validateSurface(b, 0));
    CHECK(!level_gloss::validateSurface(b, 1000000));

    // Boundary: exactly one past the largest accepted id fails.
    b.foliageNormal = 0u;
    CHECK(level_gloss::validateSurface(b, 1));
    CHECK(!level_gloss::validateSurface(b, 0));
    b.foliageNormal = 6u;
    CHECK(level_gloss::validateSurface(b, 7));
    CHECK(!level_gloss::validateSurface(b, 7 - 1));
    CHECK(!level_gloss::validateSurface(b, 6));

    // A gloss-invalid Foliage binding never passes surface validation either.
    b = ValidBinding(Mode::Foliage);
    b.foliageNormal = 0u;
    b.wet = 1.5f;
    CHECK(!level_gloss::validate(b, 1));
    CHECK(!level_gloss::validateSurface(b, 1));
}

TEST(LevelGloss, ValidateSurfacePinsUnsetNormalOffFoliage)
{
    // Every non-Foliage mode requires foliageNormal == unused.
    const Mode others[] = {Mode::Flat, Mode::Bump, Mode::Detail, Mode::DetailBump,
                           Mode::Terrain, Mode::TerrainFlat};
    for (Mode mode : others)
    {
        const std::size_t count = MinimalImageCount(mode);
        Binding b = ValidBinding(mode);
        CHECK_EQ(b.foliageNormal, unused);
        CHECK(level_gloss::validateSurface(b, count));
        b.foliageNormal = 0u;
        CHECK(!level_gloss::validateSurface(b, count == 0 ? 1 : count));
        b = ValidBinding(mode);
        b.foliageNormal = 5u;
        CHECK(!level_gloss::validateSurface(b, 1000000));
    }
}

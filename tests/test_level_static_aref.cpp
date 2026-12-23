#include "mini_test.h"

#include "../ogsr_engine/Include/level_static_aref.h"
#include "../ogsr_engine/Include/level_surface_shader.h"

#include <limits>

namespace {

constexpr auto kFamily = "def_shaders\\def_aref";
constexpr auto kSteepPs = "deffer_base_lmh_aref_steep-hq";
using level_surface::Kind;

struct StaticArefFixture {
    level_view::View view{};
    bool cutout = false;

    StaticArefFixture() {
        view.deferred = true;
        view.draws.resize(2);
        view.draws[1].ordinal = 1;
        view.staticAref = level_view::StaticAref{0.75f, {{}, kSteepPs}};
    }

    bool select(size_t index = 1, bool deferred = true, bool tree = false,
        std::string_view family = kFamily, Kind kind = Kind::Diagnostic) {
        return level_static_aref::select(view, view.draws[index], deferred, tree, family, kind, cutout);
    }
};

} // namespace

TEST(LevelStaticAref, DefaultsOnOnlyForEligibleLiveGradedDeferredMain)
{
    using level_static_aref::enabled;
    for (wchar_t value : {L'\0', L'1', L'x'})
        CHECK(enabled(false, true, true, true, false, value, true, false));
    CHECK(!enabled(false, true, true, true, false, L'0', true, false));
    for (bool live : {false, true}) {
        for (bool synthetic : {false, true}) {
            if (live && !synthetic) continue;
            CHECK(!enabled(false, true, true, true, false, L'\0', live, synthetic));
            CHECK(!enabled(false, true, true, true, false, L'0', live, synthetic));
            CHECK(!enabled(false, true, true, true, false, L'x', live, synthetic));
            CHECK(enabled(false, true, true, true, false, L'1', live, synthetic));
        }
    }
    CHECK(!enabled(true, true, true, true, false, L'1'));
    CHECK(!enabled(false, false, true, true, false, L'1'));
    CHECK(!enabled(false, true, false, true, false, L'1'));
    CHECK(!enabled(false, true, true, false, false, L'1'));
    CHECK(!enabled(false, true, true, true, true, L'1'));
}

TEST(LevelStaticAref, RequiresMatchingDiagnosticFamilyAndKnownArefPass)
{
    using level_static_aref::candidate;
    using level_static_aref::confirmedPass;
    CHECK(candidate(kFamily, Kind::Diagnostic));
    CHECK(candidate("DEF_SHADERS\\DEF_AREF", Kind::Diagnostic));
    CHECK(!candidate(kFamily, Kind::Cutout));
    CHECK(!candidate("def_shaders\\def_aref_noblend", Kind::Diagnostic));
    CHECK(!candidate("def_shaders\\def_trans", Kind::Diagnostic));
    CHECK(confirmedPass(kSteepPs) == kSteepPs);
    CHECK(confirmedPass("deffer_base_aref_flat") == "deffer_base_aref_flat");
    CHECK(confirmedPass("deffer_base_lmh_steep-hq").empty());
    CHECK(confirmedPass("deffer_base_lmh_aref_steep-hq_extra").empty());
    CHECK(confirmedPass("shadow_direct_base_aref").empty());
}

TEST(LevelStaticAref, SelectsOnlyMarkedStaticDraw)
{
    StaticArefFixture f;
    CHECK(f.select());
    CHECK(f.cutout);
    CHECK(f.select(0, true, true, "flora\\leaf_wave", Kind::Cutout));
    CHECK(!f.cutout);
    CHECK(!f.select(1, true, true));
    CHECK(!f.select(1, true, false, "def_shaders\\def_trans"));
    CHECK(!f.select(1, true, false, kFamily, Kind::Cutout));
    CHECK(!f.select(1, false));
    f.view.deferred = false;
    CHECK(!f.select());
    f.view.deferred = true;
    f.view.pip = true;
    CHECK(!f.select());
    f.view.staticAref.reset();
    CHECK(f.select(1, false));
    CHECK(!f.cutout);
}

TEST(LevelStaticAref, AcceptsFlatClassicDetailAndSteepDetailPasses)
{
    StaticArefFixture f;
    for (auto ps : {"deffer_base_aref_flat", "deffer_base_aref_bump_d-hq",
             "deffer_base_lmh_aref_steep_db-hq"}) {
        f.view.staticAref->pixelShaders[1] = ps;
        CHECK(f.select());
        CHECK(f.cutout);
    }
}

TEST(LevelStaticAref, DeferredClipUsesShiftedBaseAlphaOnlyWithStaticFlag)
{
    const std::string_view shader = level_surface::source;
    constexpr std::string_view cutout =
        "if (kind == 3u)\n"
        "    {\n"
        "        albedo = baseTexture.Sample(smp_base, finalUv);\n"
        "        float coverage = albedo.a;\n"
        "        [branch] if (staticArefFinalUv == 0.0f)\n"
        "            coverage = baseTexture.Sample(smp_base, input.texcoord).a;\n"
        "        clip(coverage - alphaRef);";
    CHECK(shader.find(cutout) != std::string_view::npos);
}

TEST(LevelStaticAref, RejectsInvalidSnapshotAndDrawOrdinal)
{
    StaticArefFixture f;
    using Limits = std::numeric_limits<float>;
    for (float threshold : {-0.01f, 1.01f, Limits::infinity(), Limits::quiet_NaN()}) {
        f.view.staticAref->threshold = threshold;
        CHECK(!f.select());
    }
    for (float endpoint : {0.f, 1.f}) {
        f.view.staticAref->threshold = endpoint;
        CHECK(f.select());
        CHECK(f.cutout);
    }
    f.view.draws[1].ordinal = 2;
    CHECK(!f.select());
    f.view.draws[1].ordinal = 1;
    f.view.staticAref->pixelShaders[1] = "deffer_base_lmh_steep-hq";
    CHECK(!f.select());
    f.view.staticAref->pixelShaders.pop_back();
    CHECK(!f.select());
}

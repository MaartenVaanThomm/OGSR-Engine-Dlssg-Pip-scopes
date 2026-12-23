#include "mini_test.h"

#include "../ogsr_engine/Include/level_pip_wind.h"
#include "../ogsr_engine/Include/level_view.h"

#include <initializer_list>

TEST(LevelPipWind, ClassifiesShippedNormalVertexShaders)
{
    using namespace level_pip_wind;

    for (const char* name : {"deffer_tree_s_flat", "deffer_tree_s_flat_d",
             "deffer_tree_s_bump", "deffer_tree_s_bump_d",
             "deffer_tree_s_bump-hq", "deffer_tree_s_bump_d-hq"})
        CHECK(classify(name) == Variant::Still);

    for (const char* name : {"deffer_tree_flat", "deffer_tree_flat_d",
             "deffer_tree_bump", "deffer_tree_bump_d",
             "deffer_tree_bump-hq", "deffer_tree_bump_d-hq"})
        CHECK(classify(name) == Variant::Trunk);

    for (const char* name : {"deffer_tree_branch_flat",
             "deffer_tree_branch_bump-hq", "deffer_tree_branch_bump_d-hq"})
        CHECK(classify(name) == Variant::Branch);

    for (const char* name : {"", "shadow_direct_tree_aref",
             "deffer_tree_something_flat", "deffer_tree_flat-hq",
             "deffer_tree_branch_flat_d", "deffer_tree_bump(TESS_PN,)"})
        CHECK(classify(name) == Variant::Unknown);
}

TEST(LevelPipWind, RequiresCurrentWindForMovingShadersAndSelectedWavesForBranches)
{
    using namespace level_pip_wind;
    constexpr std::uint32_t image = 42u;

    Binding binding;
    const auto error = [&binding](bool current, std::uint32_t currentImage) -> std::string_view {
        const char* message = bindingError(binding, current, currentImage);
        return message ? message : "";
    };
    CHECK(error(false, unused) == "pip_wind_missing_vs");
    binding.vertexShader = "shadow_direct_tree_aref";
    CHECK(error(false, unused) == "pip_wind_unknown_vs");
    binding.vertexShader = "deffer_tree_s_flat";
    binding.variant = Variant::Still;
    CHECK(bindingError(binding, false, unused) == nullptr);

    binding.vertexShader = "deffer_tree_flat_d";
    binding.variant = Variant::Trunk;
    CHECK(error(true, image) == "pip_wind_missing_vs_constants");
    binding.currentConstants = true;
    CHECK(error(false, image) == "pip_wind_missing_current");
    CHECK(bindingError(binding, true, image) == nullptr);

    binding.vertexShader = "deffer_tree_branch_bump_d-hq";
    binding.variant = Variant::Branch;
    CHECK(error(true, image) == "pip_wind_missing_s_waves");
    binding.wavesStage = 256u;
    binding.wavesName = "fx\\wind_wave";
    CHECK(error(true, image) == "pip_wind_unmapped_s_waves");
    binding.wavesImage = image + 1u;
    CHECK(error(true, image) == "pip_wind_s_waves_mismatch");
    binding.wavesImage = image;
    CHECK(bindingError(binding, true, image) == nullptr);
}

TEST(LevelPipWind, MainDefaultsOnOnlyForEligibleGradedViewsAndKeepsViewGatesIndependent)
{
    using level_view::mainTreeParityEnabled;
    CHECK(mainTreeParityEnabled(true, true, L'1'));
    CHECK(!mainTreeParityEnabled(false, true, L'1'));
    CHECK(!mainTreeParityEnabled(true, false, L'1'));
    CHECK(!mainTreeParityEnabled(true, true, L'0'));
    for (wchar_t value : {L'\0', L'x', L' '}) {
        CHECK(mainTreeParityEnabled(true, true, value));
        CHECK(!mainTreeParityEnabled(true, false, value));
    }

    level_view::View view{};
    CHECK(!level_view::treeWindEnabled(view));
    view.mainWind = true;
    CHECK(level_view::treeWindEnabled(view));
    view.pip = true;
    CHECK(!level_view::treeWindEnabled(view));
    view.pipWind = true;
    CHECK(level_view::treeWindEnabled(view));
    view.mainWind = false;
    view.pip = false;
    CHECK(!level_view::treeWindEnabled(view));
}

TEST(LevelPipWind, MainWindRequiresProducerAndAvailablePlayback)
{
    for (bool requested : {false, true})
        for (bool producer : {false, true})
            for (bool playback : {false, true})
                CHECK(level_view::mainTreeWindEnabled(requested, producer, playback) ==
                    (requested && producer && playback));
}

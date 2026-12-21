#include "mini_test.h"

#include "../ogsr_engine/Include/level_post_dof.h"

#include <cstddef>
#include <initializer_list>
#include <limits>

namespace
{
using namespace level_post_dof;

TEST(LevelPostDof, EachR4ZeroCheckIsRequired)
{
    const ZeroChecks all{true, true, true, true};
    CHECK(r4Decision(false, 0, all) == Reason::zeroParams);
    for (std::size_t component = 0; component < all.size(); ++component)
    {
        auto zero = all;
        zero[component] = false;
        CHECK(r4Decision(false, 0, zero) == Reason::eligible);
    }
}

TEST(LevelPostDof, ThermalAndPipTakePrecedenceOverParameterChecks)
{
    const ZeroChecks nonzero{false, true, true, true};
    const ZeroChecks all{true, true, true, true};
    for (int pnvMode : {2, 3})
    {
        CHECK(r4Decision(false, pnvMode, all) == Reason::heatvision);
        CHECK(r4Decision(false, pnvMode, nonzero) == Reason::heatvision);
        CHECK(r4Decision(true, pnvMode, nonzero) == Reason::pipView);
    }
    CHECK(r4Decision(false, 1, nonzero) == Reason::eligible);
    CHECK(r4Decision(false, 4, nonzero) == Reason::eligible);
    CHECK(r4Decision(true, 0, all) == Reason::pipView);
    CHECK(Inputs{}.reason == Reason::unavailable);
}

TEST(LevelPostDof, HudProjectionUncompressesAndClampsDepth)
{
    auto inputs = fixtureInputs(32, 24);
    // Poison the world coefficients to catch using projection.xy.
    inputs.projection[0] = 50.f;
    inputs.projection[1] = -20.f;
    CHECK_NEAR(viewDepth(fixtureNearDepth, inputs), 0.12903226f, 1e-6f);
    CHECK_NEAR(viewDepth(0.02f, inputs), 4.f, 1e-5f);
    CHECK_NEAR(viewDepth(fixtureFarDepth, inputs), 4.f, 1e-5f);
}

TEST(LevelPostDof, DisplayControlsScalarCaAndTapAspectWithIndependentRaster)
{
    const auto inputs = fixtureInputs(1920, 1080);
    const auto constants = shaderConstants(inputs, 1280, 720);
    CHECK_NEAR(constants.chromaticOffset, 4.f / 1920.f, 1e-7f);
    CHECK_NEAR(constants.screenAspect, 1080.f / 1920.f, 1e-7f);
    CHECK_NEAR(constants.inverseRasterWidth, 1.f / 1280.f, 1e-7f);
    CHECK_NEAR(constants.inverseRasterHeight, 1.f / 720.f, 1e-7f);
    CHECK_EQ(constants.projectionZ, inputs.projection[2]);
    CHECK_EQ(constants.projectionW, inputs.projection[3]);
}

TEST(LevelPostDof, FixtureSeparatesWeaponAndFarBlur)
{
    const auto inputs = fixtureInputs(32, 24);
    CHECK(validShaderInputs(inputs));
    const auto nearWeights = weights(viewDepth(fixtureNearDepth, inputs), 0.48f, 0.48f, inputs);
    CHECK_EQ(nearWeights.nearBlur, 16.f);
    CHECK_EQ(nearWeights.peripheralBlend, 0.f);
    CHECK_EQ(nearWeights.farBlend, 0.f);
    CHECK_NEAR(weights(0.5f, 0.5f, 0.5f, inputs).nearBlur, 8.f, 1e-5f);
    const auto inFocus = weights(0.9f, 0.5f, 0.5f, inputs);
    CHECK_EQ(inFocus.nearBlur, 0.f);
    CHECK_EQ(inFocus.farBlend, 0.f);
    const auto farWeights = weights(viewDepth(fixtureFarDepth, inputs), 0.52f, 0.48f, inputs);
    CHECK_EQ(farWeights.nearBlur, 0.f);
    CHECK_EQ(farWeights.farBlend, 1.f);
    CHECK_NEAR(weights(1.7f, 0.5f, 0.5f, inputs).farBlend, 0.5f, 1e-6f);
    const auto sky = weights(skyEpsilon, 0.5f, 0.5f, inputs);
    CHECK_EQ(sky.nearBlur, 0.f);
    CHECK_EQ(sky.farBlend, 1.f);
}

TEST(LevelPostDof, PeripheralControlsNearRadiusAndBlur2Mix)
{
    auto inputs = fixtureInputs(32, 24);
    inputs.peripheral = 0.5f;
    inputs.params[2] = 0.f;
    inputs.params[3] = 0.5f;
    const auto center = weights(3.f, 0.5f, 0.5f, inputs);
    const auto edge = weights(3.f, 0.f, 0.f, inputs);
    CHECK_EQ(center.nearBlur, 0.f);
    CHECK_EQ(center.farBlend, 0.f);
    CHECK_EQ(edge.nearBlur, 0.5f);
    CHECK_NEAR(edge.peripheralBlend, 0.73f, 1e-6f);
    CHECK_EQ(edge.farBlend, 0.f);
}

TEST(LevelPostDof, RejectsInvalidBindings)
{
    auto inputs = fixtureInputs(0, 24);
    CHECK(!validShaderInputs(inputs));
    inputs = fixtureInputs(32, 24);
    inputs.depthHeight = 0;
    CHECK(!validShaderInputs(inputs));
    inputs = fixtureInputs(32, 24);
    inputs.params[3] = std::numeric_limits<float>::infinity();
    CHECK(!validShaderInputs(inputs));
    inputs = fixtureInputs(32, 24);
    inputs.projection[2] = 0.f;
    CHECK(!validShaderInputs(inputs));
}
} // namespace

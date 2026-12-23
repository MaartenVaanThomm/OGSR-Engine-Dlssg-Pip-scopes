#include "mini_test.h"

#include "../ogsr_engine/Include/level_post_blur.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace
{
using namespace level_post_blur;

TEST(LevelPostBlur, SixDisplaySizedDrawsWithIndependentInputs)
{
    constexpr auto passes = makePasses({1919, 1079}, false).value();
    constexpr std::array<Image, 6> sources{Image::postLensMain, Image::blurH2, Image::postLensMain,
        Image::blurH4, Image::postLensMain, Image::blurH8};
    constexpr std::array<Image, 6> destinations{Image::blurH2, Image::blur2, Image::blurH4,
        Image::blur4, Image::blurH8, Image::blur8};
    constexpr std::array<Extent, 6> sourceExtents{{{1919, 1079}, {959, 539}, {1919, 1079},
        {479, 269}, {1919, 1079}, {239, 134}}};
    constexpr std::array<Extent, 6> destinationExtents{{{959, 539}, {959, 539}, {479, 269},
        {479, 269}, {239, 134}, {239, 134}}};
    constexpr std::array<std::array<float, 4>, 6> params{{{1.f, 0.f, 959.5f, 539.5f},
        {0.f, 1.f, 959.5f, 539.5f}, {1.f, 0.f, 479.75f, 269.75f}, {0.f, 1.f, 479.75f, 269.75f},
        {1.f, 0.f, 239.875f, 134.875f}, {0.f, 1.f, 239.875f, 134.875f}}};

    static_assert(passes.size() == std::size_t{6});
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        const auto& pass = passes[i];
        CHECK(pass.source == sources[i]);
        CHECK(pass.destination == destinations[i]);
        // Native slots index the source and destination descriptors by Image.
        CHECK_EQ(static_cast<std::size_t>(pass.destination), i + 1);
        CHECK_EQ(pass.sourceExtent.width, sourceExtents[i].width);
        CHECK_EQ(pass.sourceExtent.height, sourceExtents[i].height);
        CHECK_EQ(pass.destinationExtent.width, destinationExtents[i].width);
        CHECK_EQ(pass.destinationExtent.height, destinationExtents[i].height);
        CHECK(pass.r4Params == params[i]);
    }
}

TEST(LevelPostBlur, SkipsPipAndRejectsExtentsWithMissingTargets)
{
    CHECK(!makePasses({1920, 1080}, true));
    CHECK(!makePasses({7, 1080}, false));
    CHECK(!makePasses({1920, 7}, false));
    CHECK(!makePasses({0, 0}, false));
    constexpr auto minimum = makePasses({8, 8}, false).value();
    static_assert(minimum.back().destinationExtent.width == 1u);
    static_assert(minimum.back().destinationExtent.height == 1u);
    CHECK(referencePass(minimum.front(), {8, 8}, {}, TargetFormat::rgba16Float).empty());
}

TEST(LevelPostBlur, FlatFieldKeepsRgbAtEveryScaleAndWritesOpaqueAlpha)
{
    constexpr Extent display{19, 17};
    constexpr auto passes = makePasses(display, false).value();
    const Pixel flat{0.12f, 0.51f, 0.91f, 0.25f};
    const std::vector<Pixel> source(display.pixelCount(), flat);
    for (std::size_t i = 0; i < passes.size(); i += 2)
    {
        for (const auto format : {TargetFormat::rgba16Float, TargetFormat::rgba8Unorm})
        {
            const auto first = referencePass(passes[i], display, source, format);
            const auto second = referencePass(passes[i + 1], display, first, format);
            const Pixel expected = format == TargetFormat::rgba8Unorm
                ? Pixel{31.f / 255.f, 130.f / 255.f, 232.f / 255.f, 1.f}
                : Pixel{0.12f, 0.51f, 0.91f, 1.f};
            CHECK_EQ(first.size(), passes[i].destinationExtent.pixelCount());
            CHECK_EQ(second.size(), passes[i + 1].destinationExtent.pixelCount());
            for (const auto* image : {&first, &second})
            {
                for (const Pixel& pixel : *image)
                    for (std::size_t c = 0; c < expected.size(); ++c)
                        CHECK_NEAR(pixel[c], expected[c], 1e-6);
            }
        }
    }
    CHECK(std::all_of(source.begin(), source.end(), [&](const Pixel& pixel) { return pixel == flat; }));
}

TEST(LevelPostBlur, CornerImpulseMatchesSpiralAndClampOnOddExtents)
{
    constexpr Extent display{19, 17};
    constexpr auto passes = makePasses(display, false).value();
    std::vector<Pixel> source(display.pixelCount());
    source.front() = {1.f, 0.f, 0.f, 0.f};

    // Pinned from the shader recurrence with normalized pixel centers and
    // mip-0 bilinear edge replication. The two pairs have 9x8 and 4x4 viewports.
    const auto halfH = referencePass(passes[0], display, source, TargetFormat::rgba16Float);
    const auto half = referencePass(passes[1], display, halfH, TargetFormat::rgba16Float);
    CHECK_NEAR(halfH.at(0)[0], 0.19535191, 2e-5);
    CHECK_NEAR(halfH.at(1)[0], 0.03665324, 2e-5);
    CHECK_NEAR(half.at(0)[0], 0.17987299, 2e-5);
    CHECK_NEAR(half.at(1)[0], 0.05800840, 2e-5);
    CHECK_EQ(half.back()[0], 0.f);
    CHECK_EQ(half.front()[1], 0.f);

    const auto quarterH = referencePass(passes[2], display, source, TargetFormat::rgba16Float);
    const auto quarter = referencePass(passes[3], display, quarterH, TargetFormat::rgba16Float);
    CHECK_NEAR(quarterH.at(0)[0], 0.18870091, 2e-5);
    CHECK_NEAR(quarter.at(0)[0], 0.08931733, 2e-5);
    CHECK_NEAR(quarter.at(4)[0], 0.04653828, 2e-5);

    const auto r4HalfH = referencePass(passes[0], display, source, TargetFormat::rgba8Unorm);
    const auto r4Half = referencePass(passes[1], display, r4HalfH, TargetFormat::rgba8Unorm);
    CHECK_NEAR(r4HalfH.at(0)[0], 50.f / 255.f, 1e-6);
    CHECK_NEAR(r4Half.at(0)[0], 46.f / 255.f, 1e-6);
    CHECK_NEAR(r4Half.at(1)[0], 15.f / 255.f, 1e-6);
}

TEST(LevelPostBlur, EighthPairSpreadsAnImpulseAcrossTheTwoByTwoTarget)
{
    constexpr Extent display{19, 17};
    constexpr auto passes = makePasses(display, false).value();
    std::vector<Pixel> source(display.pixelCount());
    source[4 * 19 + 4][0] = 1.f;
    const auto first = referencePass(passes[4], display, source, TargetFormat::rgba16Float);
    const auto second = referencePass(passes[5], display, first, TargetFormat::rgba16Float);
    CHECK_NEAR(first.at(0)[0], 0.02072314, 2e-5);
    CHECK_EQ(first.at(3)[0], 0.f);
    CHECK_NEAR(second.at(0)[0], 0.01689017, 2e-5);
    CHECK_NEAR(second.at(3)[0], 0.00046876, 2e-6);
}

TEST(LevelPostBlur, HighlightChangesNeighborAndInjectedClampLosesEnergy)
{
    constexpr Extent display = traceExtent;
    constexpr auto passes = makePasses(display, false).value();
    constexpr auto fp = TargetFormat::rgba16Float;
    constexpr auto unorm = TargetFormat::rgba8Unorm;
    constexpr std::size_t peak = 4 * 16 + 4;
    constexpr std::size_t neighbor = 4 * 16 + 5;
    std::vector<Pixel> source(display.pixelCount());
    source[traceY * display.width + traceX][0] = traceDim;
    const auto dimH = referencePass(passes[0], display, source, fp);
    const auto dim = referencePass(passes[1], display, dimH, fp);
    source[traceY * display.width + traceX][0] = traceBright;
    const auto brightH = referencePass(passes[0], display, source, fp);
    const auto bright = referencePass(passes[1], display, brightH, fp);
    CHECK_NEAR(brightH.at(peak)[0], 1.50618655, 2e-5);
    CHECK_EQ(brightH.at(neighbor)[0], 0.f);
    CHECK_NEAR(dim.at(neighbor)[0], 0.00574886, 2e-6);
    CHECK_NEAR(bright.at(neighbor)[0], 0.18396349, 2e-5);
    CHECK_NEAR(bright.at(neighbor)[0], dim.at(neighbor)[0] * 32.f, 2e-6);

    // Inject saturation at the actual draw boundary, with the same second draw.
    auto clampedH = brightH;
    for (auto& pixel : clampedH)
        pixel[0] = std::clamp(pixel[0], 0.f, 1.f);
    const auto clamped = referencePass(passes[1], display, clampedH, fp);
    CHECK_NEAR(clamped.at(neighbor)[0], 0.15551155, 2e-5);
    CHECK(bright.at(neighbor)[0] - clamped.at(neighbor)[0] > 0.028f);

    const auto r4H = referencePass(passes[0], display, source, unorm);
    const auto r4 = referencePass(passes[1], display, r4H, unorm);
    CHECK_EQ(r4H.at(peak)[0], 1.f);
    CHECK_NEAR(r4.at(neighbor)[0], 40.f / 255.f, 1e-6);
}

TEST(LevelPostBlur, BothDrawsPreserveSignedFp16RangeAtAllScales)
{
    constexpr Extent display{19, 17};
    constexpr auto passes = makePasses(display, false).value();
    constexpr Pixel flat{8.f, -0.5f, 0.25f, 0.125f};
    const std::vector<Pixel> source(display.pixelCount(), flat);
    for (std::size_t i = 0; i < passes.size(); i += 2)
    {
        const auto first = referencePass(passes[i], display, source, TargetFormat::rgba16Float);
        const auto second = referencePass(passes[i + 1], display, first, TargetFormat::rgba16Float);
        for (const auto* image : {&first, &second})
        {
            CHECK(!image->empty());
            for (const auto& pixel : *image)
            {
                CHECK_NEAR(pixel[0], flat[0], 1e-6);
                CHECK_NEAR(pixel[1], flat[1], 1e-6);
                CHECK_NEAR(pixel[2], flat[2], 1e-6);
                CHECK_EQ(pixel[3], 1.f);
            }
        }
    }
}
} // namespace

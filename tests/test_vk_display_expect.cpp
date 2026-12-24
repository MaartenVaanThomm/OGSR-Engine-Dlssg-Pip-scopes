// CPU expectations of the Vulkan V5 display passes: sanity of the fixtures and
// proof that every planted fault changes the expected image beyond its
// tolerance. No GPU.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include <cstdio>
#include <utility>

#include "../tools/renderer_research/nativevk/offscreen/passes/display_fixture.h"

namespace
{
using namespace display;

// Pixels where any colour channel differs by more than the pass's tolerance.
int wrong(const Image& a, const Image& b, float absolute, float relative)
{
    int count = 0;
    for (size_t i = 0; i < a.texels.size(); ++i)
        for (int c = 0; c < 3; ++c)
            if (std::fabs(a.texels[i][c] - b.texels[i][c]) > absolute + relative * std::fabs(b.texels[i][c]))
            {
                ++count;
                break;
            }
    return count;
}
// The values of display_tolerance.txt.
constexpr float unorm = .25f / 255.f, halfAbs = .004f, halfRel = .01f;
constexpr int minimum = 100;

int report(const char* name, int count)
{
    std::printf("    %s: %d wrong\n", name, count);
    return count;
}
}

TEST(VkDisplay, FixtureDrivesEveryPass)
{
    const fixture::Inputs in;
    const fixture::Chain c = fixture::run(in);
    for (const Image* image : {&c.shaftImages.combined, &c.combined, &c.withSprite, &c.bloomImages.result})
        for (const F4& t : image->texels)
            CHECK(std::isfinite(t.x) && std::isfinite(t.y) && std::isfinite(t.z));
    CHECK(report("shafts add light", wrong(c.shaftImages.combined, in.sceneImage, halfAbs, halfRel)) >= minimum);
    CHECK(report("sprite", wrong(c.withSprite, c.combined, halfAbs, halfRel)) >= minimum);
}

TEST(VkDisplay, ShaftsFaults)
{
    const fixture::Inputs in;
    const auto good = shafts(in.sceneImage, in.positionImage, in.display, in.camera);
    const auto wide = shafts(in.sceneImage, in.positionImage, in.display, in.camera, Format::half);
    CHECK(report("wider shaft targets", wrong(wide.pass3, good.pass3, unorm, 0)) >= minimum);
    Display d = in.display;
    SunShafts s = in.shafts;
    s.intensity /= 3.3f;
    d.shafts = &s;
    CHECK(report("no 3.3 factor", wrong(shafts(in.sceneImage, in.positionImage, d, in.camera).combined,
        good.combined, halfAbs, halfRel)) >= minimum);
}

TEST(VkDisplay, BlurFaults)
{
    const fixture::Inputs in;
    const auto shaft = shafts(in.sceneImage, in.positionImage, in.display, in.camera);
    const auto good = blur(shaft.combined);
    CHECK(report("wider blur targets",
        wrong(blur(shaft.combined, Format::half).vertical, good.vertical, unorm, 0)) >= minimum);
    CHECK(report("blur before shafts", wrong(blur(in.sceneImage).vertical, good.vertical, unorm, 0)) >= minimum);
    CHECK(report("one blur step", wrong(good.horizontal, good.vertical, unorm, 0)) >= minimum);
}

TEST(VkDisplay, BloomFaults)
{
    const fixture::Inputs in;
    const fixture::Chain c = fixture::run(in);
    const auto make = [&](const Image& emissive, const Display& d, const Image& source) {
        return bloom(source, emissive, in.positionImage, d, fixture::width, fixture::height);
    };
    const Image black(fixture::width, fixture::height, Format::unorm8);
    CHECK(report("no emissive copy", wrong(make(black, in.display, c.blurImages.vertical).result,
        c.bloomImages.result, halfAbs, halfRel)) >= minimum);
    Image wide = in.emissiveImage;
    for (F4& t : wide.texels)
        if (t.x == 1.f)
            t.x = 1.5f; // an emissive target that does not clip
    const Bloom wideBloom = make(wide, in.display, c.blurImages.vertical);
    int alpha = 0; // build alpha is the emissive sum, the only place the clip shows
    for (size_t i = 0; i < wideBloom.build.texels.size(); ++i)
        if (std::fabs(wideBloom.build.texels[i].w - c.bloomImages.build.texels[i].w) > halfAbs)
            ++alpha;
    CHECK(report("wider emissive target (build alpha)", alpha) >= minimum);
    Display d = in.display;
    d.bloom[3] = 1.f;
    CHECK(report("no sky scale", wrong(make(in.emissiveImage, d, c.blurImages.vertical).build,
        c.bloomImages.build, halfAbs, halfRel)) >= minimum);
    CHECK(report("bloom from blur_h_2", wrong(make(in.emissiveImage, in.display, c.blurImages.horizontal).build,
        c.bloomImages.build, halfAbs, halfRel)) >= minimum);
}

TEST(VkDisplay, CombineFaults)
{
    const fixture::Inputs in;
    const fixture::Chain c = fixture::run(in);
    const Image& scene = c.shaftImages.combined;
    const Image empty(fixture::width / 2, fixture::height / 2, Format::half);
    CHECK(report("combine before bloom",
        wrong(finalCombine(scene, empty, in.display, in.camera), c.combined, halfAbs, halfRel)) >= minimum);
    CHECK(report("RGBA8 combine target", wrong(finalCombine(scene, c.bloomImages.result, in.display, in.camera,
        Format::unorm8), c.combined, unorm, 0)) >= minimum);
    Display d = in.display;
    d.flareBlend = 0;
    CHECK(report("no sun flare",
        wrong(finalCombine(scene, c.bloomImages.result, d, in.camera), c.combined, halfAbs, halfRel)) >= minimum);
    d = in.display;
    d.flags = 2;
    CHECK(report("no ACES",
        wrong(finalCombine(scene, c.bloomImages.result, d, in.camera), c.combined, halfAbs, halfRel)) >= minimum);
    d = in.display;
    d.flags = 1;
    CHECK(report("bloom and flare gate off",
        wrong(finalCombine(scene, c.bloomImages.result, d, in.camera), c.combined, halfAbs, halfRel)) >= minimum);
}

TEST(VkDisplay, SpriteFaults)
{
    const fixture::Inputs in;
    const fixture::Chain c = fixture::run(in);
    // Sprite before the combine: the combine overwrites it.
    CHECK(report("sprite before combine", wrong(c.combined, c.withSprite, halfAbs, halfRel)) >= minimum);
    Image noClip = c.combined;
    Image open = in.positionImage;
    for (F4& t : open.texels)
        t.z = 0;
    flareSprite(noClip, open, in.flare, in.camera);
    CHECK(report("no HUD clip", wrong(noClip, c.withSprite, halfAbs, halfRel)) >= minimum);
}

// Targets that are RGBA16F in R4, stored as RGBA8 instead.
TEST(VkDisplay, NarrowTargetFaults)
{
    const fixture::Inputs in;
    const fixture::Chain c = fixture::run(in);
    const auto narrow = [](const Image& image) {
        Image out = image;
        for (F4& t : out.texels)
            for (int i = 0; i < 4; ++i)
                t[i] = convert(t[i], Format::unorm8);
        return out;
    };
    const std::pair<const char*, const Image*> targets[] = {{"shafts combined", &c.shaftImages.combined},
        {"bloom build", &c.bloomImages.build}, {"bloom result", &c.bloomImages.result}, {"combine", &c.combined},
        {"sprite", &c.withSprite}};
    for (const auto& [name, image] : targets)
        CHECK(report(name, wrong(narrow(*image), *image, unorm, 0)) >= minimum);
}

// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "../ogsr_engine/Include/level_surface_anim.h"
#include "../ogsr_engine/Include/vk_deferred_packet.h"
#include "mini_test.h"

#include <array>
#include <string>
#include <vector>
#include <memory>

namespace
{
struct Row
{
    std::array<uint32_t, 6> images;
};
struct Draw
{
    uint32_t material;
};
struct Hemi
{
    uint32_t image;
};
struct Gloss
{
    std::array<uint32_t, 4> images;
    uint32_t foliageNormal, detailImage, detailCorrection, heightImage;
};

struct Fixture
{
    std::vector<Row> materials{{{0, 0, 0, 0, 0, 0}}, {{7, 7, 8, 7, 7, 7}}, {{9, 9, 9, 9, 9, 9}}};
    std::vector<level_surface_anim::Material> animated;
    vk_ui_seq::Sequence sequence;
    explicit Fixture(const char* text)
    {
        CHECK(vk_ui_seq::parse(text, sequence));
        CHECK(level_surface_anim::add(materials, animated, 1u, 7u, sequence, {20u, 21u, 22u}));
    }
    // {material, hemi image, gloss base image, other material, its hemi image} at timeMs.
    std::array<uint32_t, 5> at(uint32_t timeMs) const
    {
        std::vector<Draw> draws{{1u}, {2u}};
        std::vector<Hemi> hemi{{7u}, {7u}};
        std::vector<Gloss> gloss{{{8u, 7u, 8u, 8u}, 8u, 7u, 8u, 8u}};
        level_surface_anim::select(animated, timeMs, draws, hemi, gloss);
        CHECK_EQ(gloss[0].images[1], gloss[0].detailImage);
        CHECK_EQ(gloss[0].images[0], 8u);
        return {draws[0].material, hemi[0].image, gloss[0].images[1], draws[1].material, hemi[1].image};
    }
};

std::shared_ptr<const level_model_surface::Image> image(const char* name)
{
    auto out = std::make_shared<level_model_surface::Image>();
    out->name = name;
    out->bytes = {1};
    return out;
}
} // namespace

TEST(LevelSurfaceAnim, FrameLinesNameTextures)
{
    CHECK_EQ(vk_ui_seq::textureName("fx\\FX_Fire1_01.tga"), std::string("fx\\fx_fire1_01"));
    CHECK_EQ(vk_ui_seq::textureName("water/water_dudv_0"), std::string("water\\water_dudv_0"));
}

TEST(LevelSurfaceAnim, AddsOneRowPerFrame)
{
    Fixture f("10\na\nb\nc\n");
    CHECK_EQ(f.materials.size(), size_t(6));
    CHECK_EQ(f.materials[4].images[0], 21u);
    CHECK_EQ(f.materials[4].images[2], 8u); // not the sequence's base image
    CHECK_EQ(f.materials[1].images[0], 7u);
    CHECK(!level_surface_anim::add(f.materials, f.animated, 1u, 7u, f.sequence, {20u}));
    CHECK_EQ(f.materials.size(), size_t(6));
}

TEST(LevelSurfaceAnim, SelectsByTimeAndWraps)
{
    const Fixture f("10\na\nb\nc\n");
    CHECK(f.at(0) == (std::array<uint32_t, 5>{3u, 20u, 20u, 2u, 7u}));
    CHECK(f.at(199) == (std::array<uint32_t, 5>{4u, 21u, 21u, 2u, 7u}));
    CHECK(f.at(200) == (std::array<uint32_t, 5>{5u, 22u, 22u, 2u, 7u}));
    CHECK_EQ(f.at(300)[0], 3u);
}

TEST(LevelSurfaceAnim, PingPongs)
{
    const Fixture f("cycled\n10\na\nb\nc\n");
    const uint32_t expected[]{3u, 4u, 5u, 5u, 4u, 3u, 3u};
    for (uint32_t i = 0; i < 7u; ++i)
        CHECK_EQ(f.at(i * 100u)[0], expected[i]);
}

TEST(LevelSurfaceAnim, PacketHoldsEveryFrameAndNamesTheCurrentOne)
{
    auto animation = std::make_shared<level_model_surface::Animation>();
    CHECK(vk_ui_seq::parse("10\na\nb\nc\n", animation->sequence));
    animation->images = {image("a@seq@s"), image("b@seq@s"), image("c@seq@s")};
    auto sequence = std::make_shared<level_model_surface::Image>(*animation->images[0]);
    sequence->animation = animation;
    const std::shared_ptr<const level_model_surface::Image> drawn = sequence;
    const auto plain = image("p");

    vk_deferred::PacketStorage storage;
    for (const uint32_t frame : {0u, 1u, 2u})
    {
        storage.reset();
        storage.setTime(frame * 100u);
        CHECK_EQ(storage.modelImage(plain), 0u);
        CHECK_EQ(storage.modelImage(drawn), 1u + frame);
        CHECK_EQ(storage.modelImage(drawn), 1u + frame);
        CHECK_EQ(storage.publishImages()->modelImageCount, 4u);
    }
}

TEST(LevelSurfaceAnim, UnreferencedFrameOfAnUndrawnSequenceIsRejected)
{
    const std::vector<std::string> names{"a@seq@s", "b@seq@s", "c@seq@t", "d@seq@t", "p"};
    const auto stray = [&](const std::vector<int>& referenced) {
        return level_model_surface::firstStrayImage(names.size(),
            [&](size_t i) { return std::string_view(names[i]); }, [&](size_t i) { return referenced[i] != 0; });
    };
    CHECK_EQ(stray({1, 0, 1, 0, 1}), names.size()); // both sequences drawn
    CHECK_EQ(stray({1, 0, 0, 0, 1}), size_t(2));    // t is not drawn
    CHECK_EQ(stray({0, 0, 1, 0, 1}), size_t(0));    // s is not drawn
    CHECK_EQ(stray({1, 0, 1, 0, 0}), size_t(4));    // a plain image stays rejected
}

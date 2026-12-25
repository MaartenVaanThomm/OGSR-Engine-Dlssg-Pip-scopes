// Device-free checks of the module's submitFrame helpers and of the synthetic
// level its GPU host draws (offscreen/module_frames_scene.h).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/game/submit_check.h"
#include "../tools/renderer_research/nativevk/offscreen/module_frames_sections.h"
#include "vk_level.h"

#include <string>

namespace
{
std::string validate(const scene::Level& level, const vk_frame::Frame& frame)
{
    vk_frame::LevelBuffers buffers{};
    buffers.bytes = sizeof(buffers);
    buffers.worldGeneration = 1;
    buffers.sets[0] = {level.vertexSources, &level.indexSource, 2, 1};
    vk_level::Plan plan;
    if (const char* token = vk_level::plan(&buffers, plan))
        return token;
    const vk_level::Resident resident(1, plan);
    const vk_frame::Resident loaded{1, scene::textureCount, scene::width, scene::height, &resident.view()};
    vk_frame::Result result{};
    result.bytes = sizeof(result);
    return vk_frame::validate(frame, loaded, result) ? "" : result.token;
}
}

TEST(VkSubmit, SyntheticFramesPassFrameValidation)
{
    const scene::Level level;
    for (int plant = 0; plant <= static_cast<int>(scene::Plant::Weather); ++plant)
    {
        scene::Options options;
        options.plant = static_cast<scene::Plant>(plant);
        const scene::Frame frame(level, options);
        CHECK_EQ(frame.error, std::string());
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
}

TEST(VkSubmit, SyntheticUiAndUnusedTablesPassFrameValidation)
{
    const scene::Level level;
    scene::Frame frame(level, scene::Options{});
    const scene::UnusedTables tables(frame);
    const scene::Ui ui(501, false);
    frame.frame.ui = &ui.frame;
    frame.frame.deviceFrame = ui.frame.deviceFrame;
    CHECK_EQ(validate(level, frame.frame), std::string());
}

TEST(VkSubmit, SyntheticUiIsPortable)
{
    const scene::Ui ui(501, false);
    CHECK(level_ui::validate(ui.portable()));
    CHECK(!level_ui::receipt(ui.portable()).empty());
}

TEST(VkSubmit, SyntheticSectionFramesPassFrameValidation)
{
    const scene::Level level;
    scene::Options options;
    options.worldGeneration = 1;
    {
        sections::Meadow meadow;
        scene::Frame frame(level, options);
        meadow.apply(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        sections::Equipment equipment;
        scene::Frame frame(level, options);
        equipment.apply(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        sections::Wallmark wallmark;
        scene::Frame frame(level, options);
        wallmark.apply(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        sections::Meadow meadow;
        sections::Wallmark wallmark;
        scene::Frame frame(level, options);
        meadow.apply(frame);
        wallmark.apply(frame, 1, 0.3f);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        sections::Glow glow;
        scene::Frame frame(level, options);
        glow.apply(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
        glow.hide();
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
}

// The frames module_frames.cpp submits with a section next to the sun or without
// the wind: what only the GPU run would otherwise find.
TEST(VkSubmit, SyntheticSunnySectionFrames)
{
    const scene::Level level;
    const scene::Options options;
    vk_frame::Wind wind{};
    wind.image = 1;
    const vk_frame::SunShadows sun = sections::openSun();
    const auto sunny = [&](scene::Frame& frame) {
        frame.view.sections |= vk_frame::Section::wind | vk_frame::Section::sun;
        frame.view.wind = &wind;
        frame.view.sun = &sun;
    };
    {
        sections::Glow glow;
        scene::Frame frame(level, options);
        glow.apply(frame);
        sunny(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        scene::Frame frame(level, options);
        frame.view.sections = 0;
        sunny(frame);
        CHECK_EQ(validate(level, frame.frame), std::string());
    }
    {
        sections::Meadow meadow;
        scene::Frame frame(level, options);
        meadow.apply(frame);
        frame.view.sections = vk_frame::Section::meadow;
        frame.view.wind = nullptr;
        CHECK_EQ(validate(level, frame.frame), std::string("meadow_needs_wind"));
    }
}

// EquipmentPass compacts Frame::images to the ones its bindings name.
TEST(VkSubmit, CompactKeepsOnlyNamedImages)
{
    const scene::Level level;
    scene::Options options;
    sections::Equipment equipment;
    scene::Frame frame(level, options);
    equipment.apply(frame);
    vk_game::DeferredPacket packet{};
    packet.hands = equipment.fixture.bindings;
    packet.handCount = equipment_fixture::kDraws;
    packet.modelImages = frame.frame.images;
    packet.modelImageCount = frame.frame.imageCount;
    gamevk::submit::Compact named;
    named.build(packet);
    CHECK(equipment.images.base > 0); // the scene's own images come first
    CHECK_EQ(named.packet.modelImageCount, equipment_fixture::kImages);
    for (uint32_t i = 0; i < equipment_fixture::kDraws; ++i)
        for (uint32_t k = 0; k < 6; ++k)
        {
            const uint32_t was = equipment.fixture.bindings[i].images[k], is = named.packet.hands[i].images[k];
            if (was == vk_game::deferredImageUnused)
                CHECK_EQ(is, was);
            else
                CHECK_EQ(named.packet.modelImages[is].hash, frame.frame.images[was].hash);
        }
}

TEST(VkSubmit, CountsForwardAndBlendedDraws)
{
    vk_frame::ForwardDraw draws[2]{};
    draws[1].level.mode = static_cast<uint32_t>(level_forward::Kind::Water);
    vk_frame::Forward forward{};
    forward.draws = draws, forward.count = 2;
    vk_frame::TransparentDraw transparent[3]{};
    transparent[0].family = static_cast<uint32_t>(level_transparent::Family::Lightmap);
    transparent[1].family = transparent[2].family = static_cast<uint32_t>(level_transparent::Family::Glass);
    const auto item = [](vk_frame::ItemKind kind, uint32_t index) {
        return vk_frame::PassItem{0, static_cast<uint32_t>(kind), index};
    };
    const vk_frame::PassItem additive[1]{item(vk_frame::ItemKind::Particle, 0)};
    const vk_frame::PassItem sorted[2]{item(vk_frame::ItemKind::Transparent, 0), item(vk_frame::ItemKind::Particle, 1)};
    const vk_frame::PassItem distort[3]{item(vk_frame::ItemKind::Transparent, 1),
        item(vk_frame::ItemKind::Transparent, 2), item(vk_frame::ItemKind::Particle, 2)};
    vk_frame::Blended blended{};
    blended.additive.items = additive, blended.additive.count = 1;
    blended.sorted.items = sorted, blended.sorted.count = 2;
    blended.distort.items = distort, blended.distort.count = 3;
    blended.transparent = transparent, blended.transparentCount = 3;
    vk_frame::View view{};
    view.sections = vk_frame::Section::forward | vk_frame::Section::blended;
    view.forward = &forward, view.blended = &blended;
    const gamevk::submit::DrawCounts c = gamevk::submit::blendedCounts(view);
    CHECK_EQ(c.forward, 2u); // the additive particle too
    CHECK_EQ(c.water, 1u);
    CHECK_EQ(c.particles, 2u); // sorted and distortion
    CHECK_EQ(c.transparent, 1u);
    CHECK_EQ(c.glass, 2u);
    CHECK_EQ(c.distortion, 3u); // glass too
}

TEST(VkSubmit, NamesWhatIsNotDrawn)
{
    const scene::Level level;
    scene::Frame frame(level, scene::Options{});
    uint32_t view = 0, section = 0;
    CHECK(gamevk::submit::undrawn(frame.frame, view, section) == nullptr);
    frame.view.sections = vk_frame::Section::forward | vk_frame::Section::blended;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)),
        std::string("draws_without_display_not_drawn"));
    CHECK_EQ(section, 7u); // the bit index
    frame.view.sections |= vk_frame::Section::display;
    CHECK(gamevk::submit::undrawn(frame.frame, view, section) == nullptr);
    frame.view.sections = 1u << 10;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)),
        std::string("section_unknown_not_drawn"));
    CHECK_EQ(section, 10u);
    frame.view.sections = 0;
    frame.view.heightFog = 0;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)), std::string("height_fog_off_not_drawn"));
    frame.view.heightFog = 1;
    vk_frame::LevelDraw mark{};
    mark.mode = 2;
    vk_frame::Wallmarks marks{};
    marks.draws = &mark, marks.count = 1;
    frame.view.wallmarks = &marks;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)), std::string("wallmark_mode_not_drawn"));
    CHECK_EQ(section, 3u);
    mark.mode = 3;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)), std::string("wallmark_mode_not_drawn"));
    mark.mode = 0; // not undrawn: validate names it
    CHECK(gamevk::submit::undrawn(frame.frame, view, section) == nullptr);
    mark.mode = 1;
    vk_frame::LocalShadows shadows{};
    shadows.twoSided = 1;
    frame.view.local = &shadows;
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)),
        std::string("local_two_sided_not_drawn"));
    CHECK_EQ(section, 2u);
    frame.view.wallmarks = nullptr, frame.view.local = nullptr;
    frame.view.kind = static_cast<uint32_t>(vk_frame::ViewKind::Pip);
    CHECK_EQ(std::string(gamevk::submit::undrawn(frame.frame, view, section)), std::string("pip_view_not_drawn"));
}

TEST(VkSubmit, ChecksShadowedLightsAndCookies)
{
    level_lighting::Light lights[2]{};
    vk_game::DeferredPacket packet{};
    packet.lights = lights;
    packet.lightCount = 2;
    uint32_t ordinal = 0;
    CHECK(gamevk::submit::localLights(packet, nullptr, ordinal) == nullptr);
    lights[1].shadow = 1;
    CHECK_EQ(std::string(gamevk::submit::localLights(packet, nullptr, ordinal)), std::string("local_shadow_missing"));
    CHECK_EQ(ordinal, 1u);
    vk_frame::LocalVolume volumes[4]{};
    volumes[0].cookie = 7, volumes[1].cookie = vk_frame::unused, volumes[2].cookie = 8, volumes[3].cookie = 7;
    vk_frame::LocalShadows local{volumes, 4, 3072, 1536, 1024};
    CHECK(gamevk::submit::localLights(packet, &local, ordinal) == nullptr);
    volumes[3].cookie = 9;
    CHECK_EQ(std::string(gamevk::submit::localLights(packet, &local, ordinal)), std::string("local_cookie_limit"));
    CHECK_EQ(ordinal, 3u);
}

TEST(VkSubmit, ChecksStaticCutout)
{
    const scene::Level level;
    scene::Frame frame(level, scene::Options{});
    const auto count = static_cast<uint32_t>(level.bindings.size());
    uint32_t ordinal = 0;
    frame.extra[1] = {0.5f, 1, 0, 0};
    CHECK(gamevk::submit::staticExtra(frame.view, level.bindings.data(), count, ordinal) == nullptr);
    frame.extra[1].alphaRef = 1.5f;
    CHECK_EQ(std::string(gamevk::submit::staticExtra(frame.view, level.bindings.data(), count, ordinal)),
        std::string("static_extra_alpha_ref"));
    CHECK_EQ(ordinal, 1u);
}

TEST(VkSubmit, DropsUnusedModelImages)
{
    const scene::Level level;
    const scene::Frame frame(level, scene::Options{});
    CHECK(frame.packet != nullptr);
    if (!frame.packet)
        return;
    std::vector<vk_game::DeferredModelImage> images{frame.packet->modelImages[0]};
    images.insert(images.end(), frame.packet->modelImages, frame.packet->modelImages + frame.packet->modelImageCount);
    std::vector<vk_game::DeferredModelBinding> rigid(frame.packet->rigid, frame.packet->rigid + frame.packet->rigidCount);
    for (uint32_t& image : rigid[0].images)
        if (image != vk_frame::unused)
            ++image;
    vk_game::DeferredPacket source = *frame.packet;
    source.modelImages = images.data();
    source.modelImageCount = static_cast<uint32_t>(images.size());
    source.rigid = rigid.data();

    gamevk::submit::Compact compact;
    compact.build(source);
    CHECK(compact.packet.modelImageCount <= frame.packet->modelImageCount);
    for (uint32_t i = 0; i < 6; ++i)
        if (rigid[0].images[i] != vk_frame::unused)
            CHECK_EQ(compact.packet.modelImages[compact.packet.rigid[0].images[i]].hash,
                images[rigid[0].images[i]].hash);
}

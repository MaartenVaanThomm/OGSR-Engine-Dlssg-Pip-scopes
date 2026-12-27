#pragma once
// The V5 section inputs of module_frames.cpp, built here so that the CPU tests
// run vk_frame::validate over the same frames (tests/test_vk_submit.cpp).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstring>
#include <string>
#include <vector>

#include "module_frames_scene.h"
#include "passes/emissive_fixture.h"
#include "passes/equipment_fixture.h"
#include "passes/grass_distant_fixture.h"

namespace sections
{
// The frame's images and the deferred packet's must be one table: the scene's
// own model images, then the section's. base() is where the section's start.
struct Images
{
    vk_game::DeferredPacket packet{};
    std::vector<vk_game::DeferredModelImage> images;
    uint32_t base = 0;

    void attach(scene::Frame& frame, const vk_game::DeferredModelImage* added, uint32_t count)
    {
        if (!frame.packet)
            return;
        packet = *frame.packet;
        base = packet.modelImageCount;
        images.assign(packet.modelImages, packet.modelImages + base);
        images.insert(images.end(), added, added + count);
        packet.modelImages = images.data();
        packet.modelImageCount = static_cast<uint32_t>(images.size());
        frame.view.deferred = &packet;
        frame.frame.images = images.data();
        frame.frame.imageCount = packet.modelImageCount;
    }
};

inline vk_game::DeferredModelImage rgba(const char* name, const std::vector<uint8_t>& texels, uint32_t edge)
{
    const uint32_t bytes = static_cast<uint32_t>(texels.size());
    return {name, static_cast<uint32_t>(std::strlen(name)), edge, edge, 1,
        static_cast<uint32_t>(level_texture::Format::RGBA8), level_model_surface::hashBytes(texels.data(), bytes),
        texels.data(), bytes};
}

// Row-vector world * the module scene's projection.
inline void toClip(vk_frame::ModelDraw& d)
{
    std::memset(d.wvp, 0, sizeof(d.wvp));
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k)
                d.wvp[r * 4 + c] += d.world[r * 4 + k] * scene::projection[k * 4 + c];
}

struct Meadow // the distant-grass fixture: LOD quads and grass
{
    grass_distant_fixture::Scene fixture;
    std::vector<uint8_t> texels[2];
    vk_game::DeferredModelImage added[2]{};
    Images images;

    Meadow()
    {
        grass_distant_fixture::build(fixture);
        static const char* const names[2] = {"meadow_base", "meadow_hemi"};
        for (uint32_t i = 0; i < 2; ++i)
        {
            const auto mip = grass_distant_fixture::mip(i, 0);
            texels[i] = mip.texels;
            added[i] = rgba(names[i], texels[i], mip.edge);
        }
    }

    void apply(scene::Frame& frame) // with Wind
    {
        images.attach(frame, added, 2);
        for (auto& batch : fixture.batches)
            batch.image = images.base;
        for (auto& group : fixture.groups)
            group.baseImage = images.base, group.hemiImage = images.base + 1;
        frame.view.sections = vk_frame::Section::wind | vk_frame::Section::meadow;
        frame.view.wind = &fixture.wind;
        frame.view.meadow = &fixture.meadow;
        frame.frame.meshes = fixture.meshes;
        frame.frame.meshCount = 3;
    }
};

struct Equipment
{
    equipment_fixture::Scene fixture;
    vk_game::DeferredModelBinding original[equipment_fixture::kDraws]{};
    Images images;

    Equipment()
    {
        equipment_fixture::build(fixture);
        std::memcpy(original, fixture.bindings, sizeof(original));
    }

    void apply(scene::Frame& frame)
    {
        images.attach(frame, fixture.images, equipment_fixture::kImages);
        for (uint32_t i = 0; i < equipment_fixture::kDraws; ++i)
        {
            fixture.draws[i].words[14] = frame.frame.sceneGeneration;
            for (uint32_t k = 0; k < 6; ++k)
                if (original[i].images[k] != vk_game::deferredImageUnused)
                    fixture.bindings[i].images[k] = images.base + original[i].images[k];
        }
        frame.view.sections = vk_frame::Section::equipment;
        frame.view.equipment = &fixture.equipment;
    }
};

// A sun that lights the quads and casts nothing.
inline vk_frame::SunShadows openSun()
{
    vk_frame::SunShadows sun{};
    for (uint32_t c = 0; c < 3; ++c)
    {
        sun.cascades[c].transform[15] = 1.f;
        sun.volume[c][0] = sun.volume[c][5] = 1 / 50.f;
        sun.volume[c][14] = 0.8f, sun.volume[c][15] = 1.f;
        float* s = sun.shadow[c];
        s[0] = 0.025f, s[5] = -0.025f, s[10] = 0.05f, s[12] = s[13] = 0.5f, s[15] = 1.f;
    }
    sun.nearEdge = 1536, sun.farEdge = 1024;
    return sun;
}

struct Glow // the emissive fixture's quads at z = 5
{
    emissive_fixture::Scene fixture;
    std::vector<uint8_t> texels;
    vk_game::DeferredModelImage added{};
    Images images;

    Glow()
    {
        emissive_fixture::build(fixture);
        for (uint32_t i = 0; i < fixture.emissive.count; ++i)
            toClip(fixture.draws[i].model);
        const auto albedo = emissive_fixture::texture();
        texels = albedo.texels;
        added = rgba("glow", texels, albedo.edge);
    }

    void hide() // far to the right: the draws cover no pixel
    {
        for (uint32_t i = 0; i < fixture.emissive.count; ++i)
        {
            fixture.draws[i].model.world[12] += 1000.f;
            toClip(fixture.draws[i].model);
        }
    }

    void apply(scene::Frame& frame) // adds the section to what the frame has
    {
        images.attach(frame, &added, 1);
        for (uint32_t i = 0; i < fixture.emissive.count; ++i)
            fixture.draws[i].image = images.base;
        frame.view.sections |= vk_frame::Section::emissive;
        frame.view.emissive = &fixture.emissive;
        frame.frame.meshes = fixture.meshes;
        frame.frame.meshCount = 2;
    }
};

struct Wallmark // one mark on the first static quad's geometry
{
    vk_frame::LevelDraw draw{};
    vk_frame::Wallmarks marks{};

    // nearness scales the clip position towards the camera: the same pixels,
    // that much closer than the quad. Adds the section to what the frame has.
    void apply(scene::Frame& frame, uint32_t which = 0, float nearness = 1.f)
    {
        const level_view::Draw& quad = frame.draws[which];
        draw = {};
        draw.visual = quad.visual, draw.material = quad.material;
        draw.mode = 1; // alpha blend
        draw.vb = quad.vb, draw.ib = quad.ib;
        draw.stride = quad.stride, draw.baseVertex = quad.baseVertex;
        draw.vertexCount = quad.vertexCount, draw.firstIndex = quad.firstIndex;
        draw.indexCount = quad.indexCount, draw.lod = -1;
        draw.uvOffset = 24;
        draw.image = 1; // level texture: the alpha bands
        marks = {};
        marks.draws = &draw;
        marks.count = 1;
        marks.direction[2] = 1.f;
        std::memcpy(marks.viewProjection, scene::projection, sizeof(marks.viewProjection));
        for (int i = 0; i < 12; ++i)
            marks.viewProjection[i] *= nearness;
        frame.view.sections |= vk_frame::Section::wallmarks;
        frame.view.wallmarks = &marks;
    }
};
}

#pragma once
// Device-free parts of submitFrame: what the module does not draw yet, and the
// frame form the M1 modules accept. vk_frame::validate runs separately.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <bit>
#include <cstdint>
#include <vector>

#include "level_gloss.h"
#include "level_surface.h"
#include "vk_deferred_packet.h"
#include "vk_frame.h"

namespace gamevk::submit
{
inline const char* sectionToken(uint32_t bit)
{
    static constexpr const char* names[] = {"section_wind_not_drawn", "section_sun_not_drawn",
        "section_local_not_drawn", "section_wallmarks_not_drawn", "section_meadow_not_drawn",
        "section_equipment_not_drawn", "section_emissive_not_drawn", "section_forward_not_drawn",
        "section_blended_not_drawn", "section_display_not_drawn"};
    for (uint32_t i = 0; i < 10; ++i)
        if (bit == 1u << i)
            return names[i];
    return "section_unknown_not_drawn";
}

inline constexpr uint32_t drawnSections = vk_frame::Section::wind | vk_frame::Section::sun | vk_frame::Section::local |
    vk_frame::Section::wallmarks | vk_frame::Section::meadow |
    vk_frame::Section::equipment | vk_frame::Section::emissive | vk_frame::Section::forward |
    vk_frame::Section::blended | vk_frame::Section::display;

// Names the first part of a structurally readable frame that is not drawn, or
// returns null. view and section receive the Result fields.
inline const char* undrawn(const vk_frame::Frame& frame, uint32_t& view, uint32_t& section)
{
    view = section = vk_frame::unused;
    // Frames validate() rejects are left to it.
    if (frame.bytes != sizeof(vk_frame::Frame) || !frame.views || frame.viewCount > 2)
        return nullptr;
    for (uint32_t v = 0; v < frame.viewCount; ++v)
    {
        const vk_frame::View& current = frame.views[v];
        view = v;
        if (current.kind != static_cast<uint32_t>(vk_frame::ViewKind::Main))
            return "pip_view_not_drawn";
        if (const uint32_t rest = current.sections & ~drawnSections)
        {
            const uint32_t bit = rest & (~rest + 1u);
            section = static_cast<uint32_t>(std::countr_zero(bit));
            return sectionToken(bit);
        }
        // Forward and blended draws go onto the encoded scene, which only the
        // display section's route has (N7_DISPLAY_FORMAT.md).
        if (const uint32_t late = current.sections & (vk_frame::Section::forward | vk_frame::Section::blended);
            late && !(current.sections & vk_frame::Section::display))
        {
            section = static_cast<uint32_t>(std::countr_zero(late));
            return "draws_without_display_not_drawn";
        }
        // What an accepted section may now say and the passes do not draw.
        if (!current.heightFog)
            return "height_fog_off_not_drawn";
        if (const vk_frame::Wallmarks* marks = current.wallmarks; marks && marks->draws)
            for (uint32_t i = 0; i < marks->count && i < level_wallmark::kMaxDraws; ++i)
                // Modes outside 1-3 are vk_frame::validate's to refuse.
                if (marks->draws[i].mode == 2u || marks->draws[i].mode == 3u)
                {
                    section = 3;
                    return "wallmark_mode_not_drawn";
                }
        if (current.local && current.local->twoSided)
        {
            section = 2;
            return "local_two_sided_not_drawn";
        }
    }
    view = vk_frame::unused;
    if (frame.viewCount != 1)
        return "view_count_not_drawn";
    return nullptr;
}

// Draws of the forward and blended lists, for the "drawcounts" line. The
// module draws every item of an accepted frame.
struct DrawCounts
{
    uint32_t forward = 0, water = 0, particles = 0, transparent = 0, glass = 0, distortion = 0;
};

inline DrawCounts blendedCounts(const vk_frame::View& view)
{
    DrawCounts c;
    if (const vk_frame::Forward* f = view.sections & vk_frame::Section::forward ? view.forward : nullptr)
        for (uint32_t i = 0; i < f->count; ++i)
            ++(f->draws[i].level.mode == static_cast<uint32_t>(level_forward::Kind::Water) ? c.water : c.forward);
    const vk_frame::Blended* b = view.sections & vk_frame::Section::blended ? view.blended : nullptr;
    if (!b)
        return c;
    const auto list = [&](const vk_frame::PassList& items, bool distort) {
        for (uint32_t i = 0; i < items.count; ++i)
        {
            const vk_frame::PassItem& item = items.items[i];
            if (item.kind != static_cast<uint32_t>(vk_frame::ItemKind::Transparent))
                ++c.particles;
            else if (b->transparent[item.index].family == static_cast<uint32_t>(level_transparent::Family::Glass))
                ++c.glass;
            else
                ++c.transparent;
            c.distortion += distort; // every distortion entry, as R4DUMP counts
        }
    };
    // Additive particles are in R4's forward (priority 1) graph.
    c.forward += b->additive.count;
    list(b->sorted, false);
    list(b->distort, true);
    return c;
}

// Checks of a validated main view that neither validate() nor the M1
// validators make. Returns null or the token; ordinal names the draw.
inline const char* staticExtra(const vk_frame::View& view, const level_surface::Binding* bindings,
    uint32_t bindingCount, uint32_t& ordinal)
{
    for (uint32_t i = 0; i < view.staticExtraCount; ++i)
    {
        const vk_frame::StaticExtra& extra = view.staticExtra[i];
        if (!extra.cutout)
            continue;
        ordinal = i;
        if (!(extra.alphaRef >= 0.f && extra.alphaRef <= 1.f))
            return "static_extra_alpha_ref";
        const uint32_t material = view.scene->draws[i].material;
        if (material < bindingCount && bindings[material].kind == level_surface::Kind::Terrain)
            return "static_extra_terrain_cutout";
    }
    ordinal = vk_frame::unused;
    return nullptr;
}

// Null when the lights can be drawn: a shadowed light needs its map from the
// Local section (it is not drawn unshadowed), and the pass binds at most two
// spot cookies. local is View::local of a frame that passed
// vk_frame::validate, or null without the section.
inline const char* localLights(const vk_game::DeferredPacket& packet, const vk_frame::LocalShadows* local,
    uint32_t& ordinal)
{
    if (!local)
        for (uint32_t i = 0; i < packet.lightCount; ++i)
            if (packet.lights[i].shadow)
            {
                ordinal = i;
                return "local_shadow_missing";
            }
    uint32_t cookies[2]{vk_frame::unused, vk_frame::unused};
    for (uint32_t i = 0; local && i < local->count; ++i)
    {
        const uint32_t cookie = local->volumes[i].cookie;
        if (cookie == vk_frame::unused || cookie == cookies[0] || cookie == cookies[1])
            continue;
        if (cookies[1] != vk_frame::unused)
        {
            ordinal = i;
            return "local_cookie_limit";
        }
        cookies[cookies[0] == vk_frame::unused ? 0 : 1] = cookie;
    }
    ordinal = vk_frame::unused;
    return nullptr;
}

// Frame::images is shared by every section, so it can hold entries no model
// surface uses; the M1 model asset pass rejects those. packet is a copy whose
// image table holds only the used entries and whose bindings index it. Arrays
// are borrowed from the source packet.
struct Compact
{
    vk_game::DeferredPacket packet{};
    std::vector<vk_game::DeferredModelImage> images;
    std::vector<vk_game::DeferredModelBinding> rigid, skin, hands;

    // Expects a packet that passed vk_frame::validate.
    void build(const vk_game::DeferredPacket& source)
    {
        packet = source;
        images.clear();
        std::vector<uint32_t> remap(source.modelImageCount, vk_frame::unused);
        const auto copy = [&](std::vector<vk_game::DeferredModelBinding>& out,
                              const vk_game::DeferredModelBinding* data, uint32_t count) {
            out.assign(data, data + count);
            for (auto& binding : out)
                for (uint32_t& image : binding.images)
                {
                    if (image >= source.modelImageCount)
                        continue;
                    if (remap[image] == vk_frame::unused)
                    {
                        remap[image] = static_cast<uint32_t>(images.size());
                        images.push_back(source.modelImages[image]);
                    }
                    image = remap[image];
                }
            return out.data();
        };
        packet.rigid = copy(rigid, source.rigid, source.rigidCount);
        packet.skin = copy(skin, source.skin, source.skinCount);
        packet.hands = copy(hands, source.hands, source.handCount);
        // The other frames of a used .seq texture stay, so they are uploaded with the one
        // drawn now and a later frame switch uploads nothing.
        std::vector<std::string_view> used;
        for (const auto& image : images)
            used.push_back(level_model_surface::sequenceOf({image.name, image.nameBytes}));
        for (uint32_t i = 0; i < source.modelImageCount; ++i)
        {
            const auto group = level_model_surface::sequenceOf({source.modelImages[i].name, source.modelImages[i].nameBytes});
            if (remap[i] == vk_frame::unused && !group.empty() &&
                std::find(used.begin(), used.end(), group) != used.end())
                images.push_back(source.modelImages[i]);
        }
        packet.modelImages = images.data();
        packet.modelImageCount = static_cast<uint32_t>(images.size());
    }
};

// The M1 host requires every stream pointer, also when its count is zero.
inline vk_game::FlatScene completeScene(const vk_game::FlatScene& source)
{
    static const vk_game::RigidDraw noRigid{};
    static const vk_game::SkinDraw noSkin{};
    static const vk_game::TreeBatch noBatch{};
    static constexpr float noHands[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, -0.005f, 0};
    vk_game::FlatScene scene = source;
    if (!scene.batchCount && !scene.batches)
        scene.batches = &noBatch;
    if (!scene.rigidCount && !scene.rigid)
        scene.rigid = &noRigid;
    if (!scene.skinCount && !scene.skin)
        scene.skin = &noSkin;
    if (!scene.handCount && !scene.hands)
        scene.hands = &noSkin;
    if (!scene.handCount && !scene.handsProjection)
        scene.handsProjection = noHands;
    return scene;
}
}

// Harvests what CEnvironment::RenderLast draws (rain streaks and splashes, thunderbolt) for the
// native-only view; the native path returns before render_forward. Author: Claude Sonnet 5.6.
// It runs R4's own simulation step and repeats dxRainRender / dxThunderboltRender.
// -level_rain_streak_omit / -level_rain_splash_omit / -level_thunderbolt_omit: the
// omit negatives (simulation still runs, only the draws are dropped).
#pragma once
#include "../../Include/r5_diag_gate.h"

#include "../../Include/level_storm.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/Environment.h"
#include "../../xr_3da/Rain.h"
#include "../../xr_3da/thunderbolt.h"
#include "../xrRender/dxRainRender.h"
#include "../xrRender/dxThunderboltDescRender.h"
#include "../xrRender/dxLensFlareRender.h"
#include "level_flare_bridge.h" // detail::load

#include <cstring>
#include <cwchar>
#include <map>
#include <string>

#include "../../xrGame/ImmersionReplay.h"

struct level_storm_access
{
    using Image = std::shared_ptr<const level_post_pp::NoiseImage>;

    static Image load(const char* name)
    {
        static std::map<std::string, Image> cache;
        if (!name || !name[0])
            return {};
        auto found = cache.find(name);
        if (found == cache.end())
            found = cache.emplace(name, level_flare_bridge::detail::load(name)).first;
        return found->second;
    }

    struct RainCounts
    {
        std::uint32_t streaks = 0, splashes = 0;
    };

    // dxRainRender::Render: streaks, then splash particles (aged here, as R4 does).
    static RainCounts rain(level_storm::Frame& frame, bool pip, bool streakOmit, bool omit)
    {
        static level_storm::RainSetup setup;
        auto& env = g_pGamePersistent->Environment();
        CEffect_Rain* rain = env.eff_Rain;
        if (!rain)
            return {};
        if (env.async_started)
        {
            if (env.awaiter.valid())
                env.awaiter.wait();
            env.async_started = false;
        }
        else
        {
            rain->m_refPip = pip;
            rain->Calculate();
        }

        // Reference mode: one row for this view on every exit.
        struct Trace
        {
            CEffect_Rain& owner;
            const bool pip;
            CEffect_Rain::ReferenceView view{};
            const bool on{ImmersionReplay::ReferenceActive()};
            ~Trace()
            {
                if (on)
                    owner.LogReferenceView(view, pip);
            }
        } trace{*rain, pip};

        const float factor = env.CurrentEnv->rain_density;
        if (factor < EPS_L || rain->items.empty())
            return {};
        RainCounts counts;
        counts.streaks = streaks(frame, *rain, setup, streakOmit, trace.on ? &trace.view : nullptr);
        const float rain2[4] = {ps_ssfx_rain_2.x, ps_ssfx_rain_2.y, ps_ssfx_rain_2.z, ps_ssfx_rain_2.w};
        const float rain3[4] = {ps_ssfx_rain_3.x, ps_ssfx_rain_3.y, ps_ssfx_rain_3.z, ps_ssfx_rain_3.w};
        const bool splashSet = rain->particle_active && !fis_zero(ps_ssfx_rain_3.x);
        setup.after(counts.streaks != 0, rain2, splashSet, rain3);
        if (!splashSet)
            return counts;

        IRender_DetailModel* model = static_cast<dxRainRender&>(*rain->m_pRender).DM_Drop;
        const float factorVisual = factor / 2.f + .5f;
        const Fvector3& color = env.CurrentEnv->rain_color;
        const u32 packed = color_rgba_f(color.x, color.y, color.z, factorVisual);
        const float dt = pip ? 0.f : Device.fTimeDelta;
        const std::uint32_t perBatch = model->number_vertices ?
            std::min<std::uint32_t>(particles_cache, 65535u / model->number_vertices) : 0u;
        const Image texture = omit ? Image{} : load("fx\\rain_splash");

        std::uint32_t drawn = 0, batched = 0;
        level_storm::Draw draw;
        const auto flush = [&] {
            if (!batched)
                return;
            draw.indexCount = static_cast<std::uint32_t>(frame.indices.size()) - draw.firstIndex;
            frame.draws.push_back(draw);
            batched = 0;
        };
        for (CEffect_Rain::Particle* P = rain->particle_active; P && perBatch;)
        {
            CEffect_Rain::Particle* next = P->next;
            P->time -= dt;
            if (P->time < 0)
            {
                rain->p_free(P);
                P = next;
                continue;
            }
            if (RImplementation.ViewBase.testSphere_dirty(P->bounds.P, P->bounds.R) &&
                (fis_zero(ps_r2_no_details_radius) || Device.vCameraPosition.distance_to(P->bounds.P) > ps_r2_no_rain_radius))
            {
                ++drawn;
                if (trace.on)
                {
                    Fmatrix scaled, placed;
                    const float size = P->time / particles_time;
                    scaled.scale(size, size, size);
                    placed.mul_43(P->mXForm, scaled);
                    ++trace.view.splashes;
                    trace.view.splashGeom.add(placed);
                }
                if (!omit)
                {
                    if (!batched)
                    {
                        draw = {};
                        draw.kind = level_storm::Kind::Splash;
                        draw.texture = texture;
                        draw.baseVertex = static_cast<std::uint32_t>(frame.vertices.size());
                        draw.firstIndex = static_cast<std::uint32_t>(frame.indices.size());
                        std::memcpy(draw.setup, rain3, sizeof(rain3));
                    }
                    const float scale = P->time / particles_time;
                    Fmatrix mScale, mXform;
                    mScale.scale(scale, scale, scale);
                    mXform.mul_43(P->mXForm, mScale);
                    append(frame, model, mXform, packed, batched * model->number_vertices, 0.f);
                    if (++batched >= perBatch)
                        flush();
                }
            }
            P = next;
        }
        flush();
        counts.splashes = drawn;
        return counts;
    }

    static std::uint32_t streaks(level_storm::Frame& frame, const CEffect_Rain& rain,
        const level_storm::RainSetup& setup, bool omit, CEffect_Rain::ReferenceView* trace)
    {
        auto& env = g_pGamePersistent->Environment();
        const float factorVisual = env.CurrentEnv->rain_density / 2.f + .5f;
        const Fvector3& color = env.CurrentEnv->rain_color;
        const u32 packed = color_rgba_f(color.x, color.y, color.z, factorVisual);
        constexpr Fvector2 UV[2][4]{{{0, 1}, {0, 0}, {1, 1}, {1, 0}}, {{1, 0}, {1, 1}, {0, 0}, {0, 1}}};

        level_storm::Draw draw;
        draw.kind = level_storm::Kind::Streak;
        draw.texture = omit ? Image{} : load("fx\\rain_drop");
        std::memcpy(draw.setup, setup.value, sizeof(draw.setup));
        const Fvector4& hemi = env.CurrentEnv->hemi_color;
        draw.hemi[0] = hemi.x;
        draw.hemi[1] = hemi.y;
        draw.hemi[2] = hemi.z;
        draw.hemi[3] = level_storm::rainQuality(ps_ssfx_rain_1.w);
        draw.baseVertex = static_cast<std::uint32_t>(frame.vertices.size());
        draw.firstIndex = static_cast<std::uint32_t>(frame.indices.size());

        std::uint32_t quads = 0;
        for (const auto& one : rain.items)
        {
            const Fvector& head = one.P;
            Fvector trail, center, line;
            trail.mad(head, one.D, -ps_ssfx_rain_1.x * factorVisual);
            center.sub(head, trail);
            line.normalize(center);
            center.mul(.5f);
            const float radius = center.magnitude();
            center.add(trail);
            if (!RImplementation.ViewBase.testSphere_dirty(center, radius))
                continue;
            ++quads;
            if (trace)
            {
                Fvector side, view;
                view.sub(center, Device.vCameraPosition);
                view.normalize();
                side.crossproduct(view, line);
                ++trace->streaks;
                trace->streakSet.add(static_cast<u32>(&one - rain.items.data()));
                trace->streakGeom.add(trail);
                trace->streakGeom.add(head);
                trace->streakGeom.add(side);
                trace->streakGeom.add(static_cast<u32>(one.uv_set));
            }
            if (omit || draw.indexCount / 6u * 4u + 4u > 65535u)
                continue;
            Fvector side, view;
            view.sub(center, Device.vCameraPosition);
            view.normalize();
            side.crossproduct(view, line);
            const float width = ps_ssfx_rain_1.y;
            const auto base = static_cast<std::uint16_t>(draw.indexCount / 6u * 4u);
            for (int v = 0; v < 4; ++v)
            {
                Fvector P;
                P.mad(v < 2 ? trail : head, side, (v & 1) ? width : -width);
                const Fvector2& uv = UV[one.uv_set][v];
                frame.vertices.push_back({{P.x, P.y, P.z}, packed, {uv.x, uv.y}});
            }
            for (const int index : {0, 1, 2, 3, 2, 1})
                frame.indices.push_back(static_cast<std::uint16_t>(base + index));
            draw.indexCount += 6;
        }
        if (draw.indexCount)
            frame.draws.push_back(std::move(draw));
        return quads;
    }

    // Returns false when no bolt is working.
    static bool thunderbolt(level_storm::Frame& frame, bool omit)
    {
        CEffect_Thunderbolt* owner = g_pGamePersistent->Environment().eff_Thunderbolt;
        if (!owner || owner->state != CEffect_Thunderbolt::stWorking || !owner->current)
            return false;

        const float phase = owner->lightning_phase;
        float dv = phase * 0.5f;
        dv = (phase > 0.5f) ? ::Random.randI(2) * 0.5f : dv;
        if (omit)
            return true;

        const auto& render = static_cast<dxThunderboltDescRender&>(*owner->current->m_pRender);
        IRender_DetailModel* model = render.l_model;
        level_storm::Draw draw;
        draw.kind = level_storm::Kind::Additive;
        {
            const char* name = nullptr;
            const ref_shader& shader = model->shader;
            if (shader && shader->E[0] && !shader->E[0]->passes.empty())
            {
                const auto& textures = shader->E[0]->passes[0]->T;
                if (textures && !textures->empty())
                    name = textures->front().second->GetName();
            }
            draw.texture = load(name);
        }
        draw.baseVertex = static_cast<std::uint32_t>(frame.vertices.size());
        draw.firstIndex = static_cast<std::uint32_t>(frame.indices.size());
        append(frame, model, owner->current_xform, 0xffffffff, 0, dv);
        draw.indexCount = static_cast<std::uint32_t>(frame.indices.size()) - draw.firstIndex;
        frame.draws.push_back(draw);

        // Both gradients take the top gradient's opacity, as R4 does.
        const u32 grey = level_storm::grey(owner->current->m_GradientTop->fOpacity, phase);
        const auto gradient = [&](const SThunderboltDesc::SFlare& flare, const Fvector& center) {
            if (!flare.texture.size())
                return; // R4 makes no shader for it
            level_storm::Draw quad;
            // effects\flare and effects\sun (SoC's gradients) clip near the camera.
            const char* shader = flare.shader.c_str();
            quad.kind = strstr(shader, "flare") || strstr(shader, "sun") ? level_storm::Kind::Flare
                                                                        : level_storm::Kind::Additive;
            quad.texture = load(flare.texture.c_str());
            Fvector x, y;
            x.mul(Device.vCameraRight, flare.fRadius.x * owner->lightning_size);
            y.mul(Device.vCameraTop, -flare.fRadius.y * owner->lightning_size);
            level_storm::appendQuad(frame, quad, &center.x, &x.x, &y.x, grey);
        };
        gradient(*owner->current->m_GradientTop, owner->current_xform.c);
        gradient(*owner->current->m_GradientCenter, owner->lightning_center);
        return true;
    }

private:
    static void append(level_storm::Frame& frame, IRender_DetailModel* model, Fmatrix& xform,
        u32 color, u32 indexOffset, float dv)
    {
        static_assert(sizeof(IRender_DetailModel::fvfVertexOut) == sizeof(level_storm::Vertex));
        const size_t vertex = frame.vertices.size();
        const size_t index = frame.indices.size();
        frame.vertices.resize(vertex + model->number_vertices);
        // transfer() writes indices in pairs, plus the odd last one.
        frame.indices.resize(index + model->number_indices);
        model->transfer(xform, reinterpret_cast<IRender_DetailModel::fvfVertexOut*>(frame.vertices.data() + vertex),
            color, frame.indices.data() + index, indexOffset, 0.f, dv);
    }
};

namespace level_storm_bridge
{
// Set by level_wet_bridge::harvest for the view being built; consumed by capture().
inline std::shared_ptr<const level_storm::Wet> pendingWet;
inline std::shared_ptr<const level_storm::Puddles> pendingPuddles;

// Empty when R4 would draw neither. One LEVELSTORM row per view while raining or striking.
inline std::shared_ptr<const level_storm::Frame> capture(u32 dev, u32 play, bool pip)
{
    static const bool streakOmit = r5_diag_gate::has("-level_rain_streak_omit");
    static const bool splashOmit = r5_diag_gate::has("-level_rain_splash_omit");
    static const bool boltOmit = r5_diag_gate::has("-level_thunderbolt_omit");
    auto frame = std::make_shared<level_storm::Frame>();
    const auto rain = level_storm_access::rain(*frame, pip, streakOmit, splashOmit);
    const bool bolt = level_storm_access::thunderbolt(*frame, boltOmit);
    if ((rain.streaks || rain.splashes || bolt) && r5_diag_gate::frameLog())
        Msg("LEVELSTORM %u %u %s streaks=%u splashes=%u bolt=%u draws=%u streak_omit=%u splash_omit=%u bolt_omit=%u",
            dev, play, pip ? "pip" : "main", rain.streaks, rain.splashes, bolt ? 1u : 0u,
            static_cast<u32>(frame->draws.size()), streakOmit ? 1u : 0u, splashOmit ? 1u : 0u, boltOmit ? 1u : 0u);
    // R4 keeps running without a texture (it binds ed_not_existing_texture), so a
    // missing one must not fail the frame: that draw is skipped and named.
    static std::uint32_t skippedKinds = 0;
    std::erase_if(frame->draws, [&](const level_storm::Draw& draw) {
        if (draw.texture)
            return false;
        const std::uint32_t kind = static_cast<std::uint32_t>(draw.kind);
        if (!(skippedKinds & (1u << kind)))
        {
            skippedKinds |= 1u << kind;
            constexpr const char* names[] = {"rain_splashes", "thunderbolt_additive", "thunderbolt_gradient", "rain_streaks"};
            Msg("R5OMIT %u storm not_drawn=%s reason=texture_missing", dev, names[kind]);
        }
        return true;
    });
    if (const std::size_t trimmed = level_storm::trim(*frame))
    {
        static bool reported = false;
        if (!std::exchange(reported, true))
            Msg("R5OMIT %u storm trimmed_draws=%u reason=draw_limit", dev, static_cast<u32>(trimmed));
    }
    frame->wet = std::move(pendingWet);
    pendingWet.reset();
    frame->puddles = std::move(pendingPuddles);
    pendingPuddles.reset();
    if (frame->draws.empty() && !frame->wet && !frame->puddles)
        return {};
    return frame;
}
} // namespace level_storm_bridge

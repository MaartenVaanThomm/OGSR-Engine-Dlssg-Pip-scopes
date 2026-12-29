#pragma once
#include "../../Include/r5_diag_gate.h"

// N7 M1 deferred GPU integration (Worker G) by Muse Spark 1.3 (T3 Code harness).
// N7 M1 deferred animated models (Worker L) by Muse Spark (Meta, T3 Code).
// N7 M2 sun shadow integration (Worker L) by Muse Spark 1.3 (T3 Code harness).
// N7 M2 dynamic shadow models (Worker L) by Muse Spark 1.3 (T3 Code harness).
// N7 M4 native wallmarks (Worker A) by mai-code-2 (GitHub Copilot, T3 Code).
// N7 M4 native equipment (Worker A) by mai-code-2 (GitHub Copilot, T3 Code).
// N7 M4 deferred FX capture (Worker A) by mai-code-2 (GitHub Copilot, T3 Code).
// N7 M4 live particle integration by DeepSeek V4.1 Flash (OpenCode, T3 Code).
// N7 M4 distortion mask capture and combine by DeepSeek V4.1 Flash (OpenCode, T3 Code).
// N7 M4 native Vertex forward pass by DeepSeek V4.1 Flash (OpenCode Go).
// N7 M4 native Water forward integration by DeepSeek V4.1 Flash (OpenCode Go).
// N7 M4 emissive integration by Muse Spark 1.3 (T3 Code harness).
// N7 M4 transparent live/deferred wiring by Muse Spark 1.3 (T3 Code harness).
// N7 M4 native meadow integration (Worker L) by Muse Spark 1.3 (T3 Code harness).
// N7 local-light receiver integration (Worker L) by Muse Spark 1.3 (T3 Code harness).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include "r5_native_cull.h"
#include "r5_native_world_ui.h"
#include "r5_native_dynamic_wallmark.h"
#include "../../Include/pip_dlssg_math.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <functional>
#include <vector>

#include "../../Include/level_atmosphere.h"
#include "../../Include/level_emissive.h"
#include "../../Include/level_equipment.h"
#include "../../Include/level_foliage.h"
#include "../../Include/level_lighting.h"
#include "../../Include/level_model_surface.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_transparent.h"
#include "../../Include/level_peaks.h"
#include "../../Include/level_exposure.h"
#include "../../Include/level_exposure_shader.h"
#include "../../Include/level_frame.h"
#include "../../Include/level_grade.h"
#include "../../Include/level_grade_shader.h"
#include "../../Include/level_lens.h"
#include "../../Include/level_lens_shader.h"
#include "../../Include/level_pip.h"
#include "../../Include/level_pip_shader.h"
#include "../../Include/level_post.h"
#include "../../Include/level_post_shader.h"
#include "../../Include/level_targets.h"
#include "../../Include/level_temporal.h"
#include "../../Include/level_temporal_shader.h"
#include "../../Include/level_velocity_shader.h"
#include "../../Include/level_view.h"
#include "../../Include/r5_audit.h"
// N6 M3 hands (A): B-owned level_hands.h, landed with the View.hands
// fields per the frozen n6-m3.txt interface.
#include "../../Include/level_hands.h"
#include "level_diagnostic_shader.h"
#include "r5_level_draw.h"
#include "r5_sdr_output.h"
#include "r5_native_arena.h"
#include "r5_native_deferred.h"
#include "r5_native_reticle.h"
#include "r5_native_thermal.h"
#include "r5_native_scope_depth.h"
#include "r5_native_post_blur.h"
#include "r5_native_post_shafts.h"
#include "r5_native_post_manowar.h"
#include "r5_native_sun_volume.h"
#include "r5_native_post_bloom.h"
#include "r5_native_post_dof.h"
#include "r5_native_post_pp.h"
#include "r5_native_flare.h"
#include "r5_native_distortion.h"
#include "r5_native_emissive.h"
#include "r5_native_emissive_target.h"
#include "r5_native_forward.h"
#include "r5_native_fx_capture.h"
#include "r5_native_frames.h"
#include "r5_native_level.h"
#include "r5_native_light_targets.h"
#include "r5_native_local_targets.h"
#include "r5_native_shadow_pass.h"
#include "r5_native_shadow_targets.h"
#include "r5_native_meadow.h"
#include "r5_native_wind_motion.h"
#include "r5_native_models.h"
#include "r5_native_particles.h"
#include "r5_native_pipeline.h"
#include "r5_native_rigid.h"
#include "r5_native_skin.h"
#include "r5_native_surface.h"
#include "r5_native_transparent.h"
#include "r5_native_transparent_cache.h"
#include "r5_native_wallmark.h"
#include "r5_native_water_pipeline.h"
#include "r5_native_weather.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class LevelLive
{
public:
    static constexpr UINT kMaxViewDimension = 16384;
    static constexpr UINT64 kMaxViewPixels = 33554432;
    static constexpr UINT64 kMaxReadbackBytes = 256ull * 1024ull * 1024ull;
    static constexpr UINT64 kMaxTreeReceiptBytes = 4ull * 1024ull * 1024ull;
    static constexpr std::size_t kMaxViewsPerFrame = 2;
    static constexpr std::size_t kMaxDrawsPerView = level_peaks::kMaxStaticViewDraws;

    LevelLive() = default;
    LevelLive(const LevelLive&) = delete;
    LevelLive& operator=(const LevelLive&) = delete;

    // Only for a main view still queued for this frame, so an accepted stream is
    // always drawn by that frame's copyToOutput. Whatever is lost goes through
    // level_world_ui::drop; a refusal never ends the game.
    HRESULT enqueueWorldUi(level_world_ui::Stream&& stream)
    {
        const std::uint32_t frame = stream.frame;
        const std::size_t count = stream.vertices.size();
        const auto refuse = [&](const char* reason, std::size_t badIndex = 0, float badValue = 0.0f) {
            level_world_ui::drop(reason, frame, count, badIndex, badValue);
            return R5_UNEXPECTED;
        };
        if (FAILED(brokenHr_))
            return refuse("device_broken");
        if (recording_)
            return refuse("recording");
        if (!gradePresentEnabled())
            return refuse("no_grade_present");
        level_world_ui::Report report = level_world_ui::repair(stream);
        if (report.nonFinite)
            level_world_ui::drop("non_finite_position", frame, report.nonFinite, report.badVertex, report.badValue);
        if (report.overCap)
            level_world_ui::drop("over_vertex_cap", frame, report.overCap);
        if (report.incomplete)
            level_world_ui::drop("incomplete_triangle", frame, report.incomplete);
        if (!stream.texture)
            return refuse("no_texture");
        if (stream.vertices.empty())
            return R5_UNEXPECTED; // every vertex is counted above
        if (const char* const problem = level_world_ui::inspect(stream, report))
            return refuse(problem, report.badVertex, report.badValue);
        for (const level_view::View& view : pending_)
        {
            if (view.pip || view.frame != frame)
                continue;
            if (worldUi_ && worldUi_->frame == frame)
            {
                if (worldUi_->vertices.size() + stream.vertices.size() > level_world_ui::kMaxVertices)
                    return refuse("over_vertex_cap");
                if (!level_world_ui::join(*worldUi_, stream))
                    return refuse("second_batch_other_view");
            }
            else
            {
                dropQueuedWorldUi("stale_frame");
                worldUi_.emplace(std::move(stream));
            }
            return S_OK;
        }
        return refuse("no_view_for_frame");
    }

    void dropQueuedWorldUi(const char* reason)
    {
        if (worldUi_)
            level_world_ui::drop(reason, worldUi_->frame, worldUi_->vertices.size());
        worldUi_.reset();
    }

    // Arrives before its view; drawn by the view of the same frame.
    HRESULT enqueueDynamicWallmarks(level_dynamic_wallmark::Stream&& stream)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || !level_dynamic_wallmark::validate(stream))
            return R5_UNEXPECTED;
        const bool pip = stream.pip;
        dynamicWallmarks_[pip ? 1 : 0].emplace(std::move(stream));
        return S_OK;
    }

    HRESULT enqueue(const level_view::View& view)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        // Incompatible modes reject early: legacy mode bypasses the
        // grade pass, so a grade-present run under it could never
        // produce the grade scratch copyToOutput expects.
        if (legacyN7Mode() && gradePresentEnabled())
            return reject("legacy_grade_incompatible");
        if (recording_ || pending_.size() >= kMaxViewsPerFrame)
            return reject("enqueue_state");
        rejectGuard_ = "";
        rejectOrdinal_ = -1;

        if (view.pipWind && (!view.pip || !view.deferred || !view.foliage || legacyN7Mode()))
            return reject("pip_wind_view");
        if ((view.mainWind || view.mainTreeAlphaRef) &&
            (view.pip || !view.deferred || !view.foliage ||
                !gradePresentEnabled() || legacyN7Mode()))
            return reject("main_foliage_parity_view");

        HRESULT hr = S_OK;
        try
        {
            hr = validateView(view);
        }
        catch (...)
        {
            hr = E_OUTOFMEMORY;
        }
        if (FAILED(hr))
            return reject("validate_view");
        if (!level_rigid::validate(view.rigid))
            return reject("rigid_validate");
        if (!level_skin::validate(view.skin))
            return reject("skin_validate");
        // N6 M3: full hands check (reuses level_skin validation plus the
        // arm-slot, generation and projection rules). Rejects armed PiP;
        // PiP views stay hands-inactive.
        if (!level_hands::validate(view))
            return reject("hands_validate");
        if (!equipmentGate(view))
        {
            return reject("equipment_gate");
        }
        if (!level_lighting::validate(view.lighting))
            return reject("lighting_validate");
        if (!receiverGate(view))
            return reject("receiver_gate");
        if (!level_wallmark::validate(view.wallmarks,
                level_catalog::instance(), level_texture::instance()) ||
            !wallmarkGate(view))
        {
            return reject("wallmark_gate");
        }
        if (!particleGate(view))
            return reject("particle_gate");
        if (!forwardGate(view))
            return reject("forward_gate");
        if (!level_emissive::validate(view.emissive,
                view.viewProjection, false))
        {
            int ordinal = -1;
            for (std::size_t i = 0; i < view.emissive.draws.size(); ++i)
            {
                if (!level_shadow_model::validateDraw(
                        view.emissive.draws[i].geometry,
                        view.viewProjection, false))
                {
                    ordinal = static_cast<int>(i);
                    break;
                }
            }
            return reject("emissive_validate", ordinal);
        }
        if (!view.emissive.active)
        {
            if (view.forward.active)
                return reject("emissive_inactive_forward");
        }
        else if (!view.deferred || !view.forward.active ||
            view.emissive.generation != view.forward.generation)
        {
            return reject("emissive_generation");
        }
        if (!transparentGate(view))
            return reject("transparent_gate");
        if (!meadowGate(view))
            return reject("meadow_gate");
        if (!localGate(view))
            return reject("local_gate");
        // N7 M1 deferred direct BRDF (A): every view carries a Direct
        // packet validated even when inactive, and the deferred flag must
        // agree with the packet's active flag. Legacy views keep an
        // inactive zero packet.
        if (!level_lighting::validateDirect(view.direct))
            return reject("direct_validate");
        if (view.deferred != view.direct.active)
            return reject("deferred_direct_mismatch");
        // N7 M1 deferred (G): lit views with a valid active lighting
        // stream; rigid and skin active on both views; hands active
        // exactly on the main view; and one shared generation across
        // lighting, rigid and skin (level_hands validation already ties
        // active hands to the skin generation). Unarmed views keep the
        // old path.
        if (view.deferred)
        {
            if (!view.lit || !view.lighting.active)
                return reject("deferred_lit");
            if (view.lighting.generation != view.rigid.generation ||
                view.lighting.generation != view.skin.generation)
                return reject("deferred_generation");
            if (!view.rigid.active || !view.skin.active)
                return reject("deferred_streams");
            if (view.hands.active == view.pip)
                return reject("deferred_hands");
            // Sourced G-buffer material: exactly one float per static/tree
            // draw indexed by draw.ordinal, each finite in [0, 4/3].
            if (view.staticMaterial.size() != view.draws.size())
                return reject("static_material_size");
            for (std::size_t mi = 0; mi < view.staticMaterial.size(); ++mi)
            {
                const float materialValue = view.staticMaterial[mi];
                if (!std::isfinite(materialValue) || materialValue < 0.0f ||
                    materialValue > 4.0f / 3.0f)
                {
                    return reject("static_material_value",
                        static_cast<int>(mi));
                }
            }
            // Sourced gloss: exactly one level_gloss::Binding per draw
            // indexed by draw.ordinal, each passing validateParallax
            // (gloss stages plus the foliageNormal surface contract plus
            // the static-detail image and scale contract, plus the static
            // parallax class, height image and Classic/Steep words)
            // against the live catalog count; bind validates again per
            // draw at bind time.
            if (view.staticGloss.size() != view.draws.size())
                return reject("static_gloss_size");
            {
                const std::size_t glossImageCount =
                    level_texture::instance().names.size();
                for (std::size_t gi = 0; gi < view.staticGloss.size(); ++gi)
                {
                    if (!level_gloss::validateParallax(
                            view.staticGloss[gi], glossImageCount))
                        return reject("static_gloss_value",
                            static_cast<int>(gi));
                }
            }
            // N7 M1 native weather (L): the packet rides only on deferred
            // views and shares the lighting generation when active.
            // Sampled views rehash image bytes.
            if (view.weather.active != view.deferred)
                return reject("weather_active");
            if (view.weather.active &&
                view.weather.generation != view.lighting.generation)
                return reject("weather_generation");
            if (!level_weather::validate(view.weather, !view.directory.empty()))
                return reject("weather_validate");
            // N7 M1 deferred animated models (L): exactly one binding per
            // animated draw, validated against the real row count without
            // rehash (hands bindings require hands=true, the rest false).
            if (view.modelSurface.rigid.size() != view.rigid.draws.size() ||
                view.modelSurface.skin.size() != view.skin.draws.size() ||
                view.modelSurface.hands.size() != view.hands.draws.size())
            {
                return reject("model_surface_size");
            }
            for (std::size_t i = 0; i < view.modelSurface.rigid.size(); ++i)
            {
                if (!level_model_surface::validateBinding(
                        view.modelSurface.rigid[i], false,
                        view.rigid.draws[i].vb.size(), false))
                {
                    return reject("model_surface_rigid",
                        static_cast<int>(i));
                }
            }
            for (std::size_t i = 0; i < view.modelSurface.skin.size(); ++i)
            {
                if (view.skin.draws[i].geometry == nullptr ||
                    !level_model_surface::validateBinding(
                        view.modelSurface.skin[i], false,
                        view.skin.draws[i].geometry->vb.size(), false))
                {
                    return reject("model_surface_skin",
                        static_cast<int>(i));
                }
            }
            for (std::size_t i = 0; i < view.modelSurface.hands.size(); ++i)
            {
                if (view.hands.draws[i].geometry == nullptr ||
                    !level_model_surface::validateBinding(
                        view.modelSurface.hands[i], true,
                        view.hands.draws[i].geometry->vb.size(), false))
                {
                    return reject("model_surface_hands",
                        static_cast<int>(i));
                }
            }
        }
        else if (!view.staticMaterial.empty() || !view.staticGloss.empty() ||
            !view.modelSurface.rigid.empty() || !view.modelSurface.skin.empty() ||
            !view.modelSurface.hands.empty())
        {
            // Non-deferred views carry no animated surface bindings.
            return reject("nondeferred_surface");
        }
        // N7 M2 sun shadows (L): every view validates its caster stream
        // against the live catalog; disabled streams stay empty with
        // generation 0 and allocate/record nothing. Active needs deferred
        // lit playback with the lighting generation and shares the sun.
        // Published streams were fully rehashed at publication, so enqueue
        // takes the published O(1) model path over the same words.
        {
            const std::uint32_t imageCount = static_cast<std::uint32_t>(
                level_texture::instance().names.size());
            const level_peaks::ViewScope peakView(view.pip);
            if (!level_shadow::validatePublished(view.shadows,
                    level_catalog::instance(), imageCount))
            {
                return reject("shadow_validate");
            }
            if (view.shadows.active && !shadowGate(view))
                return reject("shadow_gate");
        }
        if (!pending_.empty())
        {
            const level_view::View& first = pending_.front();
            if (first.frame != view.frame || first.play != view.play ||
                first.pip == view.pip || !first.pip || view.pip ||
                first.deferred != view.deferred)
            {
                return reject("pair_mismatch");
            }
            // N7 M1 deferred animated models (L): one staging begin per
            // display frame, so PiP and main share the lighting generation.
            if (first.deferred &&
                first.lighting.generation != view.lighting.generation)
            {
                return reject("pair_generation");
            }
            // N7 M2 sun shadows (L): PiP and main never mix active flags
            // or generations inside one frame.
            if (first.shadows.active != view.shadows.active)
                return reject("pair_shadow_active");
            if (first.shadows.active && view.shadows.active &&
                first.shadows.generation != view.shadows.generation)
            {
                return reject("pair_shadow_generation");
            }
            // N7 M4 wallmarks (A): the producer may enable the stream only
            // for a complete main/PiP pair and both views use one generation.
            if (first.wallmarks.active != view.wallmarks.active)
                return reject("pair_wallmark_active");
            if (view.wallmarks.active &&
                first.wallmarks.generation != view.wallmarks.generation)
            {
                return reject("pair_wallmark_generation");
            }
            // N7 M4 meadow (L): the producer enables the stream only for
            // a complete main/PiP pair and both views use one generation.
            // Disabled views carry no further constraint.
            if (first.meadow.active != view.meadow.active)
                return reject("pair_meadow_active");
            if (view.meadow.active &&
                first.meadow.generation != view.meadow.generation)
            {
                return reject("pair_meadow_generation");
            }
            // N7 local (L): the producer enables the stream only for a
            // complete main/PiP pair and both views use one generation.
            if (first.local.active != view.local.active)
                return reject("pair_local_active");
            if (view.local.active &&
                first.local.generation != view.local.generation)
            {
                return reject("pair_local_generation");
            }
        }
        try
        {
            pending_.push_back(view);
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        return S_OK;
    }

    const char* rejectGuard() const { return rejectGuard_; }
    int rejectOrdinal() const { return rejectOrdinal_; }
    HRESULT brokenHr() const { return brokenHr_; }

    bool hasMain() const
    {
        return SUCCEEDED(brokenHr_) && !recording_ &&
            pending_.size() != 0 && !pending_.back().pip;
    }

    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, unsigned slot, UINT64 completedFence, DXGI_FORMAT outputFormat)
    {
        r5_timing::Span span("live_record", nullptr, r5_timing::Kind::Phase);
        if (FAILED(brokenHr_))
            return brokenHr_;
        device_ = device; // N8 M1 1I: copyToOutput receives no device
        if (recording_ || !hasMain() || slot >= kNativeFrameSlots ||
            device == nullptr || list == nullptr || arena == nullptr)
        {
            return poison(R5_UNEXPECTED);
        }
        if (pending_.size() > kMaxViewsPerFrame)
            return poison(R5_UNEXPECTED);
        if (!isSdrOutputFormat(outputFormat) ||
            (outputFormat == DXGI_FORMAT_B8G8R8A8_UNORM &&
                (!gradePresentEnabled() || legacyN7Mode())) ||
            (outputFormat_ != DXGI_FORMAT_UNKNOWN && outputFormat_ != outputFormat))
        {
            return poison(E_INVALIDARG);
        }
        // The chain's format is fixed for this device, including across resize.
        outputFormat_ = outputFormat;
        // N8 M1 fix F2: fold every exposure reduction whose fence has
        // retired, in frame order, before any slot is reused below.
        foldExposure(completedFence);
        // N8 M1 1B: retire history slots whose fence has completed before
        // any slot is cleared or rebound below. A slot still in flight is
        // never freed here, so it cannot be overwritten early.
        historyPool_.retireCompleted(completedFence);
        for (uint32_t v = 0; v < level_targets::kViews; ++v)
            for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
            {
                HistoryTarget& h = history_[v][i];
                if (h.inFlight && h.fence <= completedFence)
                {
                    h.inFlight = false;
                    h.fence = 0;
                }
            }
        if (samplerCheck_)
            refreshSamplerPasses();
        active_.swap(pending_);
        recording_ = true;
        const HRESULT hr = recordFrame(device, list, arena, slot);
        if (FAILED(hr))
            return poison(hr);
        recordingSlot_ = slot;
        return S_OK;
    }

    HRESULT copyToOutput(ID3D12GraphicsCommandList* list, ID3D12Resource* output)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!recording_ || list == nullptr || output == nullptr)
            return poison(R5_UNEXPECTED);

        const level_view::View* mainView = findView(false);
        if (mainView == nullptr)
            return poison(R5_UNEXPECTED);
        Slot& slot = slots_[recordingSlot_];
        Target& main = slot.targets[0];
        const D3D12_RESOURCE_DESC desc = output->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            desc.Width != mainView->width || desc.Height != mainView->height ||
            desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
            desc.Format != outputFormat_ ||
            desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0)
        {
            return poison(E_INVALIDARG);
        }

        const bool graded = gradePresentEnabled();
        ID3D12Resource* const source = graded ? main.gradeScratch.Get() : main.color.Get();
        if (!source || source->GetDesc().Format != desc.Format ||
            (!mainView->directory.empty() && main.outputFootprint.Format != desc.Format))
        {
            return poison(R5_UNEXPECTED);
        }

        if (worldUi_)
        {
            // R4 draws tracers on the finished image, before the HUD.
            const HRESULT worldHr = recordWorldUi(list, main, *mainView, source,
                worldUiPass_, recordingSlot_, "final");
            if (FAILED(worldHr))
                return poison(worldHr);
        }

        D3D12_RESOURCE_BARRIER enterCopyDest = transition(output,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &enterCopyDest);
        if (graded)
        {
            // The final SDR scratch contains the graded scene after any live phase_pp.
            D3D12_RESOURCE_BARRIER toSrc = transition(source,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toSrc);
            copyTexture(list, output, source);
            D3D12_RESOURCE_BARRIER toRt = transition(source,
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &toRt);
        }
        else
        {
            copyTexture(list, output, source);
        }
        if (!mainView->directory.empty())
        {
            if (!slot.outputReadback || main.outputBytes == 0)
                return poison(R5_UNEXPECTED);
            D3D12_RESOURCE_BARRIER toCopySource = transition(output,
                D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toCopySource);
            copyToReadback(list, slot.outputReadback.Get(), main.outputFootprint, output);
            D3D12_RESOURCE_BARRIER returnCopyDest = transition(output,
                D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            list->ResourceBarrier(1, &returnCopyDest);
        }
        D3D12_RESOURCE_BARRIER toRenderTarget = transition(output,
            D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &toRenderTarget);

        HRESULT hr = S_OK;
        if (!mainView->directory.empty())
            hr = copyAttachments(list, main);
        if (SUCCEEDED(hr) && active_.size() == 2)
        {
            const level_view::View* pipView = findView(true);
            if (pipView == nullptr)
                return poison(R5_UNEXPECTED);
            if (!pipView->directory.empty())
                hr = copyAttachments(list, slot.targets[1]);
        }
        if (FAILED(hr))
            return poison(hr);
        restoreAttachments(list);
#if defined(OGSR_PRIVATE_FAULT)
        hr = copyPoisonedHistory(list);
        if (FAILED(hr))
            return poison(hr);
#endif
        return S_OK;
    }

    bool hasSampledGradeOutput(std::uint32_t deviceFrame) const
    {
        if (!recording_ || !gradePresentEnabled())
            return false;
        const level_view::View* mainView = findView(false);
        return mainView && mainView->frame == deviceFrame &&
            !mainView->directory.empty();
    }

    // Called after the last back-buffer write. The live sample's existing
    // fence wait and archive transaction cover this additional plane.
    HRESULT recordUiPresentSample(ID3D12GraphicsCommandList* list,
        ID3D12Resource* output, bool early)
    {
        if (!recording_ || recordingSlot_ >= kNativeFrameSlots || !list || !output)
            return poison(R5_UNEXPECTED);
        Target& main = slots_[recordingSlot_].targets[0];
        if (output->GetDesc().Format != main.outputFootprint.Format)
            return poison(R5_UNEXPECTED);
        HRESULT hr = ensureReadback(device_, main.outputFootprint, main.uiPresentReadback);
        if (FAILED(hr))
            return poison(hr);

        const auto toSource = transition(output,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &toSource);
        copyToReadback(list, main.uiPresentReadback.resource.Get(),
            main.uiPresentReadback.footprint, output);
        const auto toTarget = transition(output,
            D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &toTarget);
        main.uiPresentSuffix = early ? L".ui-early.present.raw" : L".ui-normal.present.raw";
        return S_OK;
    }

    HRESULT commit()
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!recording_ || recordingSlot_ >= kNativeFrameSlots)
            return poison(R5_UNEXPECTED);
        auto& noise = slots_[recordingSlot_].targets[0].postPpNoise;
        if (noise.uploadRecorded)
            noise.ready = true;
        if (slots_[recordingSlot_].targets[0].flareImage.uploadRecorded)
            slots_[recordingSlot_].targets[0].flareImage.ready = true;
        if (slots_[recordingSlot_].targets[0].lensNoise.uploadRecorded)
            slots_[recordingSlot_].targets[0].lensNoise.ready = true;
        for (Target& target : slots_[recordingSlot_].targets)
            if (target.sunImage.uploadRecorded)
                target.sunImage.ready = true;
        if (slots_[recordingSlot_].targets[0].worldUiImage.uploadRecorded)
            slots_[recordingSlot_].targets[0].worldUiImage.ready = true;
        for (auto& image : dynamicImages_)
            if (image.second.uploadRecorded)
                image.second.ready = true;
        recording_ = false;
        return S_OK;
    }

    // N8 M1 1B: record the history write against the fence that was just
    // signalled for this submission. Called immediately after Signal (not
    // from commit, which never sees the fence value), so a later commit
    // failure cannot leave a GPU-referenced slot looking free. Contents
    // stay invalid in this increment; 1E marks them valid when it writes
    // real history.
    // N8 M1 1D: latest recorded exposure scale per view (exactly 1 until
    // the first sampled main view folds into the history).
    float exposureScale(level_frame::ViewId view) const
    {
        return exposureScale_[static_cast<std::size_t>(view)];
    }

    // N8 M1 1H: the post chain log of the last recorded frame, in the
    // contract's run:/skip: shape (empty before the first frame).
    const std::string& postChainLog() const { return postLog_; }
    // The last record step entered; names the failure when recordFrame fails.
    const char* failedCall() const { return failedCall_; }
    // The last recorded main view used a measured exposure of its generation.
    bool exposureApplied() const { return exposureApplied_; }
    // Rendering is unchanged; only the thumbnail gate waits for a newer fold.
    void noteDeviceReset() { resetPending_ = true; }

    // Lead 480: creates every grade and reticle pipeline on an object the renderer never draws with,
    // so the driver has them compiled before the first aim or the first settings change asks for one.
    HRESULT preparePipelines(ID3D12Device* device, DXGI_FORMAT outputFormat, unsigned& created)
    {
        created = 0;
        if (!gradePresentEnabled() || legacyN7Mode())
            return S_FALSE;
        outputFormat_ = outputFormat;
        preparing_ = true;
        for (unsigned i = 0; i < 32; ++i)
        {
            const HRESULT hr = ensureGrade(device, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0, (i & 8) != 0, (i & 16) != 0);
            if (FAILED(hr))
                return hr;
            ++created;
        }
        // ss_manowar (lead 560): its passes, bloom map and grade variants, whatever the mode is now.
        if (const HRESULT hr = sunVolume_.ensure(device); FAILED(hr))
            return hr;
        if (const HRESULT hr = manowar_.ensurePipeline(device); FAILED(hr))
            return hr;
        if (const HRESULT hr = PostBloom<kNativeFrameSlots>::prepareManowar(device); FAILED(hr))
            return hr;
        for (unsigned i = 0; i < 16; ++i)
        {
            const HRESULT hr = ensureGrade(device, (i & 1) != 0, (i & 2) != 0, true, (i & 4) != 0, (i & 8) != 0, true);
            if (FAILED(hr))
                return hr;
            ++created;
        }
        // Else first asked for when r2_volumetric_lights is switched on.
        HRESULT conesHr = ConePass().ensure(device);
        if (SUCCEEDED(conesHr))
            conesHr = VolumetricCombine().ensure(device);
        if (FAILED(conesHr))
            return conesHr;
        created += 2;
        return reticle_.preparePipelines(device, colorFormat(), created);
    }

    HRESULT prepareReticleShader(ID3D12Device* device, const char* name, const void* code, std::size_t bytes)
    {
        return reticle_.prepareR4Shader(device, name, code, bytes);
    }

    // N8 M1 1B: fence value the caller must wait for before record() may
    // reuse a pending view's history write slot, or 0 when that slot has
    // already retired. Mirrors the NativeFrames::begin wait pattern.
    UINT64 pendingHistoryBusyFence(UINT64 completedFence) const
    {
        UINT64 busy = 0;
        for (const level_view::View& view : pending_)
        {
            const level_frame::Record& rec = view.frameRecord;
            if (rec.historySlot >= level_targets::kSlotsPerView)
                continue;
            const HistoryTarget& h = history_[static_cast<std::size_t>(rec.viewId)]
                [rec.historySlot];
            if (h.inFlight && h.fence > completedFence && h.fence > busy)
                busy = h.fence;
        }
        return busy;
    }

    // N8 M1 fix F2: stamp the recording slot's exposure reduction
    // with the fence just signalled for this submission.
    HRESULT publishExposure(UINT64 signalled)
    {
        if (signalled == 0)
            return poison(R5_UNEXPECTED);
        if (recordingSlot_ < kNativeFrameSlots)
        {
            ExposureSlot& entry = exposureSlots_[recordingSlot_];
            if (entry.valid && !entry.folded)
                entry.fence = signalled;
        }
        return S_OK;
    }

    HRESULT publishHistory(UINT64 signalled)
    {
        if (signalled == 0)
            return poison(R5_UNEXPECTED);
        for (const level_view::View& view : active_)
        {
            const level_frame::Record& rec = view.frameRecord;
            std::string error;
            if (!historyPool_.submit(rec.viewId, static_cast<int>(rec.historySlot),
                    signalled, error))
            {
                return poison(R5_UNEXPECTED);
            }
            HistoryTarget& h = history_[static_cast<std::size_t>(rec.viewId)]
                [rec.historySlot];
            h.inFlight = true;
            h.fence = signalled;
        }
        return S_OK;
    }

    bool needsSampleWait() const
    {
        if (!recording_ && !active_.empty())
        {
            for (const level_view::View& view : active_)
                if (!view.directory.empty())
                    return true;
        }
        return false;
    }

    HRESULT finishSample()
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || active_.empty() || recordingSlot_ >= kNativeFrameSlots)
            return poison(R5_UNEXPECTED);
        if (!needsSampleWait())
            return poison(R5_UNEXPECTED);
        const HRESULT hr = writeOutputs();
        if (FAILED(hr))
            return poison(hr);
#if defined(OGSR_PRIVATE_FAULT)
        const HRESULT dumped = writePoisonedHistory();
        if (FAILED(dumped))
            return poison(dumped);
#endif
        publishReceipt();
        active_.clear();
        recordingSlot_ = kNativeFrameSlots;
        return S_OK;
    }

    HRESULT finishUnsampled()
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || active_.empty() || needsSampleWait())
            return poison(R5_UNEXPECTED);
        publishReceipt();
        active_.clear();
        recordingSlot_ = kNativeFrameSlots;
        return S_OK;
    }

    // A bridge stop is terminal. A PiP view already queued for this frame has
    // no main view to present with: drop it, so the frame is black like any
    // other stop instead of failing presentStatus().
    void discardOrphanViews()
    {
        if (recording_ || hasMain())
            return;
        pending_.clear();
        dropQueuedWorldUi("view_discarded");
        dynamicWallmarks_ = {};
    }

    void abandon()
    {
        pending_.clear();
        dropQueuedWorldUi("abandoned");
        dynamicWallmarks_ = {};
        for (auto& image : dynamicImages_)
            if (!image.second.ready)
                image.second.uploadRecorded = false;
        active_.clear();
        recording_ = false;
        recordingSlot_ = kNativeFrameSlots;
        poison(E_ABORT);
    }

    HRESULT drain(UINT64 completed)
    {
        if (completed == UINT64_MAX)
            return poison(DXGI_ERROR_DEVICE_REMOVED);
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || !active_.empty() || !pending_.empty())
            return poison(R5_UNEXPECTED);
        releaseCaches();
        resetTargets();
        resetHistory();
        return S_OK;
    }

    // Verified idle only: drops every resident GPU cache and staging pair, keeps
    // targets and temporal history. Everything here is recreated on demand.
    HRESULT dropCaches(UINT64 completed)
    {
        if (completed == UINT64_MAX)
            return poison(DXGI_ERROR_DEVICE_REMOVED);
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || !active_.empty())
            return poison(R5_UNEXPECTED);
        pending_.clear(); // a queued, unrecorded view still pins the old geometry
        releaseCaches();
        return S_OK;
    }

private:
    void releaseCaches()
    {
        skin_.drain();
        gbufferSkin_.drain();
        // N7 M1 deferred animated models (L): verified idle only — reset
        // every slot staging pair plus the resident cache itself.
        for (Slot& slot : slots_)
        {
            slot.modelUpload.reset();
            slot.transparentUpload.reset();
        }
        models_.reset();
        transparent_.reset();
        shadow_.reset();
        wallmark_.reset();
        particles_.reset();
        distortion_.reset();
        forward_.reset();
        emissive_.reset();
        transparentPass_.reset();
        meadow_.reset();
        windMotion_.reset();
        water_.reset();
        // Lead item 202: its sampler follows the level load's anisotropy and mip bias.
        dynamicWallmarkPass_.reset();
        dynamicWallmarks_ = {};
        samplerCheck_ = true; // lead item 224
    }

    // Lead items 222/224: these passes bake the level mip bias. Rebuild them only
    // when the captured setting changed, so a quickload keeps them. Called by the
    // first record() after releaseCaches(): no live frame is in flight then, and
    // a level load has captured its setting by that time.
    void refreshSamplerPasses()
    {
        samplerCheck_ = false;
        const float bias = r5_sampler::mainMipBias();
        const uint32_t anisotropy = level_texture::instance().sampler.anisotropy;
        if (bias == builtMipBias_ && anisotropy == builtAnisotropy_)
            return;
        builtMipBias_ = bias;
        builtAnisotropy_ = anisotropy;
        surface_.dropPipelines();
        gbufferSurface_.dropPipelines();
        deferred_.resetSamplers();
        for (Slot& slot : slots_)
            for (Target& target : slot.targets)
                target.weatherPass.reset();
        reticle_.reset();
        postPp_.reset();
        flare_.reset();
        sunDisc_.reset();
        moonDisc_.reset();
        worldUiPass_.reset();
        worldUiPreLensPass_.reset();
        gradeRoot_.Reset();
        for (auto* pso : {std::addressof(gradePso_), std::addressof(gradeFp16Pso_), std::addressof(gradeFlarePso_), std::addressof(gradeFlareFp16Pso_), std::addressof(gradeShaftsPso_),
                 std::addressof(gradeShaftsFp16Pso_), std::addressof(gradeFlareShaftsPso_), std::addressof(gradeFlareShaftsFp16Pso_)})
            pso->Reset();
        for (auto& pso : gradeCasPso_)
            pso.Reset();
        for (auto& pso : gradeManowarPso_)
            pso.Reset();
        for (auto& flare : gradeHousingPso_)
            for (auto& shafts : flare)
                for (auto& pso : shafts)
                    pso.Reset();
    }

public:

    void reset()
    {
        samplerCheck_ = true;
        builtAnisotropy_ = 0; // never a captured value: forces one rebuild
        resetTargets();
        resetHistory();
        // N7 M1 deferred animated models (L): same idle-owned release as
        // drain — every slot staging pair plus the resident cache.
        for (Slot& slot : slots_)
        {
            slot.modelUpload.reset();
            slot.transparentUpload.reset();
        }
        models_.reset();
        transparent_.reset();
        pending_.clear();
        active_.clear();
        recording_ = false;
        recordingSlot_ = kNativeFrameSlots;
        cache_.reset();
        pso_ = nullptr;
        vs_.Reset();
        ps_.Reset();
        temporalRoot_.Reset();
        temporalPsoResolve_.Reset();
        temporalPsoCopy_.Reset();
        temporalVs_.Reset();
        temporalPs_.Reset();
        temporalSrvHeap_.Reset();
        temporalSrvStride_ = 0;
        exposureRoot_.Reset();
        exposurePso_.Reset();
        exposureVs_.Reset();
        exposurePs_.Reset();
        exposureSrvHeap_.Reset();
        exposureRtvHeap_.Reset();
        exposureSrvStride_ = 0;
        exposureRtvStride_ = 0;
        for (ExposureSlot& entry : exposureSlots_)
            entry = ExposureSlot{};
        lastExposureFold_ = ExposureFold{};
        recentExposureFolds_.clear();
        if (r5_audit::nativeOnlyRequested() && !legacyN7Mode())
            exposureHistory_ = {}; // hybrid keeps its adapted value
        pipRoot_.Reset();
        pipPso_.Reset();
        pipVs_.Reset();
        pipPs_.Reset();
        pipSrvHeap_.Reset();
        pipRtvHeap_.Reset();
        pipSrvStride_ = 0;
        pipRtvStride_ = 0;
        lensRoot_.Reset();
        lensPso_.Reset();
        lensVs_.Reset();
        lensPs_.Reset();
        lensSrvHeap_.Reset();
        lensRtvHeap_.Reset();
        lensSrvStride_ = 0;
        lensRtvStride_ = 0;
        reticle_.reset();
        postRoot_.Reset();
        postPsoFp16_.Reset();
        postPsoCopy_.Reset();
        postVs_.Reset();
        postPs_.Reset();
        postSrvHeap_.Reset();
        postRtvHeap_.Reset();
        postSrvStride_ = 0;
        postRtvStride_ = 0;
        postLog_.clear();
        gradeRoot_.Reset();
        gradePso_.Reset();
        gradeFp16Pso_.Reset();
        gradeFlarePso_.Reset();
        gradeFlareFp16Pso_.Reset();
        postPp_.reset();
        flare_.reset();
        sunDisc_.reset();
        moonDisc_.reset();
        worldUiPass_.reset();
        worldUiPreLensPass_.reset();
        worldUi_.reset();
        dynamicWallmarkPass_.reset();
        dynamicWallmarks_ = {};
        dynamicImages_.clear();
        gradeVs_.Reset();
        gradePs_.Reset();
        gradeFlarePs_.Reset();
        gradeShaftsPs_.Reset();
        gradeShaftsPso_.Reset();
        gradeShaftsFp16Pso_.Reset();
        gradeFlareShaftsPs_.Reset();
        gradeFlareShaftsPso_.Reset();
        gradeFlareShaftsFp16Pso_.Reset();
        for (auto& ps : gradeCasPs_)
            ps.Reset();
        for (auto& pso : gradeCasPso_)
            pso.Reset();
        for (auto& ps : gradeManowarPs_)
            ps.Reset();
        for (auto& pso : gradeManowarPso_)
            pso.Reset();
        for (UINT flare = 0; flare < 2; ++flare)
            for (UINT shafts = 0; shafts < 2; ++shafts)
            {
                gradeHousingPs_[flare][shafts].Reset();
                for (auto& pso : gradeHousingPso_[flare][shafts])
                    pso.Reset();
            }
        gradeSrvHeap_.Reset();
        gradeRtvHeap_.Reset();
        gradeSrvStride_ = 0;
        gradeRtvStride_ = 0;
        outputFormat_ = DXGI_FORMAT_UNKNOWN;
        device_ = nullptr;
        velocityRoot_.Reset();
        velocityPso_.Reset();
        velocityVs_.Reset();
        velocityPs_.Reset();
        velocitySrvHeap_.Reset();
        velocitySrvStride_ = 0;
        surface_.reset();
        rigid_.reset();
        skin_.reset();
        gbufferSurface_.reset();
        gbufferRigid_.reset();
        gbufferSkin_.reset();
        deferred_.reset();
        shadow_.reset();
        wallmark_.reset();
        particles_.reset();
        distortion_.reset();
        forward_.reset();
        emissive_.reset();
        transparentPass_.reset();
        meadow_.reset();
        windMotion_.reset();
        water_.reset();
        brokenHr_ = S_OK;
        latestValid_ = false;
        latest_ = r5::LevelLivePresent{};
    }

    bool takePresent(r5::LevelLivePresent& out)
    {
        if (!latestValid_)
            return false;
        out = latest_;
        latestValid_ = false;
        return true;
    }

    HRESULT presentStatus() const
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_)
            return R5_UNEXPECTED;
        if (!pending_.empty() && !hasMain())
            return R5_UNEXPECTED;
        return S_OK;
    }

    HRESULT failure() const { return brokenHr_; }

    // Telemetry accessor for r5_level_upload.h: individual ID/color/depth
    // attachments plus every readback resource across all frame slots.
    // Descriptor heaps are deliberately not counted.
    UINT64 targetCount() const
    {
        UINT64 count = reticle_.resourceCount() + postBlur_.resourceCount() +
            postBloom_.resourceCount() + postDof_.resourceCount() + postShafts_.resourceCount() +
            manowar_.resourceCount();
        for (const Slot& slot : slots_)
        {
            for (const Target& target : slot.targets)
            {
                count += target.thermal.image.Get() != nullptr;
                if (target.id)
                    ++count;
                if (target.color)
                    ++count;
                if (target.depth)
                    ++count;
                if (target.velocity)
                    ++count;
                if (target.velocityReadback.resource)
                    ++count;
                if (target.scope)
                    ++count;
                if (target.lensScratch)
                    ++count;
                count += target.shaftsTerm.Get() != nullptr;
                count += target.sunVolume.count();
                if (target.postScratch[0])
                    ++count;
                if (target.postScratch[1])
                    ++count;
                if (target.postReadback.resource)
                    ++count;
                for (const auto& readback : target.postBlurReadbacks)
                    count += readback.resource.Get() != nullptr;
                count += target.postBloomReadback.resource.Get() != nullptr;
                count += target.postBloomBlur2Readback.resource.Get() != nullptr;
                for (const auto& readback : target.postBloomDownsampleReadbacks)
                    count += readback.resource.Get() != nullptr;
                for (const auto& readback : target.postBloomUpsampleReadbacks)
                    count += readback.resource.Get() != nullptr;
                count += target.postBloomCombineReadback.resource.Get() != nullptr;
                count += target.postShaftsReadback.resource.Get() != nullptr;
                for (const auto& readback : target.postShaftsBlurReadbacks)
                    count += readback.resource.Get() != nullptr;
                for (const auto& readback : target.postShaftsFinalReadbacks)
                    count += readback.resource.Get() != nullptr;
                count += target.postDofDepth.Get() != nullptr;
                count += target.scopeWorldDepth.Get() != nullptr;
                for (const auto& readback : target.postDofReadbacks)
                    count += readback.resource.Get() != nullptr;
                count += target.postDofFixtureReadback.resource.Get() != nullptr;
                count += target.gradeScratch.Get() != nullptr;
                count += target.prePp.Get() != nullptr;
                count += target.prePpReadback.resource.Get() != nullptr;
                for (const auto& readback : target.gradeLensReadbacks)
                    count += readback.resource.Get() != nullptr;
                count += target.postPpNoise.texture.Get() != nullptr;
                count += target.postPpNoise.upload.Get() != nullptr;
                count += target.flareImage.texture.Get() != nullptr;
                count += target.worldUiImage.texture.Get() != nullptr;
                count += target.flareImage.upload.Get() != nullptr;
                count += target.lensNoise.texture.Get() != nullptr;
                count += target.lensNoise.upload.Get() != nullptr;
                count += target.sunImage.texture.Get() != nullptr;
                count += target.sunImage.upload.Get() != nullptr;
                count += target.worldUiImage.upload.Get() != nullptr;
                if (target.idReadback.resource)
                    ++count;
                if (target.colorReadback.resource)
                    ++count;
                if (target.depthReadback.resource)
                    ++count;
                count += target.particleTarget.count();
                count += target.distortionTarget.count();
                count += target.forwardTarget.count();
            }
            if (slot.outputReadback)
                ++count;
            // N7 M1 deferred (G): owned planes plus present readbacks.
            count += slot.targets[0].light.targetCount();
            count += slot.targets[1].light.targetCount();
            // N7 M2 sun shadows (L): owned depth maps plus readbacks.
            count += slot.targets[0].shadowTargets.targetCount();
            count += slot.targets[1].shadowTargets.targetCount();
            count += slot.targets[0].fxCapture.targetCount();
            count += slot.targets[1].fxCapture.targetCount();
            count += slot.targets[0].emissiveTarget.targetCount();
            count += slot.targets[1].emissiveTarget.targetCount();
            // N7 M1 deferred animated models (L): per-slot staging.
            // Descriptor heaps are deliberately not counted.
            count += slot.modelUpload.count();
            // N7 M4 transparent: per-slot cube staging plus the per-target
            // GPU resources (descriptor heaps deliberately not counted).
            count += slot.transparentUpload.count();
            count += slot.targets[0].transparentTarget.count();
            count += slot.targets[1].transparentTarget.count();
            // N7 M4 meadow: per retired slot/view target (heap plus
            // upload, owned only after the first non-empty record).
            count += slot.targets[0].meadowTarget.count();
            count += slot.targets[1].meadowTarget.count();
            // N7 local (L): per retired slot/view capture readback
            // (owned only after the first sampled nonempty prepare).
            count += slot.targets[0].localCapture.count();
            count += slot.targets[1].localCapture.count();
            count += slot.targets[0].cones.count() + slot.targets[1].cones.count();
        }
        // N8 M1 1B: the six per-view history colour targets, counted once
        // (descriptor heaps deliberately not counted, as elsewhere).
        for (uint32_t v = 0; v < level_targets::kViews; ++v)
            for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
                if (history_[v][i].color)
                    ++count;
        // N7 local (L): the one shared depth array, counted once.
        count += local_.count() + largeLocal_.count();
        // N7 M2 models (L): one shared shadow-model cache, counted once.
        count += shadow_.modelCount();
        // N7 M1 deferred animated models (L): owned geometry plus image
        // resources (not heap memory or staging).
        count += models_.count();
        // N7 M4 transparent: owned cube textures plus normal-set buffers
        // (not staging).
        count += transparent_.count();
        // N7 M4 meadow: the baked quad IB plus cached mesh VB/IB pairs.
        count += meadow_.count();
        // N7 M4 particles: the shared immutable quad index buffer.
        count += particles_.count();
        return count;
    }

private:
    struct Readback
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        BYTE* cpu = nullptr;
        UINT64 bytes = 0;
        D3D12_SUBRESOURCE_FOOTPRINT footprint{};
    };

    using BlurImage = level_post_blur::Image;
    using BlurPass = PostBlurPass<kNativeFrameSlots>;
    using BloomPass = PostBloom<kNativeFrameSlots>;
    static constexpr UINT kGradeLensSrvOffset = 2;
    static constexpr UINT kGradeNoiseSrvOffset = kGradeLensSrvOffset + r5_reticle::kLensLayerCount;
    static constexpr UINT kGradeShaftsSrvOffset = kGradeNoiseSrvOffset + 1;
    static constexpr UINT kGradeSrvCount = kGradeShaftsSrvOffset + 1;
    struct GradeFlareConstants // cbuffer LensFlareConstants
    {
        float sunUv[2];
        float blend;
        float pad;
        float sunColor[3];
        float heightOverWidth;
        float inverseExtent[2];
        float pad2[2];
    };
    static constexpr std::array<const wchar_t*, r5_reticle::kLensLayerCount>
        kGradeLensSuffixes{L".lens.back.raw", L".lens.scope1.raw", L".lens.scope2.raw"};
    struct GradeConstants
    {
        float exposureScale;
        float inverseWidth;
        float inverseHeight;
        std::uint32_t consumeBloom;
        float gradeColor[3];
        float gradeExposure;
        float gradeSaturation;
        std::uint32_t useAces;
        std::uint32_t consumeLensLayers;
        std::uint32_t useMainAces;
        float imageCorrectionValues[3]; // exposure, gamma, saturation
        std::uint32_t applyImageCorrections;
        float imageCorrectionColor[3];
        float casIntensity; // display-domain CAS, native-only; 0 in hybrid
    };
    static_assert(offsetof(GradeConstants, consumeLensLayers) == 40);
    static_assert(offsetof(GradeConstants, useMainAces) == 44);
    static_assert(offsetof(GradeConstants, imageCorrectionValues) == 48);
    static_assert(offsetof(GradeConstants, imageCorrectionColor) == 64);
    static_assert(sizeof(GradeConstants) == 80);
    static constexpr UINT kGradeConstantCount = sizeof(GradeConstants) / sizeof(std::uint32_t);
    using ShaftsPass = PostShaftsPass<kNativeFrameSlots>;
    static constexpr std::array<const wchar_t*, level_post_shafts::blurSteps.size()>
        kPostShaftsBlurSuffixes{L".ssss.blur1.raw", L".ssss.blur2.raw", L".ssss.blur3.raw"};
    static constexpr std::array kPostShaftsFinalSuffixes{L".ssss.pre.raw", L".ssss.post.raw"};
    using DofPass = PostDofPass<kNativeFrameSlots>;
    static constexpr std::array kPostDofSuffixes{L".dof.src.raw", L".dof.depth.raw", L".dof.raw"};
    static constexpr std::array<const wchar_t*, level_post_bloom::downsampleDivisors.size()>
        kPostBloomDownsampleSuffixes{L".ssfx_bloom.down2.raw", L".ssfx_bloom.down4.raw",
            L".ssfx_bloom.down8.raw", L".ssfx_bloom.down16.raw", L".ssfx_bloom.down32.raw",
            L".ssfx_bloom.down64.raw"};
    static constexpr std::array<const wchar_t*, level_post_bloom::upsampleDivisors.size()>
        kPostBloomUpsampleSuffixes{L".ssfx_bloom.up32.raw", L".ssfx_bloom.up16.raw",
            L".ssfx_bloom.up8.raw", L".ssfx_bloom.up4.raw", L".ssfx_bloom.up2.raw"};
    static constexpr std::array kPostBlurInputs{
        BlurImage::postLensMain, BlurImage::blurH2, BlurImage::blur2,
        BlurImage::blurH4, BlurImage::blur4, BlurImage::blurH8, BlurImage::blur8};
    static constexpr std::array kPostBlurFixture{
        BlurImage::postLensMain, BlurImage::blurH2, BlurImage::blur2};
    static constexpr std::array<const wchar_t*, kPostBlurInputs.size() + kPostBlurFixture.size()>
        kPostBlurSuffixes{L".blur.src.raw", L".blur.h2.raw", L".blur.2.raw",
            L".blur.h4.raw", L".blur.4.raw", L".blur.h8.raw", L".blur.8.raw",
            L".blur.test.src.raw", L".blur.test.h2.raw", L".blur.test.2.raw"};

    // N7 local (L): one volume's sampled receipts from
    // ShadowPass::recordLocal, in volume order. Kept per retired
    // slot/view next to the capture below.
    struct LocalIssuedVolume
    {
        std::vector<std::uint32_t> statics;
        std::vector<std::uint32_t> trees;
        std::vector<std::uint32_t> models;
    };

    struct Target
    {
        ThermalTarget thermal;
        Microsoft::WRL::ComPtr<ID3D12Resource> id;
        Microsoft::WRL::ComPtr<ID3D12Resource> color;
        Microsoft::WRL::ComPtr<ID3D12Resource> depth;
        // N8 M1 1C: per-view velocity (R16G16_FLOAT, NDC current-previous).
        // Allocated and cleared on the main view; PiP keeps R4's explicitly
        // unbound velocity, so this resource is never bound for PiP draws.
        Microsoft::WRL::ComPtr<ID3D12Resource> velocity;
        // Rest-of-M1: sampled readback of the velocity target (main and
        // PiP targets alike; PiP stays zero, proving it is unbound).
        Readback velocityReadback;
        D3D12_SUBRESOURCE_FOOTPRINT velocityFootprint{};
        // N8 M1 1F: scope/composite colour (PiP target only), sized to
        // the main view so the part-6 lens samples it at display size.
        Microsoft::WRL::ComPtr<ID3D12Resource> scope;
        UINT scopeWidth = 0;
        UINT scopeHeight = 0;
        bool scopeValid = false;
        Readback scopeReadback;
        D3D12_SUBRESOURCE_FOOTPRINT scopeFootprint{};
        // N8 M1 1G: lens composite scratch (main target only), same size
        // as the scene colour; the blend writes here, then copies back.
        Microsoft::WRL::ComPtr<ID3D12Resource> lensScratch;
        UINT lensWidth = 0;
        UINT lensHeight = 0;
        // N8 M1 1H: FP16 post-chain scratch pair (main target only).
        Microsoft::WRL::ComPtr<ID3D12Resource> postScratch[2];
        UINT postWidth = 0;
        UINT postHeight = 0;
        // Sampled FP16 post trace (main target only). postFinalIndex
        // identifies the final scratch image, or -1 when no post pass ran.
        Readback postReadback;
        D3D12_SUBRESOURCE_FOOTPRINT postFootprint{};
        int postFinalIndex = -1;
        bool postSceneCaptured = false;
        std::array<Readback, kPostBlurSuffixes.size()> postBlurReadbacks;
        bool postBlurTraceReady = false;
        Readback postBloomReadback;
        Readback postBloomBlur2Readback;
        const char* postBloomSkip = "not_recorded"; // nullptr after a successful build
        level_post_bloom::BuildResponse postBloomResponse;
        std::array<Readback, kPostBloomDownsampleSuffixes.size()> postBloomDownsampleReadbacks;
        const char* postBloomDownsampleSkip = "not_recorded"; // nullptr after all six draws
        std::array<Readback, kPostBloomUpsampleSuffixes.size()> postBloomUpsampleReadbacks;
        const char* postBloomUpsampleSkip = "not_recorded"; // nullptr after all five draws
        Readback postBloomCombineReadback;
        const char* postBloomCombineSkip = "not_recorded"; // nullptr after the combine draw
        const char* gradeBloomSkip = "grade_disabled"; // nullptr when grade consumes combine
        const char* gradeLensLayersSkip = "grade_disabled"; // nullptr when grade consumes lens layers
        std::array<Readback, r5_reticle::kLensLayerCount> gradeLensReadbacks;
        bool gradeLensCaptured = false;
        const char* imageCorrectionsSkip = "grade_disabled"; // nullptr when corrections are applied
        float gradeExposureScale = 1.f;
        bool gradeMainAces = false;
        float lensExposure = 0.f;       // used by the display-domain lens; 0 = not drawn
        float lensGradeExposure = 0.f;  // used by the grade that composites it
        std::uint64_t lensExposureMismatches = 0; // frames so far where the two differed
        Readback postShaftsReadback;
        std::array<Readback, kPostShaftsBlurSuffixes.size()> postShaftsBlurReadbacks;
        const char* postShaftsSkip = "not_recorded";
        std::array<Readback, kPostShaftsFinalSuffixes.size()> postShaftsFinalReadbacks;
        const char* postShaftsFinalSkip = "not_recorded";
        Microsoft::WRL::ComPtr<ID3D12Resource> postDofDepth;
        Microsoft::WRL::ComPtr<ID3D12Resource> scopeWorldDepth;
        std::array<Readback, kPostDofSuffixes.size()> postDofReadbacks;
        Readback postDofFixtureReadback;
        const char* postDofSkip = "not_recorded";
        bool postDofDepthReady = false;
        bool postDofFixtureReady = false;
        // N8 M1 1I: grade-present scratch (main target only); the grade
        // draw never binds the swapchain buffer as a render target.
        Microsoft::WRL::ComPtr<ID3D12Resource> gradeScratch;
        UINT gradeWidth = 0;
        UINT gradeHeight = 0;
        Microsoft::WRL::ComPtr<ID3D12Resource> prePp;
        Microsoft::WRL::ComPtr<ID3D12Resource> shaftsTerm;
        bool shaftsTermActive = false;
        bool shaftsManowar = false; // the term is ss_manowar's two images
        SunVolumeTarget sunVolume;
        bool scopeDepthRestored = false;
        float gradeCas = 0.f; // set by recordTemporal when the grade owns CAS
        Readback prePpReadback;
        bool prePpCaptured = false;
        const char* postPpSkip = nullptr;
        struct PostPpNoise
        {
            std::shared_ptr<const level_post_pp::NoiseImage> source;
            Microsoft::WRL::ComPtr<ID3D12Resource> texture;
            Microsoft::WRL::ComPtr<ID3D12Resource> upload;
            bool uploadRecorded = false;
            bool ready = false;
        } postPpNoise;
        PostPpNoise flareImage; // R4 sun gradient texture (2F)
        PostPpNoise lensNoise; // fx\blue_noise for the shader lens flare
        PostPpNoise sunImage; // sun or moon source sprite
        PostPpNoise worldUiImage; // tracer texture
        Readback idReadback;
        Readback colorReadback;
        Readback depthReadback;
        D3D12_SUBRESOURCE_FOOTPRINT idFootprint{};
        D3D12_SUBRESOURCE_FOOTPRINT colorFootprint{};
        D3D12_SUBRESOURCE_FOOTPRINT depthFootprint{};
        UINT width = 0;
        UINT height = 0;
        bool depthTypeless = false;
        UINT64 outputBytes = 0;
        D3D12_SUBRESOURCE_FOOTPRINT outputFootprint{};
        Readback uiPresentReadback;
        const wchar_t* uiPresentSuffix = nullptr;
        std::vector<level_view::Draw> issued;
        std::vector<level_view::TreeBatch> issuedTrees;
        std::vector<RigidPass::IssuedDraw> issuedRigid;
        std::uint32_t rigidGeneration = 0;
        std::vector<SkinPass::IssuedDraw> issuedSkin;
        std::uint32_t skinGeneration = 0;
        // N6 M3: main-view first-person hands, same rows as skin. Only
        // ever filled on the main target; hands never issue in PiP.
        std::vector<SkinPass::IssuedDraw> issuedHands;
        std::uint32_t handsGeneration = 0;
        // N7 M4: main-view first-person equipment has an independent
        // post-issue receipt and generation, despite sharing the skin pass.
        std::vector<SkinPass::IssuedDraw> issuedEquipment;
        std::uint32_t equipmentGeneration = 0;
        // N7 M1 deferred (G): G-buffer planes plus the deferred upload
        // pair, per retired slot AND view. Sized with the target, reset
        // with it, reused only after fence retirement; never released on
        // cancel. The upload outlives its submission by construction.
        LightTargets light;
        DeferredPass::Upload upload;
        FxCapture fxCapture;
        // N7 M4 particles: per retired target/view vertex upload buffer and
        // its Position SRV handle (tail slot of the shared ModelCache heap).
        ParticlePass::Target particleTarget;
        D3D12_GPU_DESCRIPTOR_HANDLE particlePositionSrv{};
        // N7 M4 distortion: per retired target/view mask, scratch, dedicated
        // descriptors and sampled tight RGBA8 readback capture.
        DistortionPass::Target distortionTarget;
        // N7 M1 native weather (L): one pass plus one upload per retired
        // slot AND view. Sized with the target, reset with it, reused only
        // after fence retirement; never released on cancel. The upload
        // outlives its submission by construction. The pass is heap-held:
        // WeatherPass is non-movable, so a direct member would make the
        // Target non-movable.
        std::unique_ptr<WeatherPass> weatherPass;
        WeatherPass::Upload weatherUpload;
        // N7 M2 sun shadows (L): one depth-target triple plus the flat
        // 16-word-per-draw issued receipts per cascade, per retired slot
        // AND view. Sized with the target, reset with it, reused only
        // after fence retirement; never released on cancel. The upload
        // outlives its submission by construction. N7 M2 models (L):
        // the per-cascade model receipts below share the same lifetime.
        ShadowTargets shadowTargets;
        std::vector<std::uint32_t> shadowIssued[3];
        // N7 M2 trees (A+L): flat per-cascade tree receipts next to the
        // static ones — per batch the same 16 words plus kind and
        // instanceCount, then 16 words per staged instance row. Cleared
        // when ShadowPass records, sampled out to .sun<c>.trees.
        std::vector<std::uint32_t> treeIssued[3];
        // N7 M2 models (L): flat per-cascade model receipts next to the
        // static/tree ones — 65 words plus 12 per palette row per draw.
        // Cleared when ShadowPass records, sampled out to .sun<c>.models.
        std::vector<std::uint32_t> modelIssued[3];
        // N7 M4 wallmarks (A): fresh SRVs and the dense post-issue receipt,
        // owned by one retired frame slot and view.
        WallmarkPass::Target wallmarkTarget;
        // N7 M4 forward: per-view per-retired-slot Vertex receipt rows.
        ForwardPass::Target forwardTarget;
        // N7 M4 emissive: per retired target/view bloom target plus the
        // flat 17-word-per-draw issued receipts (two passes on main, one
        // on PiP). Sized with the target, reset with it, reused only
        // after fence retirement; never released on cancel.
        EmissiveTarget emissiveTarget;
        std::vector<std::uint32_t> emissiveIssued;
        // N7 M4 transparent: per retired slot/view target. Sized with the
        // target, invalidated when inactive, reused only after fence
        // retirement; never released on cancel.
        TransparentPass::Target transparentTarget;
        // N7 M4 meadow: per retired slot/view target. Invalidated when
        // inactive, recorded during the deferred record when active,
        // reused only after fence retirement; never released on cancel.
        MeadowPass::Target meadowTarget;
        // Moving tree draws of this frame, repeated into the velocity target.
        std::vector<WindMotion::Tree> movingTrees;
        // N7 local (L): one sampled capture plus one issued receipt per
        // volume, per retired slot/view. The depth array itself is the
        // one shared LocalTargets below. Invalidated when inactive,
        // recorded during the deferred record when active, reused only
        // after fence retirement; never released on cancel.
        LocalTargets::Capture localCapture;
        ConeTarget cones; // light cones of this frame (r2_volumetric_lights), for the combine
        std::vector<LocalIssuedVolume> localIssued;
#if defined(OGSR_N7_SHADOW_CONTROLS)
        ShadowControl shadowControl;
#endif
    };

    struct Slot
    {
        Target targets[2];
        // N7 M1 deferred animated models (L): one staging pair per frame
        // slot, not per target: PiP and main share it, begun once per
        // display frame, never reset or begun again between PiP and main.
        ModelCache::Upload modelUpload;
        // N7 M4 transparent: one cube staging upload per frame slot, not
        // per target: PiP and main share it, begun once per display frame
        // next to the model staging above.
        TransparentCache::Upload transparentUpload;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap;
        Microsoft::WRL::ComPtr<ID3D12Resource> outputReadback;
        BYTE* outputCpu = nullptr;
        UINT rtvStride = 0;
        UINT dsvStride = 0;
    };

    // N8 M1 1B: per-view history colour, keyed by frame % kSlotsPerView
    // (level_frame), NOT by the native frame-ring slot. Lives on LevelLive
    // beside slots_ so ring reuse, scene-target resets and idle drain of
    // scene targets cannot destroy it; it dies only on its own size or
    // generation change, or at idle drain/reset.
    struct HistoryTarget
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> color;
        Microsoft::WRL::ComPtr<ID3D12Resource> hudMask; // main temporal history only
        Microsoft::WRL::ComPtr<ID3D12Resource> motionMag; // main temporal R16_FLOAT mags.x history
        UINT width = 0;
        UINT height = 0;
        std::uint32_t generation = 0; // 0 = never bound
        int owner = -1; // level_frame::ViewId index, -2 = stale
        bool inFlight = false;
        bool contentsValid = false; // 1E sets this when real history lands
        uint64_t frame = 0;
        level_temporal::Jitter jitterPixels{};
        UINT64 fence = 0; // 0 = no GPU reference
    };

    struct Constants
    {
        float viewProjection[16];
        std::uint32_t visual;
        std::uint32_t material;
        std::uint32_t pad0;
        std::uint32_t pad1;
    };
    static_assert(sizeof(Constants) == 80);

    static HRESULT validateView(const level_view::View& view)
    {
        const level_peaks::ViewScope peakView(view.pip);
        level_peaks::note(level_peaks::List::static_view, view.draws.size(), kMaxDrawsPerView);
        level_peaks::note(level_peaks::List::transparent_sum, view.transparent.priority.size() +
                view.transparent.sorted.size() + view.transparent.hud.size() + view.transparent.distort.size(),
            2u * level_transparent::kMaxDraws);
        if (view.width == 0 || view.height == 0 ||
            view.width > kMaxViewDimension || view.height > kMaxViewDimension ||
            !level_peaks::staticViewFits(view.draws.size()))
        {
            return E_INVALIDARG;
        }
        if (static_cast<UINT64>(view.width) * view.height > kMaxViewPixels)
            return E_INVALIDARG;
        for (float value : view.viewProjection)
            if (!std::isfinite(value))
                return E_INVALIDARG;
        if (view.lit && !level_atmosphere::validate(view.atmosphere))
            return E_INVALIDARG;
        for (std::size_t i = 0; i < view.draws.size(); ++i)
        {
            const level_view::Draw& draw = view.draws[i];
            if (draw.ordinal != i || draw.stride < 12 || draw.stride > 2048 ||
                draw.vertexCount == 0 || draw.indexCount == 0 || draw.indexCount % 3 != 0 ||
                draw.baseVertex > static_cast<std::uint32_t>(INT_MAX) ||
                draw.baseVertex > std::numeric_limits<std::uint32_t>::max() - draw.vertexCount ||
                draw.firstIndex > std::numeric_limits<std::uint32_t>::max() - draw.indexCount)
            {
                return E_INVALIDARG;
            }
        }
        if (view.foliage)
        {
            UINT64 receiptBytes = 0;
            for (const level_view::TreeBatch& tree : view.trees)
            {
                if (receiptBytes > kMaxTreeReceiptBytes - 12ull)
                    return E_INVALIDARG;
                if (tree.instances.size() >
                    (kMaxTreeReceiptBytes - receiptBytes - 12ull) /
                        sizeof(level_view::TreeInstance))
                {
                    return E_INVALIDARG;
                }
                receiptBytes += 12ull +
                    tree.instances.size() * sizeof(level_view::TreeInstance);
            }
            if (!level_foliage::validate(view))
                return E_INVALIDARG;
        }
        else if (!view.trees.empty())
        {
            return E_INVALIDARG;
        }
        return S_OK;
    }

    // N7 M2 sun shadows (L): one gate for every active stream. Recording an
    // active caster set needs deferred lit playback with an active sun and
    // the shadow generation tracking the lighting generation (preplay world
    // frames have no play id); disabled streams skip the gate and record
    // nothing.
    static bool shadowGate(const level_view::View& view) noexcept
    {
        return view.deferred && view.lighting.active && view.lighting.sunActive == 1u &&
            view.shadows.generation == view.lighting.generation;
    }

    static bool receiverGate(const level_view::View& view) noexcept
    {
        if (!level_receiver::validate(view.receiver) ||
            view.receiver.active != view.shadows.active)
        {
            return false;
        }
        return !view.receiver.active ||
            view.receiver.generation == view.shadows.generation;
    }

    static bool wallmarkGate(const level_view::View& view) noexcept
    {
        return !view.wallmarks.active ||
            (view.shadows.active && shadowGate(view) &&
                view.receiver.active &&
                view.wallmarks.generation ==
                    view.shadows.generation);
    }

    static bool particleGate(const level_view::View& view) noexcept
    {
        if (!level_particles::validate(view.particles, false))
            return false;
        if (view.particles.active != view.wallmarks.active)
            return false;
        if (view.particles.active &&
            view.particles.generation != view.wallmarks.generation)
        {
            return false;
        }
        return true;
    }

    static bool forwardGate(const level_view::View& view) noexcept
    {
        return ForwardPass::validateView(view);
    }

    // N7 M4 emissive: the stream is validated (inspect false) on every
    // view, inactive too. A real stream needs deferred playback with the
    // forward stream active and the emissive generation matching the
    // forward generation.
    static bool emissiveGate(const level_view::View& view) noexcept
    {
        if (!level_emissive::validate(
                view.emissive, view.viewProjection, false))
        {
            return false;
        }
        // Inactive exactly when the forward stream is inactive: a missing
        // emitter on an armed forward view (or vice versa) fails closed.
        if (!view.emissive.active)
            return !view.forward.active;
        return view.deferred && view.forward.active &&
            view.emissive.generation == view.forward.generation;
    }

    // N7 M4 transparent: the stream is validated (inspect false) on every
    // view, inactive too. A real stream needs deferred playback with the
    // emissive stream active and the transparent generation matching the
    // emissive generation.
    static bool transparentGate(const level_view::View& view) noexcept
    {
        if (!level_transparent::validate(view.transparent,
                view.viewProjection, level_catalog::instance(),
                level_texture::instance(), false))
        {
            return false;
        }
        // Inactive exactly when the emissive stream is inactive: a missing
        // transparent set on an armed emissive view (or vice versa) fails
        // closed.
        if (!view.transparent.active)
            return !view.emissive.active;
        return view.deferred && view.emissive.active &&
            view.transparent.generation == view.emissive.generation;
    }

    // N7 M4 meadow: the stream is validated (inspect false) on every
    // view, inactive too. Inactive exactly when the transparent stream
    // is inactive. A real stream needs deferred playback with an active
    // shadow stream (for the wind waves image) and the meadow generation
    // matching the transparent generation.
    static bool meadowGate(const level_view::View& view) noexcept
    {
        if (!level_meadow::validate(view.meadow, false))
            return false;
        if (!view.meadow.active)
            return !view.transparent.active;
        return view.deferred && view.shadows.active &&
            view.transparent.active &&
            view.meadow.generation == view.transparent.generation;
    }

    // N7 local (L): the stream is validated (inspect false) on every
    // view, inactive too. Inactive exactly when the meadow stream is
    // inactive. A real stream needs deferred playback with an active
    // sun-shadow stream sharing its generation (validate already ties
    // the local generation to the lighting one).
    static bool localGate(const level_view::View& view)
    {
        const std::uint32_t imageCount = static_cast<std::uint32_t>(
            level_texture::instance().names.size());
        if (!level_local::validate(view.local, view.lighting,
                level_catalog::instance(), imageCount, false))
        {
            return false;
        }
        if (!view.local.active)
            return !view.meadow.active;
        return view.meadow.active && view.deferred && view.shadows.active &&
            view.local.generation == view.shadows.generation;
    }

    static bool equipmentGate(const level_view::View& view)
    {
        // The shared validator checks both activity and every material/mesh pair.
        return level_equipment::validate(view);
    }

    HRESULT recordFrame(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, unsigned slotIndex)
    {
        const bool surface = level_surface::instance().ready;
        failedCall_ = "recordFrame validation";
        gFailFile = nullptr;
        HRESULT hr = S_OK;
        // N7 M1 deferred (G): the whole frame shares one deferred flag
        // (mixed flags are rejected at enqueue). Deferred frames bind the
        // independent G-buffer instance and never touch the boot or
        // diagnostic PSOs below.
        const bool deferred = active_.front().deferred;
        for (const level_view::View& check : active_)
            if (check.deferred != deferred)
                return E_INVALIDARG;
        // N7 M2 sun shadows (L): rechecked before record, never mixed
        // across PiP and main inside one frame.
        for (const level_view::View& check : active_)
        {
            if (!receiverGate(check))
                return E_INVALIDARG;
            if (!level_wallmark::validate(check.wallmarks,
                    level_catalog::instance(), level_texture::instance()) ||
                !wallmarkGate(check))
            {
                return E_INVALIDARG;
            }
            if (!particleGate(check))
                return E_INVALIDARG;
            if (!forwardGate(check))
                return E_INVALIDARG;
            if (!emissiveGate(check))
                return E_INVALIDARG;
            if (!transparentGate(check))
                return E_INVALIDARG;
            if (!meadowGate(check))
                return E_INVALIDARG;
            if (!localGate(check))
                return E_INVALIDARG;
            if (check.wallmarks.active !=
                active_.front().wallmarks.active)
            {
                return E_INVALIDARG;
            }
            if (check.wallmarks.active &&
                check.wallmarks.generation !=
                    active_.front().wallmarks.generation)
            {
                return E_INVALIDARG;
            }
            if (check.particles.active !=
                active_.front().particles.active)
            {
                return E_INVALIDARG;
            }
            if (check.particles.active &&
                check.particles.generation !=
                    active_.front().particles.generation)
            {
                return E_INVALIDARG;
            }
            // N7 M4 transparent: the producer enables the stream only for
            // a complete main/PiP pair and both views use one generation
            // (the shared cache pins it at begin below).
            if (check.transparent.active !=
                active_.front().transparent.active)
            {
                return E_INVALIDARG;
            }
            if (check.transparent.active &&
                check.transparent.generation !=
                    active_.front().transparent.generation)
            {
                return E_INVALIDARG;
            }
            // N7 M4 meadow (L): the producer enables the stream only for
            // a complete main/PiP pair and both views use one generation.
            // Disabled views carry no further constraint.
            if (check.meadow.active !=
                active_.front().meadow.active)
            {
                return E_INVALIDARG;
            }
            if (check.meadow.active &&
                check.meadow.generation !=
                    active_.front().meadow.generation)
            {
                return E_INVALIDARG;
            }
            // N7 local (L): the producer enables the stream only for a
            // complete main/PiP pair and both views use one generation.
            if (check.local.active !=
                active_.front().local.active)
            {
                return E_INVALIDARG;
            }
            if (check.local.active &&
                check.local.generation !=
                    active_.front().local.generation)
            {
                return E_INVALIDARG;
            }
            if (check.shadows.active != active_.front().shadows.active)
                return E_INVALIDARG;
            if (check.shadows.active && check.shadows.generation !=
                active_.front().shadows.generation)
            {
                return E_INVALIDARG;
            }
        }
        if (deferred)
        {
            if (!surface)
                return E_INVALIDARG;
            failedCall_ = "gbufferSurface_.prepare", hr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(hr))
                return hr;
        }
        else if (surface)
        {
            failedCall_ = "surface_.prepare", hr = surface_.prepare(device, list);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            failedCall_ = "ensurePipeline", hr = ensurePipeline(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().wallmarks.active)
        {
            failedCall_ = "wallmark_.prepare", hr = wallmark_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().particles.active)
        {
            failedCall_ = "particles_.prepare", hr = particles_.prepare(device);
            if (FAILED(hr))
                return hr;
            failedCall_ = "distortion_.prepare", hr = distortion_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().forward.active)
        {
            failedCall_ = "forward_.prepare", hr = forward_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        bool waterActive = false;
        for (const level_view::View& check : active_)
        {
            if (check.forward.active &&
                ForwardPass::hasWater(check.forward))
            {
                waterActive = true;
                break;
            }
        }
        if (waterActive)
        {
            failedCall_ = "water_.prepare", hr = water_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        Slot& slot = slots_[slotIndex];
        if (deferred)
        {
            // N7 M1 deferred animated models (L): one staging begin per
            // display frame on this slot, after slot setup and before both
            // views, pinned to the real lighting generation. Never begun
            // again between PiP and main; never released on failure (idle
            // drain/reset owns that). Begun before ensureTargets so the
            // six particle Position SRV tail slots exist when targets are
            // prepared after retirement.
            failedCall_ = "models_.begin", hr = models_.begin(device, active_.front().lighting.generation,
                slot.modelUpload);
            if (FAILED(hr))
                return hr;
            // N7 M4 transparent: one shared-cache begin per display frame
            // on this slot, next to the model begin above and before both
            // views, pinned to the transparent generation (equal across
            // views per the checks above). Skipped when inactive; never
            // released on failure (idle drain/reset owns that).
            if (active_.front().transparent.active)
            {
                failedCall_ = "transparent_.begin", hr = transparent_.begin(device,
                    active_.front().transparent.generation,
                    slot.transparentUpload);
                if (FAILED(hr))
                    return hr;
            }
        }
        failedCall_ = "ensureTargets", hr = ensureTargets(device, slotIndex);
        if (FAILED(hr))
            return hr;
        Target& main = slot.targets[0];
        main.uiPresentSuffix = nullptr;
        main.postDofSkip = legacyN7Mode() ? "legacy_n7" : "not_recorded";
        main.postSceneCaptured = false;
        main.postFinalIndex = -1;
        main.gradeBloomSkip = "grade_disabled";
        main.gradeLensLayersSkip = "grade_disabled";
        main.gradeLensCaptured = false;
        main.imageCorrectionsSkip = "grade_disabled";
        main.gradeExposureScale = 1.f;
        main.gradeMainAces = false;
        main.lensExposure = main.lensGradeExposure = 0.f;
        main.scopeDepthRestored = false;
        main.thermal.valid = false;
        main.prePpCaptured = false;
        main.postPpSkip = nullptr;
        main.postPpNoise.uploadRecorded = false;
        main.flareImage.uploadRecorded = false;
        main.lensNoise.uploadRecorded = false;
        for (Target& target : slot.targets)
            target.sunImage.uploadRecorded = false;
        main.worldUiImage.uploadRecorded = false;
        main.postDofDepthReady = false;
        main.postDofFixtureReady = false;
        // N8 M1 1B: clear only this frame's history write slot per view,
        // with a per-view poison colour (main red, PiP green) so a sampled
        // readback can prove one view never writes the other's slot. The
        // other two slots keep their contents. Owner/generation are
        // checked so a stale or cross-view slot fails closed.
        for (const level_view::View& view : active_)
        {
            const level_frame::Record& rec = view.frameRecord;
            HistoryTarget& h = history_[static_cast<std::size_t>(rec.viewId)]
                [rec.historySlot];
            if (h.owner != static_cast<int>(rec.viewId) ||
                h.generation != rec.generation || !h.color)
                return R5_UNEXPECTED;
            const D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
                historyRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                historyRtvStride_,
                level_targets::historyDescriptorIndex(rec.viewId, rec.historySlot));
            float poison[4];
            level_targets::historyClearColor(rec.viewId, poison);
            list->ClearRenderTargetView(rtv, poison, 0, nullptr);
#if defined(OGSR_PRIVATE_FAULT)
            // G-02 private fault build only: fill every PiP history slot with a
            // sentinel on each PiP view. No main output may ever contain it.
            if (view.pip && historyPoisonArmed())
            {
                const float sentinel[4] = { 64.f, 0.f, 64.f, 1.f };
                for (uint32_t s = 0; s < level_targets::kSlotsPerView; ++s)
                {
                    if (!history_[static_cast<std::size_t>(rec.viewId)][s].color)
                        continue;
                    list->ClearRenderTargetView(offset(
                        historyRtvHeap_->GetCPUDescriptorHandleForHeapStart(), historyRtvStride_,
                        level_targets::historyDescriptorIndex(rec.viewId, s)), sentinel, 0, nullptr);
                }
                coverageRow("R5HISTPOISON %u %u pip_history rgba=64,0,64,1", view.frame, view.play);
            }
#endif
        }
        if (!surface)
        {
            list->SetGraphicsRootSignature(cache_->root());
            list->SetPipelineState(pso_);
        }
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (const level_view::View& view : active_)
        {
            if (view.foliage != level_surface::instance().foliage ||
                (view.foliage && !surface) || (view.lit && !surface))
            {
                return E_INVALIDARG;
            }
            const std::size_t targetIndex = view.pip ? 1 : 0;
#if defined(OGSR_N7_SHADOW_CONTROLS)
            ShadowControl& control = slot.targets[targetIndex].shadowControl;
            control = {};
            if (view.play == 250 && !view.directory.empty())
            {
                hr = ShadowControl::read(view.pip, control);
                if (FAILED(hr))
                    return hr;
                if (control.kind != ShadowControl::Kind::None && !view.shadows.active)
                    return E_INVALIDARG;
            }
#endif
            failedCall_ = "recordView", hr = recordView(device, list, arena, view, slot, targetIndex, surface);
            if (FAILED(hr))
                return hr;
        }
        // Legacy N7 regression mode bypasses every downstream N8 pass;
        // the frozen pre-N8 pins were produced without them.
        if (!legacyN7Mode())
        {
        // N8 M1 fix F2: per-frame exposure reduction of the main
        // Scene plane, independent of sampled dumps.
        failedCall_ = "recordExposureReduction", hr = recordExposureReduction(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // N8 M1 1C follow-up: camera velocity from depth, main view
        // only, before the temporal resolve consumes the target.
        failedCall_ = "recordVelocity", hr = recordVelocity(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // Rest-of-M1: per-object velocity overlay over the camera
        // fill, before the temporal resolve consumes the target.
        failedCall_ = "recordObjectVelocity", hr = recordObjectVelocity(device, list, arena, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // This frame's grade exposure comes from earlier measurements only; pick it
        // before the lens, which shades in the display domain with the same value.
        exposureApplied_ = !gradePresentEnabled();
        if (const auto* view = findView(false); view && gradePresentEnabled())
        {
            std::uint32_t sourceFrame = 0, sourceGeneration = 0;
            float measured = 0.f, adapted = 0.f;
            const bool applied = appliedExposure(*view, main.gradeExposureScale, sourceFrame, sourceGeneration, measured, adapted);
            if (resetPending_)
            {
                resetPending_ = false;
                firstFrameAfterReset_ = static_cast<std::uint32_t>(view->frameRecord.frame);
            }
            exposureApplied_ = pipdlssg::ExposureAfterReset(applied, sourceFrame, firstFrameAfterReset_);
        }
        // Bloom BUILD and the presentation grade share this frame's exposure and ACES selection.
        // On live MAIN the R4 grade snapshot is available even with SSFX bloom disabled.
        if (const auto* view = findView(false); view && gradePresentEnabled())
        {
            const bool liveParity = mainParityFor(*view);
            const auto& grade = liveParity ? view->mainParity->grade : view->postBloom.grade;
            static const auto mainAcesOverride = mainParityOverride(L"OGSR_N8_MAIN_ACES");
            // gradeMainAces = R4's display path. ssfx_use_aces off takes its other curve, native only.
            main.gradeMainAces = (grade.useAces || r5_audit::nativeOnlyRequested()) &&
                level_view::mainParityRequested(mainAcesOverride, liveParity) &&
                !postTraceTestEnabled() && r5_reticle::lensTraceMode() == 0;
            if (main.gradeMainAces && !level_post_bloom::valid(grade))
                return E_INVALIDARG;
        }
        // N8 M1 1E: main-view temporal resolve, after every view has
        // recorded and before the frame is committed. PiP never runs it.
        failedCall_ = "recordTemporal", hr = recordTemporal(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostShafts", hr = recordPostShafts(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // N8 M1 1F: PiP scope copy/resolve into the scope target. No
        // history input exists on this path, by construction.
        failedCall_ = "recordPipResolve", hr = recordPipResolve(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // N8 M1 1G: lens composite over the main view (PiP frames only).
        // R4 draws tracers before the lens and bloom while a PiP scope is ready,
        // so the glass covers them; without one they go on the finished image.
        if (const auto* view = findView(false); worldUi_ && view && findView(true) &&
            slot.targets[1].scopeValid && slot.targets[0].color)
        {
            // R4 also draws them into the scope image; not drawn natively
            // (lead item 150, GA track). Counted once per affected frame.
            level_world_ui::drop("pip_scope_not_drawn", worldUi_->frame, worldUi_->vertices.size());
            hr = recordWorldUi(list, slot.targets[0], *view, slot.targets[0].color.Get(),
                worldUiPreLensPass_, slotIndex, "before_lens");
            if (FAILED(hr))
                return hr;
        }
        failedCall_ = "recordLens", hr = recordLens(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // Batch 3: true DX12 generic reticle + glass composition into FP16
        // main target post-lens, before recordPost / recordGrade.
        failedCall_ = "recordReticle", hr = recordReticle(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostBlur", hr = recordPostBlur(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        previousDisplayBlur_.Reset();
        lastBlurSlot_ = slotIndex;
        failedCall_ = "recordPostBloomBuild", hr = recordPostBloomBuild(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostBloomDownsample", hr = recordPostBloomDownsample(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostBloomUpsample", hr = recordPostBloomUpsample(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostBloomCombine", hr = recordPostBloomCombine(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // The grade route keeps the scene intact until live DOF. SSFX
        // bloom is consumed later, within the sole presentation grade.
        failedCall_ = "recordPost", hr = recordPost(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostDof", hr = recordPostDof(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        // Capture the actual FP16 grade input after live DOF. The synthetic
        // trace keeps its scratch capture, and other formats keep the old path.
        if (const auto* view = findView(false); view && !view->directory.empty() &&
            !postTraceFor(*view) && main.postReadback.resource && gradePresentEnabled())
        {
            list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            auto barrier = transition(main.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &barrier);
            copyToReadback(list, main.postReadback.resource.Get(), main.postReadback.footprint, main.color.Get());
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            list->ResourceBarrier(1, &barrier);
            main.postSceneCaptured = true;
        }
        // N8 M1 1I: presentation grade on the main view, opt-in only.
        failedCall_ = "recordGrade", hr = recordGrade(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostPp", hr = recordPostPp(device, list, slot, slotIndex);
        if (FAILED(hr))
            return hr;
        }
        // Final copy transitions, once per active view, after all N8
        // draws (and in legacy mode right after the views). Every N8
        // pass above restores RT/DEPTH_WRITE, which are the declared
        // before-states here; copyToOutput/copyAttachments consume
        // COPY_SOURCE. A pass that fails mid-transition poisons the
        // frame instead of reaching this point.
        {
            D3D12_RESOURCE_BARRIER barriers[6]{};
            UINT count = 0;
            for (const level_view::View& view : active_)
            {
                Target& target = slot.targets[view.pip ? 1 : 0];
                barriers[count++] = transition(target.id.Get(),
                    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                barriers[count++] = transition(target.color.Get(),
                    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                barriers[count++] = transition(target.depth.Get(),
                    D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
            }
            list->ResourceBarrier(count, barriers);
        }
        return S_OK;
    }

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (cache_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_diag::source, sizeof(level_diag::source) - 1,
            "level_diagnostic_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_diag::source, sizeof(level_diag::source) - 1,
            "level_diagnostic_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &ps_, &errors);
        if (FAILED(hr) || !ps_ || ps_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        try
        {
            cache_.reset(new PipelineCache());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        hr = cache_->init(device, 1);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillPipelineDesc(desc);
        const std::vector<ShaderBinding> vsBindings = {
            { "LevelConstants", D3D_SIT_CBUFFER, 0, 1, 0,
                static_cast<UINT>(sizeof(Constants)) },
        };
        const std::vector<ShaderBinding> psBindings;
        hr = cache_->get(desc, vsBindings, psBindings, &pso_);
        return FAILED(hr) ? hr : (pso_ ? S_OK : E_FAIL);
    }

    void fillPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        desc.pRootSignature = cache_->root();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 1;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_ZERO;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = r5::sceneCullMode();
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        for (D3D12_DEPTH_STENCILOP_DESC* face : {
                &desc.DepthStencilState.FrontFace, &desc.DepthStencilState.BackFace })
        {
            face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
            face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        }
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 2;
        desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        desc.RTVFormats[1] = colorFormat();
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
    }

    static constexpr uint32_t kHistoryColorRtvs =
        level_targets::kViews * level_targets::kSlotsPerView;
    static constexpr UINT kTemporalSrvsPerSlot = 8;

    // N8 M1 1B: create (or rebind on size/generation change) one view's
    // three FP16 history targets and their RTV/SRV descriptors. Rebind
    // refuses while any of the view's slots is still in flight; the caller
    // waits for the busy fence before record, so this fails closed only
    // on a real lifetime bug.
    HRESULT ensureHistory(ID3D12Device* device, const level_view::View& view)
    {
        const level_frame::Record& rec = view.frameRecord;
        if (rec.historySlot >= level_targets::kSlotsPerView ||
            rec.width == 0 || rec.height == 0)
            return E_INVALIDARG;
        if (!historyRtvHeap_)
        {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            heap.NumDescriptors = kHistoryColorRtvs +
                (legacyN7Mode() ? 0 : 2 * level_targets::kSlotsPerView);
            HRESULT hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&historyRtvHeap_));
            if (FAILED(hr))
                return hr;
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            heap.NumDescriptors = kHistoryColorRtvs;
            hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&historySrvHeap_));
            if (FAILED(hr))
                return hr;
            historyRtvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            historySrvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (historyRtvStride_ == 0 || historySrvStride_ == 0)
                return R5_UNEXPECTED;
        }
        const std::size_t v = static_cast<std::size_t>(rec.viewId);
        HistoryTarget& first = history_[v][0];
        if (first.width == rec.width && first.height == rec.height &&
            first.generation == rec.generation && first.color)
            return S_OK;
        // N8 M1 fix F3: a same-size generation change (camera cut) can
        // arrive while earlier slots are still in flight. Reallocating
        // would race those submissions, so adopt the new generation on
        // the existing targets and mark every slot's contents invalid;
        // the temporal pass then warm-up writes instead of blending.
        if (first.width == rec.width && first.height == rec.height && first.color)
        {
            historyPool_.invalidate(rec.viewId);
            historyPool_.bind(rec.viewId, rec.generation, rec.width, rec.height);
            for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
            {
                history_[v][i].generation = rec.generation;
                history_[v][i].contentsValid = false;
            }
            return S_OK;
        }
        for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
            if (history_[v][i].inFlight)
                return R5_UNEXPECTED;
        historyPool_.invalidate(rec.viewId);
        historyPool_.bind(rec.viewId, rec.generation, rec.width, rec.height);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        level_targets::historyClearColor(rec.viewId, clear.Color);
        for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
        {
            HistoryTarget& h = history_[v][i];
            h.color.Reset();
            D3D12_RESOURCE_DESC desc = textureDesc(rec.width, rec.height,
                DXGI_FORMAT_R16G16B16A16_FLOAT,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            HRESULT hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, &h.color);
            if (FAILED(hr))
                return hr;
            const uint32_t index = level_targets::historyDescriptorIndex(rec.viewId, i);
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(h.color.Get(), &rtv,
                offset(historyRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    historyRtvStride_, index));
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(h.color.Get(), &srv,
                offset(historySrvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    historySrvStride_, index));
            if (rec.viewId == level_frame::ViewId::Main && !legacyN7Mode())
            {
                h.hudMask.Reset();
                desc = textureDesc(rec.width, rec.height, DXGI_FORMAT_R8_UINT,
                    D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
                hr = createTexture(device, heap, desc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, &h.hudMask);
                if (FAILED(hr))
                    return hr;
                rtv.Format = DXGI_FORMAT_R8_UINT;
                device->CreateRenderTargetView(h.hudMask.Get(), &rtv,
                    offset(historyRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                        historyRtvStride_, kHistoryColorRtvs + i));
                h.motionMag.Reset();
                desc = textureDesc(rec.width, rec.height, DXGI_FORMAT_R16_FLOAT,
                    D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
                hr = createTexture(device, heap, desc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, &h.motionMag);
                if (FAILED(hr))
                    return hr;
                rtv.Format = DXGI_FORMAT_R16_FLOAT;
                device->CreateRenderTargetView(h.motionMag.Get(), &rtv,
                    offset(historyRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                        historyRtvStride_, kHistoryColorRtvs + level_targets::kSlotsPerView + i));
            }
        }
        // Commit metadata only after every slot succeeded so a mid-loop OOM
        // cannot satisfy the early-return check with null slot resources.
        for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
        {
            HistoryTarget& h = history_[v][i];
            h.width = rec.width;
            h.height = rec.height;
            h.generation = rec.generation;
            h.owner = static_cast<int>(rec.viewId);
            h.inFlight = false;
            h.contentsValid = false;
            h.fence = 0;
        }
        return S_OK;
    }

    // N8 M1 1E: compile the temporal resolve shader and create its root
    // signature, resolve and scene-copy pipelines, and the per-frame SRV
    // heap. Created once; reset only at idle.
    HRESULT ensureTemporal(ID3D12Device* device)
    {
        if (temporalPsoResolve_)
            return S_OK;
        // Lead item 74 C: strict native resolves in the display domain. Fixed per run.
        temporalDisplay_ = r5_audit::nativeOnlyRequested() && gradePresentEnabled() &&
            !legacyN7Mode() && !postTraceTestEnabled();
        std::string temporalSource(level_temporal_shader::source);
        if (temporalDisplay_)
            temporalSource = "#define R5_TAA_DISPLAY\n" + std::string(level_r4_aces_shader::source) + temporalSource;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(temporalSource.data(),
            temporalSource.size(),
            "level_temporal_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &temporalVs_, &errors);
        if (FAILED(hr) || !temporalVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(temporalSource.data(),
            temporalSource.size(),
            "level_temporal_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &temporalPs_, &errors);
        if (FAILED(hr) || !temporalPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = kTemporalSrvsPerSlot;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = temporalDisplay_ ? 16 : 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&temporalRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        // A separate table for each in-flight native frame slot.
        heap.NumDescriptors = kNativeFrameSlots * kTemporalSrvsPerSlot;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&temporalSrvHeap_));
        if (FAILED(hr))
            return hr;
        temporalSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (temporalSrvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = temporalRoot_.Get();
        desc.VS.pShaderBytecode = temporalVs_->GetBufferPointer();
        desc.VS.BytecodeLength = temporalVs_->GetBufferSize();
        desc.PS.pShaderBytecode = temporalPs_->GetBufferPointer();
        desc.PS.BytecodeLength = temporalPs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 3;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.RTVFormats[1] = DXGI_FORMAT_R8_UINT;
        desc.RTVFormats[2] = DXGI_FORMAT_R16_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&temporalPsoResolve_));
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3DBlob> copyPs;
        errors.Reset();
        hr = r5_shader::compile(temporalSource.data(),
            temporalSource.size(),
            "level_temporal_shader.h", nullptr, nullptr, "PSCopy", "ps_5_0",
            flags, 0, &copyPs, &errors);
        if (FAILED(hr) || !copyPs)
            return FAILED(hr) ? hr : E_FAIL;
        desc.PS.pShaderBytecode = copyPs->GetBufferPointer();
        desc.PS.BytecodeLength = copyPs->GetBufferSize();
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = colorFormat();
        desc.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
        desc.RTVFormats[2] = DXGI_FORMAT_UNKNOWN;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&temporalPsoCopy_));
        if (FAILED(hr))
            return hr;
        return S_OK;
    }

    // N8 M1 1E: resolve the main view into its current FP16 history slot,
    // then present the resolved colour back into the RGBA8 scene target
    // (copyToOutput copies that target to the swapchain). Deliberate
    // failures at record time: a jitter phase whose offset does not match
    // the record, and history from another generation, both fail closed
    // instead of blending. The same draw writes both colour and the HUD
    // mask, so they share the slot's validity and fence. Warm-up frames
    // skip the present copy, keeping the first frame bit-exact.
    HRESULT recordTemporal(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        slot.targets[0].gradeCas = 0.f;
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr)
            return S_OK;
        const level_frame::Record& rec = mainView->frameRecord;
        if (rec.historySlot >= level_targets::kSlotsPerView ||
            rec.viewId != level_frame::ViewId::Main)
            return R5_UNEXPECTED;
        if (!level_frame::temporalResolveEnabled(rec))
        {
            // AA-off presents current colour directly and never reuses history.
            for (HistoryTarget& h : history_[0])
            {
                h.contentsValid = false;
                h.jitterPixels = {};
            }
            frameRow("LEVELCAS %u %u main intensity=%.3f applied=0", mainView->frame, mainView->play, mainView->cas);
            return S_OK;
        }
        float expectedX = 0.f, expectedY = 0.f;
        level_frame::jitterOffset(rec.jitterPhase, rec.jitterPeriod,
            expectedX, expectedY);
        if (std::fabs(expectedX - rec.jitterX) > 1e-6f ||
            std::fabs(expectedY - rec.jitterY) > 1e-6f)
            return E_INVALIDARG; // temporal_wrong_jitter_phase, at record time
        Target& main = slot.targets[0];
        if (!main.color || !main.velocity || !main.id)
            return R5_UNEXPECTED;
        HistoryTarget& histCur = history_[0][rec.historySlot];
        const uint32_t prevSlot =
            (rec.historySlot + level_targets::kSlotsPerView - 1) %
            level_targets::kSlotsPerView;
        HistoryTarget& histPrev = history_[0][prevSlot];
        if (!histCur.color || !histPrev.color || !histCur.hudMask || !histPrev.hudMask ||
            !histCur.motionMag || !histPrev.motionMag ||
            histCur.generation != rec.generation ||
            histPrev.generation != rec.generation)
            return R5_UNEXPECTED; // temporal_stale_history, at record time
        const bool useHistory = rec.historyValid && histPrev.contentsValid;
        frameRow("LEVELHIST %u %u main use=%u seq=%u contents=%u", mainView->frame, mainView->play,
            useHistory ? 1u : 0u, rec.historyValid ? 1u : 0u, histPrev.contentsValid ? 1u : 0u);
        const bool hasDepthSrv = main.depth != nullptr && main.depthTypeless;
        HRESULT hr = ensureTemporal(device);
        if (FAILED(hr))
            return hr;

        const D3D12_CPU_DESCRIPTOR_HANDLE srvBase = offset(
            temporalSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
            temporalSrvStride_, slotIndex * kTemporalSrvsPerSlot);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        srv.Format = colorFormat();
        device->CreateShaderResourceView(main.color.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 0));
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        device->CreateShaderResourceView(histPrev.color.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 1));
        srv.Format = DXGI_FORMAT_R16G16_FLOAT;
        device->CreateShaderResourceView(main.velocity.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 2));
        srv.Format = DXGI_FORMAT_R32_UINT;
        device->CreateShaderResourceView(main.id.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 3));
        srv.Format = DXGI_FORMAT_R8_UINT;
        device->CreateShaderResourceView(histPrev.hudMask.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 4));
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        device->CreateShaderResourceView(histCur.color.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 5));
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        device->CreateShaderResourceView(hasDepthSrv ? main.depth.Get() : nullptr, &srv,
            offset(srvBase, temporalSrvStride_, 6));
        srv.Format = DXGI_FORMAT_R16_FLOAT;
        device->CreateShaderResourceView(histPrev.motionMag.Get(), &srv,
            offset(srvBase, temporalSrvStride_, 7));

        const level_temporal::Jitter currentJitter{rec.jitterX, rec.jitterY};
        // Camera and world object writers use the previous main projection.
        // Match that predecessor to the colour slot before compensating.
        const level_temporal::Jitter* previousJitter = nullptr;
        if (useHistory && mainView->deferred && mainView->motion.hasPrevious &&
            rec.frame > 0 && histPrev.frame == rec.frame - 1)
            previousJitter = &histPrev.jitterPixels;
        const auto worldJitterDelta = level_temporal::jitterDeltaNdc(
            currentJitter, previousJitter, rec.width, rec.height);

        struct Constants
        {
            float historyWeight;
            uint32_t historyValid;
            uint32_t width;
            uint32_t height;
            level_temporal::Jitter worldJitterDeltaNdc;
            uint32_t depthValid;
            float casIntensity;
            // Display-domain resolve only (first 8 dwords are the shared part).
            float exposureScale;
            uint32_t mainAces;
            float gradeExposure;
            float gradeSaturation;
            float gradeColor[3];
            float pad;
        };
        static_assert(sizeof(Constants) == 64);
        // Lead item 69: native-only sharpens in the grade, on display values.
        // Hybrid and runs without the grade keep CAS in the copy below.
        if (mainView->cas > 0.f && r5_audit::nativeOnlyRequested() && gradePresentEnabled() &&
            !legacyN7Mode() && !postTraceTestEnabled())
            slot.targets[0].gradeCas = mainView->cas;
        Constants constants{level_temporal::kHistoryWeight,
            useHistory ? 1u : (rec.cameraCut && temporalDisplay_ ? 2u : 0u), rec.width, rec.height, worldJitterDelta,
            hasDepthSrv ? 1u : 0u, slot.targets[0].gradeCas > 0.f ? 0.f : mainView->cas};
        if (temporalDisplay_)
        {
            // The same selection recordGrade makes for this frame.
            const Target& main = slot.targets[0];
            const auto& grade = main.gradeMainAces && mainParityFor(*mainView) ?
                mainView->mainParity->grade : mainView->postBloom.grade;
            constants.exposureScale = main.gradeExposureScale;
            constants.mainAces = main.gradeMainAces ? 1u : 0u;
            constants.gradeExposure = main.gradeMainAces ?
                level_post_bloom::displayCurveExposure(grade) : grade.exposure;
            constants.gradeSaturation = grade.saturation;
            std::copy(grade.color.begin(), grade.color.end(), constants.gradeColor);
        }
        frameRow("LEVELCAS %u %u main intensity=%.3f applied=%u stage=%s", mainView->frame, mainView->play, mainView->cas,
            mainView->cas > 0.f ? 1u : 0u, slot.targets[0].gradeCas > 0.f ? "display" : "linear");

        static const bool historyFault = exactToken(L"-level_pip_hfault");
        if (historyFault && useHistory && findView(true))
        {
            Target& pip = slot.targets[1];
            if (!pip.color || pip.color->GetDesc().Format != histPrev.color->GetDesc().Format ||
                pip.color->GetDesc().Width != histPrev.color->GetDesc().Width ||
                pip.color->GetDesc().Height != histPrev.color->GetDesc().Height)
                return R5_UNEXPECTED; // the negative must not silently do nothing
            D3D12_RESOURCE_BARRIER copy[2]{
                transition(pip.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
                transition(histPrev.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST)};
            list->ResourceBarrier(2, copy);
            list->CopyResource(histPrev.color.Get(), pip.color.Get());
            for (auto& barrier : copy)
                std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            list->ResourceBarrier(2, copy);
            coverageRow("R5HISTFAULT %u %u pip_into_main_history", mainView->frame, mainView->play);
        }

        D3D12_RESOURCE_BARRIER toSrv[7]{};
        UINT toSrvCount = 0;
        toSrv[toSrvCount++] = transition(main.id.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        toSrv[toSrvCount++] = transition(histPrev.hudMask.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        toSrv[toSrvCount++] = transition(main.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        toSrv[toSrvCount++] = transition(main.velocity.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        toSrv[toSrvCount++] = transition(histPrev.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        toSrv[toSrvCount++] = transition(histPrev.motionMag.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if (hasDepthSrv)
        {
            toSrv[toSrvCount++] = transition(main.depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        list->ResourceBarrier(toSrvCount, toSrv);
        ID3D12DescriptorHeap* heaps[] = { temporalSrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(temporalRoot_.Get());
        list->SetPipelineState(temporalPsoResolve_.Get());
        list->SetGraphicsRoot32BitConstants(0, temporalDisplay_ ? 16 : 8, &constants, 0);
        D3D12_GPU_DESCRIPTOR_HANDLE resolveTable =
            temporalSrvHeap_->GetGPUDescriptorHandleForHeapStart();
        resolveTable.ptr += static_cast<UINT64>(temporalSrvStride_) *
            slotIndex * kTemporalSrvsPerSlot;
        list->SetGraphicsRootDescriptorTable(1, resolveTable);
        const auto historyRtvs = historyRtvHeap_->GetCPUDescriptorHandleForHeapStart();
        const D3D12_CPU_DESCRIPTOR_HANDLE histRtvs[] = {
            offset(historyRtvs, historyRtvStride_,
                level_targets::historyDescriptorIndex(rec.viewId, rec.historySlot)),
            offset(historyRtvs, historyRtvStride_, kHistoryColorRtvs + rec.historySlot),
            offset(historyRtvs, historyRtvStride_,
                kHistoryColorRtvs + level_targets::kSlotsPerView + rec.historySlot),
        };
        list->OMSetRenderTargets(_countof(histRtvs), histRtvs, FALSE, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(rec.width);
        viewport.Height = static_cast<float>(rec.height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(rec.width), static_cast<LONG>(rec.height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        histCur.frame = rec.frame;
        histCur.jitterPixels = currentJitter;
        histCur.contentsValid = true;

        D3D12_RESOURCE_BARRIER afterResolve[8]{};
        UINT afterCount = 0;
        for (UINT i = 0; i < toSrvCount; ++i)
        {
            afterResolve[afterCount] = toSrv[i];
            std::swap(afterResolve[afterCount].Transition.StateBefore,
                afterResolve[afterCount].Transition.StateAfter);
            ++afterCount;
        }
        afterResolve[afterCount++] = transition(histCur.color.Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(afterCount, afterResolve);
        // A warm-up resolve equals the current colour, so the copy changes
        // nothing there unless CAS is on.
        if (useHistory || (mainView->cas > 0.f && !temporalDisplay_))
        {
            list->SetPipelineState(temporalPsoCopy_.Get());
            const D3D12_CPU_DESCRIPTOR_HANDLE colorRtv = offset(
                slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
                slot.rtvStride, 1);
            list->OMSetRenderTargets(1, &colorRtv, FALSE, nullptr);
            list->DrawInstanced(3, 1, 0, 0);
        }
        D3D12_RESOURCE_BARRIER restoreHist = transition(histCur.color.Get(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &restoreHist);
        return S_OK;
    }

    // N8 M1 fix F2: compile the exposure reduction shader, root, PSO
    // and per-frame-slot SRV/RTV heaps (one Scene SRV and one 64x64
    // scratch RTV per frame slot). Created once; reset only at idle.
    HRESULT ensureExposure(ID3D12Device* device)
    {
        if (exposurePso_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_exposure_shader::source,
            sizeof(level_exposure_shader::source) - 1,
            "level_exposure_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &exposureVs_, &errors);
        if (FAILED(hr) || !exposureVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_exposure_shader::source,
            sizeof(level_exposure_shader::source) - 1,
            "level_exposure_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &exposurePs_, &errors);
        if (FAILED(hr) || !exposurePs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&exposureRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = kNativeFrameSlots;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&exposureSrvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&exposureRtvHeap_));
        if (FAILED(hr))
            return hr;
        exposureSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        exposureRtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        if (exposureSrvStride_ == 0 || exposureRtvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = exposureRoot_.Get();
        desc.VS.pShaderBytecode = exposureVs_->GetBufferPointer();
        desc.VS.BytecodeLength = exposureVs_->GetBufferSize();
        desc.PS.pShaderBytecode = exposurePs_->GetBufferPointer();
        desc.PS.BytecodeLength = exposurePs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&exposurePso_));
        return FAILED(hr) ? hr : (exposurePso_ ? S_OK : E_FAIL);
    }

    // N8 M1 fix F2: reduce the main view's FP16 Scene plane to a 64x64
    // luminance grid in this frame slot's scratch and copy it to the
    // slot's readback. Runs every deferred main frame; the fold happens
    // after the submission fence retires (foldExposure in record()).
    HRESULT recordExposureReduction(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr || !mainView->deferred)
            return S_OK;
        Target& main = slot.targets[0];
        ID3D12Resource* sceneTex = main.light.texture(LightTargets::Plane::Scene);
        if (!sceneTex ||
            sceneTex->GetDesc().Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
            sceneTex->GetDesc().Width != mainView->width ||
            sceneTex->GetDesc().Height != mainView->height)
            return R5_UNEXPECTED; // exposure_scene_not_fp16, at record time
        ExposureSlot& entry = exposureSlots_[slotIndex];
        if (entry.valid && !entry.folded)
            return R5_UNEXPECTED; // exposure_ring_overwrite, at record time
        HRESULT hr = ensureExposure(device);
        if (FAILED(hr))
            return hr;
        if (!entry.scratch)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            const D3D12_RESOURCE_DESC desc = textureDesc(64, 64,
                DXGI_FORMAT_R16G16B16A16_FLOAT,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, &entry.scratch);
            if (FAILED(hr))
                return hr;
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(entry.scratch.Get(), &rtv,
                offset(exposureRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    exposureRtvStride_, slotIndex));
            UINT rows = 0;
            UINT64 bytes = 0;
            hr = footprint(device, desc, entry.footprint, rows, bytes);
            if (FAILED(hr))
                return hr;
            hr = createBuffer(device, bytes, D3D12_HEAP_TYPE_READBACK,
                D3D12_RESOURCE_STATE_COPY_DEST, &entry.readback);
            if (FAILED(hr))
                return hr;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(sceneTex, &srv,
            offset(exposureSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
                exposureSrvStride_, slotIndex));

        struct Constants
        {
            uint32_t width;
            uint32_t height;
            float pad[6];
        };
        static_assert(sizeof(Constants) == 32);
        Constants constants{};
        constants.width = mainView->width;
        constants.height = mainView->height;
        // prevScale for tonemap_high, under the same fixed frame lag as the
        // applied scale: the latest retired fold depends on GPU timing, so it
        // would make the measured luminance differ between identical runs.
        float prevScale = 1.f, prevMeasured = 0.f, prevAdapted = 0.f;
        std::uint32_t prevFrame = 0, prevGeneration = 0;
        appliedExposure(*mainView, prevScale, prevFrame, prevGeneration, prevMeasured, prevAdapted);
        constants.pad[0] = prevScale;

        D3D12_RESOURCE_BARRIER toSrv = transition(sceneTex,
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
        ID3D12DescriptorHeap* heaps[] = { exposureSrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(exposureRoot_.Get());
        list->SetPipelineState(exposurePso_.Get());
        list->SetGraphicsRoot32BitConstants(0, 8, &constants, 0);
        D3D12_GPU_DESCRIPTOR_HANDLE table =
            exposureSrvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += static_cast<UINT64>(exposureSrvStride_) * slotIndex;
        list->SetGraphicsRootDescriptorTable(1, table);
        const D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv = offset(
            exposureRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
            exposureRtvStride_, slotIndex);
        list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.Width = 64.f;
        viewport.Height = 64.f;
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0, 64, 64 };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        D3D12_RESOURCE_BARRIER toCopy[2] = {
            transition(sceneTex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET),
            transition(entry.scratch.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE),
        };
        list->ResourceBarrier(2, toCopy);
        copyToReadback(list, entry.readback.Get(), entry.footprint,
            entry.scratch.Get());
        D3D12_RESOURCE_BARRIER back = transition(entry.scratch.Get(),
            D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &back);
        entry.frame = mainView->frameRecord.frame;
        entry.generation = mainView->frameRecord.exposureGeneration;
        entry.inputs = liveExposureInputs(*mainView);
        entry.fence = 0;
        entry.valid = true;
        entry.folded = false;
        return S_OK;
    }

    static level_exposure::LiveInputs liveExposureInputs(const level_view::View& view)
    {
        if (view.exposureInputs.enabled() && !view.pip && view.deferred &&
            gradePresentEnabled() && !legacyN7Mode() && !postTraceTestEnabled() &&
            r5_reticle::lensTraceMode() == 0 && !postDofFixtureEnabled())
            return view.exposureInputs;
        return {};
    }

    // Generation-safe applied exposure for one presenting frame: the
    // latest fold only counts when its exposure generation matches the frame's
    // and its source frame is not after it. Otherwise unity, source 0.
    bool appliedExposure(const level_view::View& mainView, float& scale,
        std::uint32_t& sourceFrame, std::uint32_t& sourceGeneration,
        float& measured, float& adapted, level_exposure::FoldTiming* timing = nullptr) const
    {
        if (timing)
            *timing = {};
        sourceFrame = 0;
        sourceGeneration = mainView.frameRecord.exposureGeneration;
        measured = 0.f;
        adapted = 0.f;
        scale = 1.f;
        // Fixed lag of one frame-slot ring: the fold for frame N is
        // guaranteed retired by present N+3 (that slot's fence is
        // waited before reuse), so the applied fold is the same in
        // sparse and dense sampled runs. A latest-retired rule made
        // the applied scale depend on sample waits.
        const std::uint32_t cur = static_cast<std::uint32_t>(
            mainView.frameRecord.frame);
        if (cur < kNativeFrameSlots)
            return false;
        const std::uint32_t latest = cur - kNativeFrameSlots;
        const ExposureFold* best = level_exposure::latestFold(
            recentExposureFolds_, sourceGeneration, latest);
        if (best == nullptr)
            return false;
        sourceFrame = best->frame;
        measured = best->measured;
        adapted = best->adapted;
        scale = best->scale;
        if (timing)
            *timing = best->timing;
        return true;
    }

    // N8 M1 fix F2: fold retired reductions into the main exposure
    // history, oldest frame first. An exposure generation change resets
    // the history (first frame snaps again); PiP never folds.
    void foldExposure(UINT64 completedFence)
    {
        unsigned order[kNativeFrameSlots];
        unsigned count = 0;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            const ExposureSlot& entry = exposureSlots_[i];
            if (entry.valid && !entry.folded && entry.fence != 0 &&
                entry.fence <= completedFence)
                order[count++] = i;
        }
        for (unsigned a = 0; a < count; ++a)
            for (unsigned b = a + 1; b < count; ++b)
                if (exposureSlots_[order[b]].frame < exposureSlots_[order[a]].frame)
                {
                    const unsigned swap = order[a];
                    order[a] = order[b];
                    order[b] = swap;
                }
        for (unsigned k = 0; k < count; ++k)
        {
            ExposureSlot& entry = exposureSlots_[order[k]];
            // A fold from a dead generation never touches adapted state.
            if (entry.generation < exposureHistory_.generation())
            {
                entry.folded = true;
                continue;
            }
            void* data = nullptr;
            const D3D12_RANGE full{ 0, static_cast<SIZE_T>(
                entry.footprint.RowPitch) * 64u };
            if (FAILED(entry.readback->Map(0, &full, &data)) || data == nullptr)
                continue;
            std::vector<float> luminance;
            luminance.reserve(64u * 64u);
            const std::uint8_t* base = static_cast<const std::uint8_t*>(data);
            for (unsigned y = 0; y < 64u; ++y)
            {
                const std::uint8_t* row =
                    base + static_cast<std::size_t>(y) * entry.footprint.RowPitch;
                for (unsigned x = 0; x < 64u; ++x)
                {
                    std::uint16_t half[4];
                    std::memcpy(half, row + static_cast<std::size_t>(x) * 8u,
                        sizeof half);
                    luminance.push_back(halfToFloat(half[0]));
                }
            }
            const D3D12_RANGE empty{ 0, 0 };
            entry.readback->Unmap(0, &empty);
            const float measured = level_exposure::arithmeticMean(
                luminance.data(), luminance.size());
            float scale = 1.f;
            level_exposure::FoldTiming timing{};
            std::string error;
            if (exposureHistory_.fold(entry.frame, entry.generation, measured, true,
                    entry.inputs, scale, timing, error))
            {
                exposureScale_[0] = scale;
                lastExposureFold_.frame = entry.frame;
                lastExposureFold_.generation = entry.generation;
                lastExposureFold_.measured = measured;
                lastExposureFold_.adapted = exposureHistory_.adapted();
                lastExposureFold_.scale = scale;
                lastExposureFold_.timing = timing;
                lastExposureFold_.valid = true;
                recentExposureFolds_.push_back(lastExposureFold_);
                // Diagnostic: every fold, so two runs can be compared fold by fold.
                static const bool trace = exactToken(L"-r5_exposure_trace");
                if (trace)
                {
                    char row[192];
                    std::snprintf(row, sizeof(row),
                        "EXPFOLD frame=%u generation=%u measured=%a adapted=%a dt=%a device_dt=%u reset=%u\n",
                        entry.frame, entry.generation, double(measured), double(lastExposureFold_.adapted),
                        double(timing.dt), unsigned(timing.usedDeviceDt), unsigned(timing.startupReset));
                    exposureFoldTrace_ += row;
                }
                if (recentExposureFolds_.size() > 16)
                    recentExposureFolds_.erase(recentExposureFolds_.begin());
            }
            entry.folded = true;
        }
    }

    // N8 M1 1F: compile the PiP spatial resolve shader and create its
    // root signature, PSO and per-frame-slot descriptor heaps (one PiP
    // colour SRV and one scope RTV per frame slot). Once; idle reset.
    HRESULT ensurePip(ID3D12Device* device)
    {
        if (pipPso_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_pip_shader::source,
            sizeof(level_pip_shader::source) - 1,
            "level_pip_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &pipVs_, &errors);
        if (FAILED(hr) || !pipVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_pip_shader::source,
            sizeof(level_pip_shader::source) - 1,
            "level_pip_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &pipPs_, &errors);
        if (FAILED(hr) || !pipPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ShaderRegister = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 1;
        rootDesc.pStaticSamplers = &sampler;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&pipRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = kNativeFrameSlots;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipSrvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipRtvHeap_));
        if (FAILED(hr))
            return hr;
        pipSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        pipRtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        if (pipSrvStride_ == 0 || pipRtvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = pipRoot_.Get();
        desc.VS.pShaderBytecode = pipVs_->GetBufferPointer();
        desc.VS.BytecodeLength = pipVs_->GetBufferSize();
        desc.PS.pShaderBytecode = pipPs_->GetBufferPointer();
        desc.PS.BytecodeLength = pipPs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = colorFormat();
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pipPso_));
        return FAILED(hr) ? hr : (pipPso_ ? S_OK : E_FAIL);
    }

    // N8 M1 1F: fill the PiP scope target from this frame's PiP colour.
    // Equal sizes copy; differing sizes run the spatial resolve with the
    // full source rect (the bridge carries no scissor rect yet, so the
    // contract's clamped bounds are the whole image — the deliberate
    // failure stays the CPU-pinned pip_bad_sampling_bounds until a rect
    // producer exists). Direct mode is deferred with its tight-lens
    // state. The scope target is fully overwritten every PiP frame, so
    // re-entry after exit starts clean by construction.
    HRESULT recordPipResolve(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        const level_view::View* pipView = findView(true);
        if (pipView == nullptr)
            return S_OK;
        const level_view::View* mainView = findView(false);
        Target& pip = slot.targets[1];
        if (!pip.color)
            return R5_UNEXPECTED;
        const UINT dstWidth = mainView ? mainView->width : pipView->width;
        const UINT dstHeight = mainView ? mainView->height : pipView->height;
        HRESULT hr = ensurePip(device);
        if (FAILED(hr))
            return hr;
        if (!pip.scope || pip.scopeWidth != dstWidth ||
            pip.scopeHeight != dstHeight)
        {
            pip.scope.Reset();
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = colorFormat();
            const D3D12_RESOURCE_DESC desc = textureDesc(dstWidth, dstHeight,
                colorFormat(),
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, &pip.scope);
            if (FAILED(hr))
                return hr;
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = colorFormat();
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(pip.scope.Get(), &rtv,
                offset(pipRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    pipRtvStride_, slotIndex));
            pip.scopeWidth = dstWidth;
            pip.scopeHeight = dstHeight;
            pip.scopeValid = false;
            UINT srows = 0;
            UINT64 sbytes = 0;
            hr = footprint(device, desc, pip.scopeFootprint, srows, sbytes);
            if (FAILED(hr) || srows != dstHeight)
                return FAILED(hr) ? hr : R5_UNEXPECTED;
            hr = ensureReadbackBpp(device, pip.scopeFootprint,
                pip.scopeReadback, gradePresentEnabled() ? 8 : 4);
            if (FAILED(hr))
                return hr;
        }
        // Bounds are validated before ANY branch, Copy included:
        // an active sampling rect that does not fit the source
        // fails closed instead of being silently ignored.
        if (pipView->pipSampling.active &&
            !level_pip::validRect(pipView->pipSampling.bounds,
                static_cast<int>(pipView->width),
                static_cast<int>(pipView->height)))
            return E_INVALIDARG; // pip_bad_sampling_bounds, at record time
        const level_pip::Mode mode = level_pip::chooseMode(
            static_cast<int>(pipView->width), static_cast<int>(pipView->height),
            static_cast<int>(dstWidth), static_cast<int>(dstHeight), false);
        if (mode == level_pip::Mode::Copy)
        {
            D3D12_RESOURCE_BARRIER toCopy[2] = {
                transition(pip.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_COPY_SOURCE),
                transition(pip.scope.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_COPY_DEST),
            };
            list->ResourceBarrier(2, toCopy);
            copyTexture(list, pip.scope.Get(), pip.color.Get());
            D3D12_RESOURCE_BARRIER back[2] = {
                transition(pip.color.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                    D3D12_RESOURCE_STATE_RENDER_TARGET),
                transition(pip.scope.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                    D3D12_RESOURCE_STATE_RENDER_TARGET),
            };
            list->ResourceBarrier(2, back);
        }
        else
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = colorFormat();
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(pip.color.Get(), &srv,
                offset(pipSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    pipSrvStride_, slotIndex));
            struct Constants
            {
                float invDstWidth;
                float invDstHeight;
                float rectX;
                float rectY;
                float rectW;
                float rectH;
                float pad0;
                float pad1;
            };
            static_assert(sizeof(Constants) == 32);
            Constants constants{};
            constants.invDstWidth = 1.f / static_cast<float>(dstWidth);
            constants.invDstHeight = 1.f / static_cast<float>(dstHeight);
            // Rest-of-M1: sampling bounds from the PiP view's packet
            // (the render's own scissor rect, in source pixels). An
            // active packet outside the source fails at record time
            // (the GPU form of pip_bad_sampling_bounds); inactive
            // keeps the whole source, exactly as before.
            if (pipView->pipSampling.active)
            {
                const level_pip::Rect& bounds = pipView->pipSampling.bounds;
                if (!level_pip::validRect(bounds,
                        static_cast<int>(pipView->width),
                        static_cast<int>(pipView->height)))
                    return E_INVALIDARG;
                constants.rectX = static_cast<float>(bounds.x) /
                    static_cast<float>(pipView->width);
                constants.rectY = static_cast<float>(bounds.y) /
                    static_cast<float>(pipView->height);
                constants.rectW = static_cast<float>(bounds.width) /
                    static_cast<float>(pipView->width);
                constants.rectH = static_cast<float>(bounds.height) /
                    static_cast<float>(pipView->height);
            }
            else
            {
                constants.rectX = 0.f;
                constants.rectY = 0.f;
                constants.rectW = 1.f;
                constants.rectH = 1.f;
            }
            D3D12_RESOURCE_BARRIER toSrv = transition(pip.color.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toSrv);
            ID3D12DescriptorHeap* heaps[] = { pipSrvHeap_.Get() };
            list->SetDescriptorHeaps(1, heaps);
            list->SetGraphicsRootSignature(pipRoot_.Get());
            list->SetPipelineState(pipPso_.Get());
            list->SetGraphicsRoot32BitConstants(0, 8, &constants, 0);
            D3D12_GPU_DESCRIPTOR_HANDLE table =
                pipSrvHeap_->GetGPUDescriptorHandleForHeapStart();
            table.ptr += static_cast<UINT64>(pipSrvStride_) * slotIndex;
            list->SetGraphicsRootDescriptorTable(1, table);
            const D3D12_CPU_DESCRIPTOR_HANDLE scopeRtv = offset(
                pipRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                pipRtvStride_, slotIndex);
            list->OMSetRenderTargets(1, &scopeRtv, FALSE, nullptr);
            D3D12_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(dstWidth);
            viewport.Height = static_cast<float>(dstHeight);
            viewport.MaxDepth = 1.f;
            list->RSSetViewports(1, &viewport);
            const D3D12_RECT scissor = { 0, 0,
                static_cast<LONG>(dstWidth), static_cast<LONG>(dstHeight) };
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->DrawInstanced(3, 1, 0, 0);
            D3D12_RESOURCE_BARRIER back = transition(pip.color.Get(),
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &back);
        }
        pip.scopeValid = true;
        return S_OK;
    }

    // N8 M1 1G: compile the lens composite shader and create its root
    // signature, PSO and per-frame-slot heaps (scene + scope SRVs, one
    // scratch RTV per slot). Once; idle reset.
    HRESULT ensureLens(ID3D12Device* device)
    {
        if (lensPso_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_lens_shader::source,
            sizeof(level_lens_shader::source) - 1,
            "level_lens_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &lensVs_, &errors);
        if (FAILED(hr) || !lensVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_lens_shader::source,
            sizeof(level_lens_shader::source) - 1,
            "level_lens_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &lensPs_, &errors);
        if (FAILED(hr) || !lensPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 2;
        srvRange.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&lensRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = kNativeFrameSlots * 2;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&lensSrvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        heap.NumDescriptors = kNativeFrameSlots;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&lensRtvHeap_));
        if (FAILED(hr))
            return hr;
        lensSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        lensRtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        if (lensSrvStride_ == 0 || lensRtvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = lensRoot_.Get();
        desc.VS.pShaderBytecode = lensVs_->GetBufferPointer();
        desc.VS.BytecodeLength = lensVs_->GetBufferSize();
        desc.PS.pShaderBytecode = lensPs_->GetBufferPointer();
        desc.PS.BytecodeLength = lensPs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = colorFormat();
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&lensPso_));
        return FAILED(hr) ? hr : (lensPso_ ? S_OK : E_FAIL);
    }

    // N8 M1 1G: composite the scope colour into the main view through
    // the lens circle, after the temporal resolve and the PiP resolve.
    // Runs only on PiP frames with a valid scope target at main size:
    // ordinary play is untouched. Rest-of-M1: the circle and eyecup
    // shade come from the PiP view's lens packet (the bridge producer
    // projects the real lens discs); hands shade with the surround. An
    // invalid active packet fails at record time (lens_bad_circle),
    // never blends.
    HRESULT recordLens(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        const level_view::View* pipView = findView(true);
        const level_view::View* mainView = findView(false);
        if (pipView == nullptr || mainView == nullptr)
            return S_OK;
        // Skip the legacy projected-circle paint when the reticle pass has
        // eligible draws with the available resolved PiP scope.
        const bool hasResolvedPipScope = slot.targets[1].scopeValid &&
            slot.targets[1].scope && pipView->width > 0 && pipView->height > 0;
        if (mainView->reticle.active &&
            r5_reticle::hasEligibleReticleDraws(mainView->reticle, hasResolvedPipScope))
            return S_OK;
        Target& main = slot.targets[0];
        Target& pip = slot.targets[1];
        if (!pip.scopeValid || !pip.scope || !main.color ||
            pip.scopeWidth != mainView->width ||
            pip.scopeHeight != mainView->height)
            return S_OK;
        // Rest-of-M1: the circle comes from the PiP view's lens packet
        // (producer-projected discs, scissor-rect fallback). An
        // inactive packet means no lens composite this frame; an
        // active but invalid one fails at record time.
        if (!pipView->lens.active)
            return S_OK;
        if (!level_lens::validPacket(pipView->lens))
            return E_INVALIDARG; // lens_bad_circle, at record time
        const level_lens::Circle& circle = pipView->lens.circle;
        HRESULT hr = ensureLens(device);
        if (FAILED(hr))
            return hr;
        if (!main.lensScratch || main.lensWidth != mainView->width ||
            main.lensHeight != mainView->height)
        {
            main.lensScratch.Reset();
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = colorFormat();
            const D3D12_RESOURCE_DESC desc = textureDesc(mainView->width,
                mainView->height, colorFormat(),
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, &main.lensScratch);
            if (FAILED(hr))
                return hr;
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = colorFormat();
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(main.lensScratch.Get(), &rtv,
                offset(lensRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    lensRtvStride_, slotIndex));
            main.lensWidth = mainView->width;
            main.lensHeight = mainView->height;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE srvBase = offset(
            lensSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
            lensSrvStride_, slotIndex * 2);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = colorFormat();
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(main.color.Get(), &srv, srvBase);
        device->CreateShaderResourceView(pip.scope.Get(), &srv,
            offset(srvBase, lensSrvStride_, 1));
        struct Constants
        {
            float centerX;
            float centerY;
            float radius;
            float feather;
            float aspect;
            float eyecupShade;
            float invWidth;
            float invHeight;
        };
        static_assert(sizeof(Constants) == 32);
        Constants constants{};
        constants.centerX = circle.centerX;
        constants.centerY = circle.centerY;
        constants.radius = circle.radius;
        constants.feather = circle.feather;
        constants.aspect = static_cast<float>(mainView->width) /
            static_cast<float>(mainView->height);
        constants.eyecupShade = pipView->lens.eyecupShade;
        constants.invWidth = 1.f / static_cast<float>(mainView->width);
        constants.invHeight = 1.f / static_cast<float>(mainView->height);

        D3D12_RESOURCE_BARRIER toSrv[2] = {
            transition(main.color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            transition(pip.scope.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        };
        list->ResourceBarrier(2, toSrv);
        ID3D12DescriptorHeap* heaps[] = { lensSrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(lensRoot_.Get());
        list->SetPipelineState(lensPso_.Get());
        list->SetGraphicsRoot32BitConstants(0, 8, &constants, 0);
        D3D12_GPU_DESCRIPTOR_HANDLE table =
            lensSrvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += static_cast<UINT64>(lensSrvStride_) * slotIndex * 2;
        list->SetGraphicsRootDescriptorTable(1, table);
        const D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv = offset(
            lensRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
            lensRtvStride_, slotIndex);
        list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(mainView->width);
        viewport.Height = static_cast<float>(mainView->height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(mainView->width),
            static_cast<LONG>(mainView->height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        D3D12_RESOURCE_BARRIER toCopy[3] = {
            transition(main.color.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_COPY_DEST),
            transition(pip.scope.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET),
            transition(main.lensScratch.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE),
        };
        list->ResourceBarrier(3, toCopy);
        copyTexture(list, main.color.Get(), main.lensScratch.Get());
        D3D12_RESOURCE_BARRIER back[2] = {
            transition(main.color.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_RENDER_TARGET),
            transition(main.lensScratch.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET),
        };
        list->ResourceBarrier(2, back);
        return S_OK;
    }

    // Batch 3: true DX12 generic 3DSS reticle + glass composition pass into
    // main.color (FP16 working space post-lens, before recordPost / recordGrade).
    // Inactive streams and legacy mode are strict no-ops. Uses committed
    // pipSampling.bounds half-texel clamp when R4's tight clamp is absent, and
    // applies pipView->lens.circle mask so wrong-mask control (-lwm) affects
    // the real optical path.
    HRESULT recordReticle(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        reticle_.invalidateLensLayers(slotIndex);
        if (!reticle_.engineLog) {
            reticle_.engineLog = [](const char* text) {
                if (level_flare::sink)
                    level_flare::sink(text);
            };
        }
        reticle_.warmup(device);
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr || !mainView->reticle.active)
            return S_OK;
        std::string reticleErr;
        if (!level_reticle::validateStream(mainView->reticle, reticleErr))
            return E_INVALIDARG;
        Target& main = slot.targets[0];
        if (!main.color || !slot.rtvHeap)
            return S_OK;
        const level_view::View* pipView = findView(true);
        ID3D12Resource* pipScope = nullptr;
        UINT pipWidth = 0;
        UINT pipHeight = 0;
        level_pip::Sampling pipSampling{};
        level_lens::Packet lensPacket{};
        if (pipView != nullptr)
        {
            Target& pip = slot.targets[1];
            if (pip.scopeValid && pip.scope)
                pipScope = pip.scope.Get();
            pipWidth = pipView->width;
            pipHeight = pipView->height;
            pipSampling = pipView->pipSampling;
            lensPacket = pipView->lens;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE mainColorRtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, 1);
        // Negative control for the exposure check: the lens at exposure 1.
        static const bool exposureOne = exactToken(L"-level_lens_exposure_one");
        const float lensExposure = !lensInDisplay() ? 0.f : exposureOne ? 1.f : main.gradeExposureScale;
        D3D12_RESOURCE_BARRIER thermalBarriers[2]{};
        if (main.thermal.valid)
        {
            auto* position = main.light.texture(LightTargets::Plane::Position);
            auto* heat = main.thermal.image.Get();
            thermalBarriers[0] = transition(position, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            thermalBarriers[1] = transition(heat, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(2, thermalBarriers);
            reticle_.thermalInputs({position, heat, main.thermal.blur.Get()});
        }
        const HRESULT recorded = reticle_.record(device, list, slotIndex, colorFormat(),
            mainView->width, mainView->height,
            mainView->reticle, main.color.Get(), mainColorRtv,
            pipScope, pipWidth, pipHeight, pipSampling, lensPacket,
            lensExposure, scopeGrade(*mainView));
        if (main.thermal.valid)
        {
            reticle_.thermalInputs({});
            for (auto& barrier : thermalBarriers)
                std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            list->ResourceBarrier(2, thermalBarriers);
        }
        if (SUCCEEDED(recorded) && reticle_.lensDisplay(slotIndex))
            main.lensExposure = lensExposure;
        return recorded;
    }

    // Native-only: the lens glass terms and housing blend on display values, as R4.
    static bool lensInDisplay()
    {
        static const bool enabled = r5_audit::nativeOnlyRequested() && !exactToken(L"-level_lens_linear");
        return enabled;
    }

    HRESULT copyPostBlurTrace(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const BlurPass::Output& image, Readback& readback)
    {
        if (!image.resource)
            return R5_UNEXPECTED;
        D3D12_SUBRESOURCE_FOOTPRINT layout{};
        UINT rows = 0;
        UINT64 bytes = 0;
        const HRESULT layoutHr = footprint(device, image.resource->GetDesc(), layout, rows, bytes);
        if (FAILED(layoutHr) || rows != image.extent.height ||
            layout.Width != image.extent.width || layout.Format != BlurPass::kFormat)
            return FAILED(layoutHr) ? layoutHr : R5_UNEXPECTED;
        if (readback.resource && (readback.footprint.Width != layout.Width ||
            readback.footprint.Height != layout.Height || readback.footprint.RowPitch != layout.RowPitch))
            resetReadback(readback);
        const HRESULT hr = ensureReadbackBpp(device, layout, readback, 8);
        if (FAILED(hr))
            return hr;
        const auto toCopy = transition(image.resource, image.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &toCopy);
        copyToReadback(list, readback.resource.Get(), layout, image.resource);
        const auto back = transition(image.resource, D3D12_RESOURCE_STATE_COPY_SOURCE, image.state);
        list->ResourceBarrier(1, &back);
        return S_OK;
    }

    HRESULT recordPostShafts(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        if (!gradePresentEnabled() || legacyN7Mode())
            return S_OK;
        const auto* view = findView(false);
        if (!view)
            return S_OK;

        auto& main = slot.targets[0];
        main.shaftsTermActive = false;
        main.shaftsManowar = false;
        const auto& inputs = view->postShafts;
        if (inputs.manowarSelected && view->deferred && r5_audit::nativeOnlyRequested())
        {
            failedCall_ = "prepareManowarLive";
            if (const HRESULT hr = prepareManowarLive(device, slotIndex, main, *view, inputs); FAILED(hr))
                return hr;
        }
        else if (!inputs.manowarSelected)
        {
            // This slot has retired: give back ss_manowar's targets, and its double-height term.
            manowar_.releaseSlot(slotIndex);
            if (main.shaftsTerm && main.shaftsTerm->GetDesc().Height == UINT(view->height) * 2)
                main.shaftsTerm.Reset();
        }
        if (inputs.decision == level_post_shafts::Decision::manowar)
            return recordManowar(device, list, slotIndex, main, *view, inputs);
        if (inputs.decision != level_post_shafts::Decision::ogse)
        {
            main.postShaftsSkip = level_post_shafts::decisionName(inputs.decision);
            main.postShaftsFinalSkip = main.postShaftsSkip;
            return S_OK;
        }
        if (!view->deferred)
        {
            main.postShaftsSkip = "no_gbuffer";
            main.postShaftsFinalSkip = main.postShaftsSkip;
            return S_OK;
        }

        ShaftsPass::Image mask;
        HRESULT hr = postShafts_.recordMask(device, list, slotIndex, main.light,
            {view->width, view->height}, inputs.display, mask);
        if (FAILED(hr))
            return hr;
        const bool trace = postBlurTraceEnabled() && !view->directory.empty();
        if (trace)
        {
            hr = copyPostBlurTrace(device, list, mask, main.postShaftsReadback);
            if (FAILED(hr))
                return hr;
        }
        for (std::size_t i = 0; i < main.postShaftsBlurReadbacks.size(); ++i)
        {
            const auto image = postShafts_.recordBlur(list, slotIndex, i, inputs);
            if (trace)
            {
                hr = copyPostBlurTrace(device, list, image, main.postShaftsBlurReadbacks[i]);
                if (FAILED(hr))
                    return hr;
            }
        }
        main.postShaftsSkip = nullptr;

        if (postTraceTestEnabled())
        {
            main.postShaftsFinalSkip = "synthetic_post";
            return S_OK;
        }
        using level_post_shafts::JitterHq;
        if (inputs.final.jitterHq != JitterHq::nullSrv)
        {
            main.postShaftsFinalSkip = inputs.final.jitterHq == JitterHq::bound
                ? "jitter_hq_bound" : "jitter_hq_unavailable";
            return S_OK;
        }

        // Native-only composites in R4's domain: the bloom map and grade add
        // the term to their display value; the linear hub is not written.
        if (r5_audit::nativeOnlyRequested())
            return recordShaftsTerm(device, list, slotIndex, main, *view, inputs, trace);

        // E4 reads the resolved linear main scene before the lens and writes back
        // to the same FP16 hub consumed by the rest of the live grade chain.
        const ShaftsPass::Image scene{main.color.Get(), {view->width, view->height},
            D3D12_RESOURCE_STATE_RENDER_TARGET};
        if (trace)
        {
            hr = copyPostBlurTrace(device, list, scene, main.postShaftsFinalReadbacks[0]);
            if (FAILED(hr))
                return hr;
        }
        ShaftsPass::Image combined;
        hr = postShafts_.recordFinal(device, list, slotIndex, inputs, scene, combined);
        if (FAILED(hr))
            return hr;

        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(scene.resource, scene.state, D3D12_RESOURCE_STATE_COPY_DEST),
            transition(combined.resource, combined.state, D3D12_RESOURCE_STATE_COPY_SOURCE),
        };
        list->ResourceBarrier(2, barriers);
        copyTexture(list, scene.resource, combined.resource);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        if (trace)
        {
            hr = copyPostBlurTrace(device, list, scene, main.postShaftsFinalReadbacks[1]);
            if (FAILED(hr))
                return hr;
        }
        main.postShaftsFinalSkip = nullptr;
        return S_OK;
    }

    // ss_manowar (R4 PhaseSSSS): composited by grade and the bloom map only, so native-only.
    // ss_manowar's two images, one above the other, as the grade and the bloom map read them.
    HRESULT ensureManowarTerm(ID3D12Device* device, Target& main, const level_view::View& view)
    {
        if (main.shaftsTerm)
        {
            const auto desc = main.shaftsTerm->GetDesc();
            if (desc.Width != view.width || desc.Height != view.height * 2)
                main.shaftsTerm.Reset();
        }
        if (main.shaftsTerm)
            return S_OK;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        const auto desc = textureDesc(view.width, view.height * 2,
            DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_NONE);
        return createTexture(device, heap, desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, &main.shaftsTerm);
    }

    // Everything ss_manowar can draw with, as soon as the mode is selected: at night nothing is drawn, and
    // dawn must not create anything.
    HRESULT prepareManowarLive(ID3D12Device* device, unsigned slotIndex, Target& main,
        const level_view::View& view, const level_post_shafts::Inputs& inputs)
    {
        HRESULT hr = manowar_.prepare(device, slotIndex, inputs.display, {view.width, view.height});
        if (SUCCEEDED(hr))
            hr = postBloom_.ensureManowar(device);
        if (SUCCEEDED(hr))
            hr = ensureManowarTerm(device, main, view);
        for (unsigned i = 0; i < 16 && SUCCEEDED(hr); ++i)
            hr = ensureGrade(device, (i & 1) != 0, (i & 2) != 0, true, (i & 4) != 0, (i & 8) != 0, true);
        return hr;
    }

    HRESULT recordManowar(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slotIndex,
        Target& main, const level_view::View& view, const level_post_shafts::Inputs& inputs)
    {
        const char* skip = !view.deferred ? "no_gbuffer"
            : postTraceTestEnabled() ? "synthetic_post"
            : !r5_audit::nativeOnlyRequested() ? "manowar_native_only"
            : shaftsOmitted() ? "omit_control" : nullptr;
        main.postShaftsSkip = skip ? skip : "manowar";
        main.postShaftsFinalSkip = main.postShaftsSkip;
        if (skip)
            return S_OK;

        PostManowarPass<kNativeFrameSlots>::Look look{};
        const auto& grade = main.gradeMainAces && mainParityFor(view) ?
            view.mainParity->grade : view.postBloom.grade;
        look.exposureScale = main.gradeExposureScale;
        look.mainAces = main.gradeMainAces;
        look.cas = main.gradeCas;
        if (main.gradeMainAces)
        {
            std::copy(grade.color.begin(), grade.color.end(), look.gradeColor);
            look.gradeExposure = level_post_bloom::displayCurveExposure(grade);
            look.gradeSaturation = grade.saturation;
        }
        ID3D12Resource* term = nullptr;
        HRESULT hr = manowar_.record(device, list, slotIndex, main.light, main.color.Get(),
            {view.width, view.height}, inputs, look, term);
        if (FAILED(hr))
            return hr;
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);

        if (FAILED(hr = ensureManowarTerm(device, main, view)))
            return hr;
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(main.shaftsTerm.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_COPY_DEST),
            transition(term, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
        };
        list->ResourceBarrier(2, barriers);
        copyTexture(list, main.shaftsTerm.Get(), term);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        main.shaftsTermActive = true;
        main.shaftsManowar = true;
        frameRow("LEVELMANOWAR %u %u main draws=%u", view.frame, view.play,
            PostManowarPass<kNativeFrameSlots>::kDraws);
        return S_OK;
    }

    static bool shaftsOmitted()
    {
        static const bool omit = exactToken(L"-level_shafts_omit");
        return omit;
    }

    // main.shaftsTerm stays in pixel shader resource state between frames.
    HRESULT recordShaftsTerm(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slotIndex,
        Target& main, const level_view::View& view, const level_post_shafts::Inputs& inputs, bool trace)
    {
        if (shaftsOmitted())
        {
            main.postShaftsFinalSkip = "omit_control";
            return S_OK;
        }
        if (main.shaftsTerm)
        {
            const auto desc = main.shaftsTerm->GetDesc();
            if (desc.Width != view.width || desc.Height != view.height)
                main.shaftsTerm.Reset();
        }
        if (!main.shaftsTerm)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            const auto desc = textureDesc(view.width, view.height,
                DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_NONE);
            const HRESULT hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, &main.shaftsTerm);
            if (FAILED(hr))
                return hr;
        }
        const ShaftsPass::Image scene{main.color.Get(), {view.width, view.height},
            D3D12_RESOURCE_STATE_RENDER_TARGET};
        HRESULT hr = S_OK;
        if (trace)
        {
            hr = copyPostBlurTrace(device, list, scene, main.postShaftsFinalReadbacks[0]);
            if (FAILED(hr))
                return hr;
        }
        ShaftsPass::Image term;
        hr = postShafts_.recordTerm(device, list, slotIndex, inputs, {view.width, view.height}, term);
        if (FAILED(hr))
            return hr;
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        if (trace)
        {
            // In this mode .ssss.post.raw holds the added term.
            hr = copyPostBlurTrace(device, list, term, main.postShaftsFinalReadbacks[1]);
            if (FAILED(hr))
                return hr;
        }
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(main.shaftsTerm.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_COPY_DEST),
            transition(term.resource, term.state, D3D12_RESOURCE_STATE_COPY_SOURCE),
        };
        list->ResourceBarrier(2, barriers);
        copyTexture(list, main.shaftsTerm.Get(), term.resource);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        main.shaftsTermActive = true;
        main.postShaftsFinalSkip = nullptr;
        return S_OK;
    }

    HRESULT recordPostBlur(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        Target& main = slot.targets[0];
        main.postBlurTraceReady = false;
        const level_view::View* view = findView(false);
        if (!view || colorFormat() != BlurPass::kFormat)
            return S_OK;

        const level_post_blur::Extent display{view->width, view->height};
        if (!level_post_blur::makePasses(display, false))
            return S_OK;
        const bool trace = postBlurTraceEnabled() && !view->directory.empty();
        auto& captures = main.postBlurReadbacks;
        HRESULT hr;
        if (trace)
        {
            hr = copyPostBlurTrace(device, list,
                {main.color.Get(), display, D3D12_RESOURCE_STATE_RENDER_TARGET}, captures[0]);
            if (FAILED(hr))
                return hr;
        }

        hr = postBlur_.record(device, list, slotIndex, main.color.Get(), display);
        if (hr != S_OK || !trace)
            return hr;

        // Each live output has its own texture. Capturing the source and all
        // six destinations also captures every draw input, including intermediates.
        for (std::size_t i = 1; i < kPostBlurInputs.size(); ++i)
        {
            hr = copyPostBlurTrace(device, list, postBlur_.output(slotIndex, kPostBlurInputs[i]), captures[i]);
            if (FAILED(hr))
                return hr;
        }

        static const bool dim = exactToken(L"-pbd");
        static const bool clamp = exactToken(L"-pbc");
        hr = postBlur_.recordTrace(device, list, slotIndex,
            dim ? level_post_blur::traceDim : level_post_blur::traceBright, clamp);
        if (FAILED(hr))
            return hr;
        for (std::size_t i = 0; i < kPostBlurFixture.size(); ++i)
        {
            hr = copyPostBlurTrace(device, list, postBlur_.traceOutput(slotIndex, kPostBlurFixture[i]),
                captures[kPostBlurInputs.size() + i]);
            if (FAILED(hr))
                return hr;
        }
        main.postBlurTraceReady = true;
        return S_OK;
    }

    static bool postBlurTraceEnabled()
    {
        static const bool enabled = exactToken(L"-pbt");
        return enabled;
    }

    HRESULT recordPostBloomBuild(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        using level_post_bloom::ResponseMode;
        using level_post_bloom::SettingsSource;
        Target& main = slot.targets[0];
        const auto* view = findView(false);
        main.postBloomSkip = "no_main_view";
        main.postBloomResponse = {};
        if (!view)
            return S_OK;

        const auto& settings = view->postBloom;
        const level_post_bloom::Extent display{view->width, view->height};
        const char* skip = nullptr;
        if (settings.source == SettingsSource::disabled)
            skip = "disabled";
        else if (settings.source == SettingsSource::missingEnvironment)
            skip = "missing_environment";
        else if (!level_post_bloom::valid(settings))
            skip = "invalid_settings";
        else if (colorFormat() != BlurPass::kFormat)
            skip = "non_fp16_main";
        else if (!level_post_blur::makePasses(display, false))
            skip = "blur2_extent";
        else if (!view->deferred)
            skip = "no_gbuffer";
        else if (!view->emissive.active)
            skip = "no_emissive_stream";
        if (skip)
        {
            main.postBloomSkip = skip;
            return S_OK;
        }

        const auto response = level_post_bloom::selectBuildResponse(bloomResponseMode(mainParityFor(*view)),
            main.gradeMainAces, postDofFixtureEnabled(), main.gradeExposureScale);
        const bool mapBeforeBlur = response.mode == ResponseMode::mapBeforeBlur;
        auto blur2 = postBlur_.output(slotIndex, BlurImage::blur2);
        if (mapBeforeBlur)
        {
            // R4 builds bloom from the image with the lens already in it (lead item 104, part 1).
            // Hybrid keeps its existing back mask for shafts, without display reconstruction.
            const auto lensInput = r5_audit::nativeOnlyRequested() && main.lensExposure > 0.f &&
                r5_reticle::lensLayersEnabled() &&
                r5_reticle::lensTraceMode() == 0 ? reticle_.lensLayers(slotIndex) : r5_reticle::LensLayerInputs{};
            HRESULT hr = postBloom_.recordMap(device, list, slotIndex, display, settings.grade,
                response.exposureScale, main.color.Get(),
                main.shaftsTermActive ? main.shaftsTerm.Get() : nullptr,
                r5_reticle::lensLayersEnabled() && r5_reticle::lensTraceMode() == 0
                    ? reticle_.lensLayers(slotIndex).back : nullptr,
                lensInput.scope1, lensInput.scope2, main.lensExposure, lensInput.compiledDisplay,
                main.shaftsManowar);
            if (FAILED(hr))
                return hr;
            hr = postBlur_.recordBloomBlur2(device, list, slotIndex, postBloom_.mapOutput(slotIndex), display);
            if (FAILED(hr))
                return hr;
            blur2 = postBlur_.bloomBlur2(slotIndex);
            previousDisplayBlur_ = blur2.resource;
        }

        auto* const glass = r5_audit::nativeOnlyRequested() && mapBeforeBlur &&
            main.scopeDepthRestored && main.lensExposure > 0.f &&
            r5_reticle::lensLayersEnabled() && r5_reticle::lensTraceMode() == 0
            ? reticle_.lensLayers(slotIndex).back : nullptr;
        HRESULT hr = postBloom_.record(device, list, slotIndex, display, settings, response,
            blur2.resource, main.emissiveTarget.bloom(),
            main.light.texture(LightTargets::Plane::Position),
            glass ? main.depth.Get() : nullptr, glass);
        if (FAILED(hr))
            return hr;
        if (postBlurTraceEnabled() && !view->directory.empty())
        {
            if (mapBeforeBlur)
            {
                hr = copyPostBlurTrace(device, list, blur2, main.postBloomBlur2Readback);
                if (FAILED(hr))
                    return hr;
            }
            hr = copyPostBlurTrace(device, list, {postBloom_.buildOutput(slotIndex),
                level_post_bloom::buildExtent(display), BloomPass::kOutputState}, main.postBloomReadback);
            if (FAILED(hr))
                return hr;
        }
        main.postBloomSkip = nullptr;
        main.postBloomResponse = response;
        return S_OK;
    }

    HRESULT recordPostBloomDownsample(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        Target& main = slot.targets[0];
        main.postBloomDownsampleSkip = main.postBloomSkip ? main.postBloomSkip : "not_recorded";
        if (main.postBloomSkip)
            return S_OK;

        const auto* view = findView(false);
        if (!view)
            return R5_UNEXPECTED;
        const level_post_bloom::Extent display{view->width, view->height};
        const auto passes = level_post_bloom::makeDownsamplePasses(display, view->postBloom.downsampleRadius);
        if (!passes)
        {
            main.postBloomDownsampleSkip = level_post_bloom::supportsDownsampleExtent(display) ?
                "invalid_radius" : "downsample_extent";
            return S_OK;
        }

        HRESULT hr = postBloom_.recordDownsample(device, list, slotIndex, *passes);
        if (FAILED(hr))
            return hr;
        if (postBlurTraceEnabled() && !view->directory.empty())
        {
            for (std::size_t i = 0; i < passes->size(); ++i)
            {
                hr = copyPostBlurTrace(device, list, {postBloom_.downsampleOutput(slotIndex, i),
                    (*passes)[i].destinationExtent, BloomPass::kOutputState}, main.postBloomDownsampleReadbacks[i]);
                if (FAILED(hr))
                    return hr;
            }
        }
        main.postBloomDownsampleSkip = nullptr;
        return S_OK;
    }

    HRESULT recordPostBloomUpsample(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        Target& main = slot.targets[0];
        main.postBloomUpsampleSkip = main.postBloomDownsampleSkip ? main.postBloomDownsampleSkip : "not_recorded";
        if (main.postBloomDownsampleSkip)
            return S_OK;

        const auto* view = findView(false);
        if (!view)
            return R5_UNEXPECTED;
        const auto passes = level_post_bloom::makeUpsamplePasses(
            {view->width, view->height}, view->postBloom.downsampleRadius);
        if (!passes)
            return R5_UNEXPECTED; // The downsample chain already checked extent and radius.

        HRESULT hr = postBloom_.recordUpsample(device, list, slotIndex, *passes);
        if (FAILED(hr))
            return hr;
        if (postBlurTraceEnabled() && !view->directory.empty())
        {
            for (std::size_t i = 0; i < passes->size(); ++i)
            {
                hr = copyPostBlurTrace(device, list, {postBloom_.upsampleOutput(slotIndex, i),
                    (*passes)[i].destinationExtent, BloomPass::kOutputState}, main.postBloomUpsampleReadbacks[i]);
                if (FAILED(hr))
                    return hr;
            }
        }
        main.postBloomUpsampleSkip = nullptr;
        return S_OK;
    }

    HRESULT recordPostBloomCombine(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        Target& main = slot.targets[0];
        main.postBloomCombineSkip = main.postBloomUpsampleSkip ? main.postBloomUpsampleSkip : "not_recorded";
        if (main.postBloomUpsampleSkip)
            return S_OK;

        const auto* view = findView(false);
        if (!view)
            return R5_UNEXPECTED;
        const auto& settings = view->postBloom;
        if (const char* skip = level_post_bloom::combineSkipReason(settings))
        {
            main.postBloomCombineSkip = skip;
            return S_OK;
        }

        const auto source = level_post_bloom::buildExtent({view->width, view->height});
        HRESULT hr = postBloom_.recordCombine(device, list, slotIndex, source, settings);
        if (FAILED(hr))
            return hr;
        if (postBlurTraceEnabled() && !view->directory.empty())
        {
            hr = copyPostBlurTrace(device, list, {postBloom_.combineOutput(slotIndex),
                level_post_bloom::buildExtent(settings.screenRes), BloomPass::kOutputState},
                main.postBloomCombineReadback);
            if (FAILED(hr))
                return hr;
        }
        main.postBloomCombineSkip = nullptr;
        return S_OK;
    }

    static const char* postDofSkipReason(const level_view::View& view)
    {
        using namespace level_post_dof;
        if (view.pip)
            return reasonName(Reason::pipView);
        if (legacyN7Mode())
            return "legacy_n7";
        if (postTraceFor(view))
            return "v15_trace";
        const auto& inputs = view.postDof;
        if (inputs.reason != Reason::eligible)
            return reasonName(inputs.reason);
        if (colorFormat() != DofPass::kFormat)
            return "non_fp16_route";
        if (!view.deferred)
            return "no_d32_hud_depth";
        if (!validShaderInputs(inputs))
            return "invalid_inputs";
        if (inputs.depthWidth != view.width || inputs.depthHeight != view.height)
            return "depth_extent_mismatch";
        if (!level_post_blur::makePasses({view.width, view.height}, false))
            return "no_blur2_extent";
        return nullptr;
    }

    static HRESULT snapshotPostDofDepth(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const level_view::View& view, Target& main, const D3D12_CPU_DESCRIPTOR_HANDLE* geometryRtvs,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv)
    {
        if (postDofSkipReason(view))
            return S_OK;
        if (!main.depth || !main.depthTypeless)
            return R5_UNEXPECTED;
        const auto desc = main.depth->GetDesc();
        if (desc.Format != DXGI_FORMAT_R32_TYPELESS || desc.SampleDesc.Count != 1 ||
            desc.Width != view.width || desc.Height != view.height)
            return R5_UNEXPECTED;
        constexpr auto kSrv = DofPass::kSrv;
        if (!main.postDofDepth)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            const HRESULT hr = createTexture(device, heap, desc, kSrv, nullptr, &main.postDofDepth);
            if (FAILED(hr))
                return hr;
        }

        // Match R4's DOF copy point: the main HUD writes compressed depth,
        // then the snapshot is taken before any later scope or forward work.
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(main.depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE),
            transition(main.postDofDepth.Get(), kSrv, D3D12_RESOURCE_STATE_COPY_DEST)};
        list->ResourceBarrier(2, barriers);
        list->CopyResource(main.postDofDepth.Get(), main.depth.Get());
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
        main.postDofDepthReady = true;
        return S_OK;
    }

    static bool postDofFixtureEnabled()
    {
        static const bool enabled = [] {
            wchar_t value[2]{};
            return postBlurTraceEnabled() &&
                r5_diag_gate::envW(L"OGSR_N8_DOF_FIXTURE", value, 2) == 1 && value[0] == L'1';
        }();
        return enabled;
    }

    HRESULT recordPostDof(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        const auto* view = findView(false);
        if (!view)
            return S_OK;
        Target& main = slot.targets[0];
        main.postDofSkip = postDofSkipReason(*view);
        const bool trace = postBlurTraceEnabled() && !view->directory.empty();
        if (!main.postDofSkip)
        {
            if (!main.postDofDepthReady)
                return R5_UNEXPECTED;
            const BlurPass::Output input{main.color.Get(), {view->width, view->height}, DofPass::kRt};
            const auto blur2 = postBlur_.output(slotIndex, BlurImage::blur2);
            BlurPass::Output output;
            HRESULT hr = postDof_.record(device, list, slotIndex, input, blur2,
                main.postDofDepth.Get(), view->postDof, output);
            if (FAILED(hr))
                return hr;
            list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);

            if (trace)
            {
                hr = copyPostBlurTrace(device, list, input, main.postDofReadbacks[0]);
                if (FAILED(hr))
                    return hr;
                auto& depthCapture = main.postDofReadbacks[1];
                hr = ensureReadback(device, main.depthFootprint, depthCapture);
                if (FAILED(hr))
                    return hr;
                auto barrier = transition(main.postDofDepth.Get(), DofPass::kSrv, D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->ResourceBarrier(1, &barrier);
                copyToReadback(list, depthCapture.resource.Get(), depthCapture.footprint, main.postDofDepth.Get());
                std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
                list->ResourceBarrier(1, &barrier);
                hr = copyPostBlurTrace(device, list, output, main.postDofReadbacks[2]);
                if (FAILED(hr))
                    return hr;
            }

            // Same-size point copy back to the FP16 scene. Grade consumes
            // this result exactly as it consumes the unfiltered scene.
            D3D12_RESOURCE_BARRIER barriers[] = {
                transition(output.resource, DofPass::kRt, D3D12_RESOURCE_STATE_COPY_SOURCE),
                transition(input.resource, DofPass::kRt, D3D12_RESOURCE_STATE_COPY_DEST)};
            list->ResourceBarrier(2, barriers);
            list->CopyResource(input.resource, output.resource);
            for (auto& barrier : barriers)
                std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            list->ResourceBarrier(2, barriers);
        }
        if (!postTraceFor(*view))
            postLog_ += main.postDofSkip ? "skip:dof" : "run:dof";

        if (trace && postDofFixtureEnabled() && main.postBlurTraceReady)
        {
            const auto source = postBlur_.traceOutput(slotIndex, BlurImage::postLensMain);
            const auto blur2 = postBlur_.traceOutput(slotIndex, BlurImage::blur2);
            BlurPass::Output output;
            HRESULT hr = postDof_.recordFixture(device, list, slotIndex, source, blur2, output);
            if (FAILED(hr))
                return hr;
            list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            hr = copyPostBlurTrace(device, list, output, main.postDofFixtureReadback);
            if (FAILED(hr))
                return hr;
            main.postDofFixtureReady = true;
        }
        return S_OK;
    }

    // N8 M1 1H: compile the post chain shader and create its root
    // signature, both PSOs (FP16 scratch, RGBA8 final copy) and the
    // per-frame-slot heaps (3 SRVs and 2 scratch RTVs per slot).
    HRESULT ensurePost(ID3D12Device* device)
    {
        if (postPsoFp16_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_post_shader::source,
            sizeof(level_post_shader::source) - 1,
            "level_post_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &postVs_, &errors);
        if (FAILED(hr) || !postVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_post_shader::source,
            sizeof(level_post_shader::source) - 1,
            "level_post_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &postPs_, &errors);
        if (FAILED(hr) || !postPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 2;
        srvRange.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&postRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        // N8 M1 fixes F1/F4: five descriptors per frame slot (colour,
        // scratch0, scratch1, FP16 Scene, pair filler) so every table
        // offset 0..3 with range 2 stays inside this slot; three per
        // slot let table 2 alias the next slot and overrun the last.
        heap.NumDescriptors = kNativeFrameSlots * 5;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&postSrvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        heap.NumDescriptors = kNativeFrameSlots * 2;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&postRtvHeap_));
        if (FAILED(hr))
            return hr;
        postSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        postRtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        if (postSrvStride_ == 0 || postRtvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = postRoot_.Get();
        desc.VS.pShaderBytecode = postVs_->GetBufferPointer();
        desc.VS.BytecodeLength = postVs_->GetBufferSize();
        desc.PS.pShaderBytecode = postPs_->GetBufferPointer();
        desc.PS.BytecodeLength = postPs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&postPsoFp16_));
        if (FAILED(hr))
            return hr;
        desc.RTVFormats[0] = colorFormat();
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&postPsoCopy_));
        return FAILED(hr) ? hr : (postPsoCopy_ ? S_OK : E_FAIL);
    }

    // N8 M1 1H: run level_post::Chain on the main view after the lens.
    // The executed log is kept in postLog_ in the
    // contract's run:/skip: shape, so a skipped pass is accounted for,
    // never invisible. Bad chain parameters fail at record time with
    // the contract's meaning (post_bad_brightpass,
    // post_bad_bloom_strength, post_bad_blur). The ungraded route runs the
    // v15 chain; the grade route runs it only for the sampled trace control,
    // which writes scratch while preserving the scene for presentation.
    HRESULT recordPost(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr)
            return S_OK;
        const bool traceTest = postTraceFor(*mainView);
        if (gradePresentEnabled() && !traceTest)
        {
            postLog_ = "skip:bloom skip:blur ";
            return S_OK;
        }
        if (!std::isfinite(postChain_.bloomThreshold) ||
            postChain_.bloomThreshold < 0.f ||
            !std::isfinite(postChain_.bloomStrength) ||
            postChain_.bloomStrength < 0.f ||
            postChain_.bloomRadius < 0 || postChain_.bloomRadius > 8 ||
            postChain_.blurRadius < 0 || postChain_.blurRadius > 8)
            return E_INVALIDARG;
        if (postChain_.useSsfxBloom)
            return E_NOTIMPL; // deferred, fails closed (see above)
        Target& main = slot.targets[0];
        if (!main.color)
            return R5_UNEXPECTED;
        HRESULT hr = ensurePost(device);
        if (FAILED(hr))
            return hr;
        if (!main.postScratch[0] || main.postWidth != mainView->width ||
            main.postHeight != mainView->height)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            const D3D12_RESOURCE_DESC desc = textureDesc(mainView->width,
                mainView->height, DXGI_FORMAT_R16G16B16A16_FLOAT,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            for (int i = 0; i < 2; ++i)
            {
                main.postScratch[i].Reset();
                hr = createTexture(device, heap, desc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                    &main.postScratch[i]);
                if (FAILED(hr))
                    return hr;
                D3D12_RENDER_TARGET_VIEW_DESC rtv{};
                rtv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                device->CreateRenderTargetView(main.postScratch[i].Get(), &rtv,
                    offset(postRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                        postRtvStride_, slotIndex * 2 + static_cast<size_t>(i)));
            }
            main.postWidth = mainView->width;
            main.postHeight = mainView->height;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE srvBase = offset(
            postSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
            postSrvStride_, slotIndex * 5);
        // N8 M1 fix F1: the bright pass reads the deferred FP16 Scene
        // plane, so live highlights above 1.0 reach the bloom stages.
        // The RGBA8 colour stays the bloom-add base, preserving the
        // temporal and lens results that live only in that target.
        ID3D12Resource* sceneTex = main.color.Get();
        if (mainView->deferred)
        {
            sceneTex = main.light.texture(LightTargets::Plane::Scene);
            if (!sceneTex ||
                sceneTex->GetDesc().Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                sceneTex->GetDesc().Width != mainView->width ||
                sceneTex->GetDesc().Height != mainView->height)
                return R5_UNEXPECTED; // post_scene_not_fp16, at record time
        }
        const bool sceneIsColor = sceneTex == main.color.Get();
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        srv.Format = colorFormat();
        device->CreateShaderResourceView(main.color.Get(), &srv, srvBase);
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        device->CreateShaderResourceView(main.postScratch[0].Get(), &srv,
            offset(srvBase, postSrvStride_, 1));
        device->CreateShaderResourceView(main.postScratch[1].Get(), &srv,
            offset(srvBase, postSrvStride_, 2));
        srv.Format = sceneIsColor ? colorFormat()
                                  : DXGI_FORMAT_R16G16B16A16_FLOAT;
        device->CreateShaderResourceView(sceneTex, &srv,
            offset(srvBase, postSrvStride_, 3));
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        device->CreateShaderResourceView(main.postScratch[0].Get(), &srv,
            offset(srvBase, postSrvStride_, 4));

        struct Constants
        {
            float threshold;
            float strength;
            float radius;
            uint32_t mode;
            float invWidth;
            float invHeight;
            float pad0;
            float pad1;
        };
        static_assert(sizeof(Constants) == 32);
        Constants constants{};
        constants.threshold = postChain_.bloomThreshold;
        constants.strength = postChain_.bloomStrength;
        constants.invWidth = 1.f / static_cast<float>(mainView->width);
        constants.invHeight = 1.f / static_cast<float>(mainView->height);

        ID3D12Resource* resources[4] = {
            main.color.Get(), main.postScratch[0].Get(), main.postScratch[1].Get(),
            sceneTex };
        D3D12_RESOURCE_STATES states[4] = {
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_RENDER_TARGET };
        auto setState = [&](int index, D3D12_RESOURCE_STATES want) {
            if (states[index] == want)
                return;
            D3D12_RESOURCE_BARRIER barrier =
                transition(resources[index], states[index], want);
            list->ResourceBarrier(1, &barrier);
            states[index] = want;
        };
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvA = offset(
            postRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
            postRtvStride_, slotIndex * 2);
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvB =
            offset(rtvA, postRtvStride_, 1);
        const D3D12_CPU_DESCRIPTOR_HANDLE colorRtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, 1);
        ID3D12DescriptorHeap* heaps[] = { postSrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(postRoot_.Get());
        list->SetPipelineState(postPsoFp16_.Get());
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(mainView->width);
        viewport.Height = static_cast<float>(mainView->height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(mainView->width),
            static_cast<LONG>(mainView->height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        auto draw = [&](uint32_t mode, float radius, size_t tableIndex,
                        D3D12_CPU_DESCRIPTOR_HANDLE rtv) {
            constants.mode = mode;
            constants.radius = radius;
            list->SetGraphicsRoot32BitConstants(0, 8, &constants, 0);
            D3D12_GPU_DESCRIPTOR_HANDLE table =
                postSrvHeap_->GetGPUDescriptorHandleForHeapStart();
            table.ptr += static_cast<UINT64>(postSrvStride_) *
                (slotIndex * 5 + tableIndex);
            list->SetGraphicsRootDescriptorTable(1, table);
            list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            list->DrawInstanced(3, 1, 0, 0);
        };
        constexpr D3D12_RESOURCE_STATES kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        constexpr D3D12_RESOURCE_STATES kSrv =
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        const float bloomRadius = static_cast<float>(postChain_.bloomRadius);
        const float blurRadius = static_cast<float>(postChain_.blurRadius);
        std::string log;
        bool imageInB = false;
        setState(0, kSrv);
        if (postChain_.useBloom)
        {
            if (traceTest)
            {
                const bool clampTest = r5_diag_gate::has("-ptc");
                setState(1, kRt);
                draw(clampTest ? 8 : 6, bloomRadius, 0, rtvA); // bright(synthetic)
                setState(1, kSrv); setState(2, kRt);
                draw(1, bloomRadius, 1, rtvB);        // blur H
                setState(2, kSrv); setState(1, kRt);
                draw(2, bloomRadius, 2, rtvA);        // blur V
                setState(1, kSrv); setState(2, kRt);
                draw(7, bloomRadius, 0, rtvB);        // synthetic + blurred
            }
            else
            {
                // F1: bright-pass samples the FP16 Scene (table 3);
                // the add still bases on the colour target (table 0).
                if (!sceneIsColor)
                    setState(3, kSrv);
                setState(1, kRt);
                draw(0, bloomRadius, 3, rtvA);        // bright-pass
                setState(1, kSrv); setState(2, kRt);
                draw(1, bloomRadius, 1, rtvB);        // blur H
                setState(2, kSrv); setState(1, kRt);
                draw(2, bloomRadius, 2, rtvA);        // blur V
                setState(1, kSrv); setState(2, kRt);
                draw(3, bloomRadius, 0, rtvB);        // add back
            }
            imageInB = true;
            log += traceTest ? "run:bloom-test " : "run:bloom ";
        }
        else
            log += "skip:bloom ";
        if (postChain_.useBlur)
        {
            if (imageInB)
            {
                setState(2, kSrv); setState(1, kRt);
                draw(1, blurRadius, 2, rtvA);
                setState(1, kSrv); setState(2, kRt);
                draw(2, blurRadius, 1, rtvB);
            }
            else
            {
                setState(1, kRt);
                draw(1, blurRadius, 0, rtvA);
                setState(1, kSrv); setState(2, kRt);
                draw(2, blurRadius, 1, rtvB);
                imageInB = true;
            }
            log += "run:blur ";
        }
        else
            log += "skip:blur ";
        log += "skip:ssfx_bloom ";
        if (postChain_.useDofBlur)
        {
            if (imageInB)
            {
                setState(2, kSrv); setState(1, kRt);
                draw(1, blurRadius, 2, rtvA);
                setState(1, kSrv); setState(2, kRt);
                draw(2, blurRadius, 1, rtvB);
            }
            else
            {
                setState(1, kRt);
                draw(1, blurRadius, 0, rtvA);
                setState(1, kSrv); setState(2, kRt);
                draw(2, blurRadius, 1, rtvB);
                imageInB = true;
            }
            log += "run:dof";
        }
        else if (traceTest)
            log += "skip:dof";
        if (imageInB && !traceTest)
        {
            setState(2, kSrv); setState(0, kRt);
            list->SetPipelineState(postPsoCopy_.Get());
            draw(4, 0.f, 2, colorRtv);                // back to scene target
        }
        setState(0, kRt); setState(1, kRt); setState(2, kRt);
        if (!sceneIsColor)
            setState(3, kRt);
        main.postFinalIndex = imageInB ? 1 : -1;
        postLog_ = log;
        return S_OK;
    }

    // Both grade outputs use the same shader, root signature and heaps.
    HRESULT ensureGradeBindings(ID3D12Device* device)
    {
        if (gradeRoot_)
            return S_OK;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const D3D_SHADER_MACRO lensDefines[]{{"S6_LENS_FLARE", "1"}, {nullptr, nullptr}};
        HRESULT hr = r5_shader::compile(level_grade_shader::source,
            sizeof(level_grade_shader::source) - 1,
            "level_grade_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &gradeVs_, &errors);
        if (FAILED(hr) || !gradeVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_grade_shader::source,
            sizeof(level_grade_shader::source) - 1,
            "level_grade_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &gradePs_, &errors);
        if (FAILED(hr) || !gradePs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_grade_shader::source,
            sizeof(level_grade_shader::source) - 1,
            "level_grade_shader.h", lensDefines, nullptr, "PSMain", "ps_5_0",
            flags, 0, &gradeFlarePs_, &errors);
        if (FAILED(hr) || !gradeFlarePs_)
            return FAILED(hr) ? hr : E_FAIL;
        const D3D_SHADER_MACRO shaftsDefines[]{{"R5_SHAFTS_TERM", "1"}, {nullptr, nullptr}};
        errors.Reset();
        hr = r5_shader::compile(level_grade_shader::source,
            sizeof(level_grade_shader::source) - 1,
            "level_grade_shader.h", shaftsDefines, nullptr, "PSMain", "ps_5_0",
            flags, 0, &gradeShaftsPs_, &errors);
        if (FAILED(hr) || !gradeShaftsPs_)
            return FAILED(hr) ? hr : E_FAIL;
        const D3D_SHADER_MACRO bothDefines[]{{"S6_LENS_FLARE", "1"}, {"R5_SHAFTS_TERM", "1"}, {nullptr, nullptr}};
        errors.Reset();
        hr = r5_shader::compile(level_grade_shader::source,
            sizeof(level_grade_shader::source) - 1,
            "level_grade_shader.h", bothDefines, nullptr, "PSMain", "ps_5_0",
            flags, 0, &gradeFlareShaftsPs_, &errors);
        if (FAILED(hr) || !gradeFlareShaftsPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = kGradeSrvCount;
        srvRange.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER params[3]{};
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants.ShaderRegister = 1;
        params[2].Constants.Num32BitValues = sizeof(GradeFlareConstants) / sizeof(std::uint32_t);
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = kGradeConstantCount;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 3;
        rootDesc.pParameters = params;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC samplers[2]{sampler, sampler};
        samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].ShaderRegister = 1;
        samplers[1].MipLODBias = r5_sampler::mainMipBias(); // blue noise
        rootDesc.NumStaticSamplers = 2;
        rootDesc.pStaticSamplers = samplers;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&gradeRoot_));
        if (FAILED(hr))
            return hr;
        if (!preparing_) // the log counts the renderer's own builds
            r5_sampler::note(r5_sampler::gradeBuilt);

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        // Scene, bloom and lens descriptors are rewritten only after their slot retires.
        heap.NumDescriptors = kNativeFrameSlots * kGradeSrvCount;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&gradeSrvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        heap.NumDescriptors = kNativeFrameSlots * 2;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&gradeRtvHeap_));
        if (FAILED(hr))
            return hr;
        gradeSrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        gradeRtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        if (gradeSrvStride_ == 0 || gradeRtvStride_ == 0)
            return R5_UNEXPECTED;
        return S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12PipelineState>& gradePsoFor(bool toPrePp, bool lensFlare, bool shafts, bool housing,
        bool cas, bool manowar = false)
    {
        if (shafts && manowar)
            return gradeManowarPso_[lensFlare + 2 * housing + 4 * cas + 8 * toPrePp];
        if (cas)
            return gradeCasPso_[lensFlare + 2 * shafts + 4 * housing + 8 * toPrePp];
        if (housing)
            return gradeHousingPso_[lensFlare][shafts][toPrePp];
        if (lensFlare && shafts)
            return toPrePp ? gradeFlareShaftsFp16Pso_ : gradeFlareShaftsPso_;
        if (lensFlare)
            return toPrePp ? gradeFlareFp16Pso_ : gradeFlarePso_;
        if (shafts)
            return toPrePp ? gradeShaftsFp16Pso_ : gradeShaftsPso_;
        return toPrePp ? gradeFp16Pso_ : gradePso_;
    }

    HRESULT ensureGrade(ID3D12Device* device, bool toPrePp, bool lensFlare, bool shafts, bool housing, bool cas,
        bool manowar = false)
    {
        manowar = manowar && shafts;
        auto& pso = gradePsoFor(toPrePp, lensFlare, shafts, housing, cas, manowar);
        if (pso)
            return S_OK;
        HRESULT hr = ensureGradeBindings(device);
        if (FAILED(hr))
            return hr;
        // ss_manowar's own variants: the other shaders stay as they are.
        auto& manowarPs = gradeManowarPs_[lensFlare + 2 * housing + 4 * cas];
        if (manowar && !manowarPs)
        {
            std::vector<D3D_SHADER_MACRO> defines{{"R5_SHAFTS_TERM", "1"}, {"R5_SHAFTS_MANOWAR", "1"}};
            if (cas)
                defines.push_back({"R5_GRADE_CAS", "1"});
            if (housing)
                defines.push_back({"R5_LENS_DISPLAY", "1"});
            if (lensFlare)
                defines.push_back({"S6_LENS_FLARE", "1"});
            defines.push_back({nullptr, nullptr});
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            hr = r5_shader::compile(level_grade_shader::source, sizeof(level_grade_shader::source) - 1,
                "level_grade_shader.h", defines.data(), nullptr, "PSMain", "ps_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_WARNINGS_ARE_ERRORS,
                0, &manowarPs, &errors);
            if (FAILED(hr) || !manowarPs)
                return FAILED(hr) ? hr : E_FAIL;
        }
        // CAS variants compile on first use; hybrid and r_aa_cas 0 keep the original shaders.
        auto& casPs = gradeCasPs_[lensFlare + 2 * shafts + 4 * housing];
        if (!manowar && cas && !casPs)
        {
            std::vector<D3D_SHADER_MACRO> casDefines{{"R5_GRADE_CAS", "1"}};
            if (housing)
                casDefines.push_back({"R5_LENS_DISPLAY", "1"});
            if (lensFlare)
                casDefines.push_back({"S6_LENS_FLARE", "1"});
            if (shafts)
                casDefines.push_back({"R5_SHAFTS_TERM", "1"});
            casDefines.push_back({nullptr, nullptr});
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            hr = r5_shader::compile(level_grade_shader::source, sizeof(level_grade_shader::source) - 1,
                "level_grade_shader.h", casDefines.data(), nullptr, "PSMain", "ps_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_WARNINGS_ARE_ERRORS,
                0, &casPs, &errors);
            if (FAILED(hr) || !casPs)
                return FAILED(hr) ? hr : E_FAIL;
        }
        // Lens housing variants compile on first use, so hybrid never compiles them.
        if (!manowar && !cas && housing && !gradeHousingPs_[lensFlare][shafts])
        {
            std::vector<D3D_SHADER_MACRO> housingDefines{{"R5_LENS_DISPLAY", "1"}};
            if (lensFlare)
                housingDefines.push_back({"S6_LENS_FLARE", "1"});
            if (shafts)
                housingDefines.push_back({"R5_SHAFTS_TERM", "1"});
            housingDefines.push_back({nullptr, nullptr});
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            hr = r5_shader::compile(level_grade_shader::source, sizeof(level_grade_shader::source) - 1,
                "level_grade_shader.h", housingDefines.data(), nullptr, "PSMain", "ps_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_WARNINGS_ARE_ERRORS,
                0, &gradeHousingPs_[lensFlare][shafts], &errors);
            if (FAILED(hr) || !gradeHousingPs_[lensFlare][shafts])
                return FAILED(hr) ? hr : E_FAIL;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = gradeRoot_.Get();
        desc.VS.pShaderBytecode = gradeVs_->GetBufferPointer();
        desc.VS.BytecodeLength = gradeVs_->GetBufferSize();
        ID3DBlob* const pixelShader = manowar ? manowarPs.Get()
            : cas ? casPs.Get()
            : housing ? gradeHousingPs_[lensFlare][shafts].Get()
            : lensFlare ? (shafts ? gradeFlareShaftsPs_.Get() : gradeFlarePs_.Get())
                        : (shafts ? gradeShaftsPs_.Get() : gradePs_.Get());
        desc.PS.pShaderBytecode = pixelShader->GetBufferPointer();
        desc.PS.BytecodeLength = pixelShader->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = toPrePp ? DXGI_FORMAT_R16G16B16A16_FLOAT : outputFormat_;
        desc.SampleDesc.Count = 1;
        return r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pso));
    }

    // Rest-of-M1: opt-in token for the synthetic post trace test
    // (-ptt; the long form stays accepted).
    static bool postTraceTestEnabled()
    {
        static const bool enabled = [] {
            return r5_diag_gate::has("-level_post_trace_test") || r5_diag_gate::has("-ptt");
        }();
        return enabled;
    }

    static bool postTraceFor(const level_view::View& view)
    {
        return postTraceTestEnabled() && !view.directory.empty();
    }

    // Exact command-line token (argv equality, never substring), so
    // the backend and the bridge can never disagree about a mode.
    static bool exactToken(const wchar_t* want)
    {
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv)
            return false;
        bool found = false;
        for (int i = 1; i < argc; ++i)
            if (std::wcscmp(argv[i], want) == 0)
                found = true;
        LocalFree(argv);
        return found;
    }

    // N8 M1 legacy N7 regression mode (exact token; mirrors
    // r5::legacyN7Mode in level_live_mode.h for the bridge).
    static bool legacyN7Mode()
    {
        static const bool enabled = exactToken(L"-level_legacy_n7");
        return enabled;
    }

    // N8 M1 1I: opt-in token for the grade-present draw (default off, so
    // every existing path stays byte-identical).
    static bool gradePresentEnabled()
    {
        static const bool enabled = exactToken(L"-level_grade_present");
        return enabled;
    }

    // Native only: R4's scope view is tonemapped with the main view's curve, so
    // the lens takes the same CDL that recordPostBloomBuild selects for grade.
    static const level_reticle::ScopeGrade* scopeGrade(const level_view::View& view)
    {
        static const auto mainAcesOverride = mainParityOverride(L"OGSR_N8_MAIN_ACES");
        const bool liveParity = mainParityFor(view);
        const auto& grade = liveParity ? view.mainParity->grade : view.postBloom.grade;
        if (!r5_audit::nativeOnlyRequested() || !level_post_bloom::valid(grade) ||
            !level_view::mainParityRequested(mainAcesOverride, liveParity) || postTraceTestEnabled() ||
            r5_reticle::lensTraceMode() != 0)
            return nullptr;
        static level_reticle::ScopeGrade out;
        out = {{grade.color[0], grade.color[1], grade.color[2]}, level_post_bloom::displayCurveExposure(grade),
            grade.saturation};
        return &out;
    }

    static bool mainParityFor(const level_view::View& view)
    {
        return !view.pip && view.deferred && view.mainParity.has_value() && gradePresentEnabled() &&
            !legacyN7Mode() && !postTraceTestEnabled() && r5_reticle::lensTraceMode() == 0 &&
            !postDofFixtureEnabled();
    }

    static wchar_t mainParityOverride(const wchar_t* name)
    {
        wchar_t value[2]{};
        return r5_diag_gate::envW(name, value, 2) == 1 ? value[0] : L'\0';
    }

    // Eligible live MAIN defaults to mapping before the bloom-only spiral pair.
    // Exact 0 keeps linear Blur2; exact 1 retains the post-blur diagnostic.
    static level_post_bloom::ResponseMode bloomResponseMode(bool liveDefault)
    {
        static const wchar_t value = mainParityOverride(L"OGSR_N8_BLOOM_RESPONSE");
        return level_post_bloom::parseResponseMode(std::wstring_view(&value, 1), liveDefault);
    }

    // N8 M1 FP16 fix: under the grade token the per-view colour hub
    // (and the PiP scope / lens scratch fed from it) stays FP16 linear
    // until recordGrade's single display conversion; without the token
    // every format below is exactly the historical RGBA8.
    static DXGI_FORMAT colorFormat()
    {
        return gradePresentEnabled()
            ? DXGI_FORMAT_R16G16B16A16_FLOAT
            : DXGI_FORMAT_R8G8B8A8_UNORM;
    }

    // 4x4 inverse for row-major storage (Gauss-Jordan with partial
    // pivoting). Returns false on a singular matrix.
    // inverse(current) * previous, row-vector matrices, all in double.
    static bool clipReprojection(const float current[16], const float previous[16], float out[16])
    {
        double a[4][8] = {};
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
                a[r][c] = current[r * 4 + c];
            a[r][4 + r] = 1.0;
        }
        for (int col = 0; col < 4; ++col)
        {
            int pivot = col;
            for (int r = col + 1; r < 4; ++r)
                if (std::fabs(a[r][col]) > std::fabs(a[pivot][col]))
                    pivot = r;
            if (std::fabs(a[pivot][col]) < 1e-12)
                return false;
            if (pivot != col)
                for (int c = 0; c < 8; ++c)
                    std::swap(a[pivot][c], a[col][c]);
            const double inv = 1.0 / a[col][col];
            for (int c = 0; c < 8; ++c)
                a[col][c] *= inv;
            for (int r = 0; r < 4; ++r)
            {
                if (r == col)
                    continue;
                const double f = a[r][col];
                for (int c = 0; c < 8; ++c)
                    a[r][c] -= f * a[col][c];
            }
        }
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                double sum = 0.0;
                for (int k = 0; k < 4; ++k)
                    sum += a[r][4 + k] * static_cast<double>(previous[k * 4 + c]);
                out[r * 4 + c] = static_cast<float>(sum);
            }
        return true;
    }

    static bool invert4x4(const float in[16], float out[16])
    {
        float a[4][8] = {};
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
                a[r][c] = in[r * 4 + c];
            a[r][4 + r] = 1.f;
        }
        for (int col = 0; col < 4; ++col)
        {
            int pivot = col;
            for (int r = col + 1; r < 4; ++r)
                if (std::fabs(a[r][col]) > std::fabs(a[pivot][col]))
                    pivot = r;
            if (std::fabs(a[pivot][col]) < 1e-12f)
                return false;
            if (pivot != col)
                for (int c = 0; c < 8; ++c)
                    std::swap(a[pivot][c], a[col][c]);
            const float inv = 1.f / a[col][col];
            for (int c = 0; c < 8; ++c)
                a[col][c] *= inv;
            for (int r = 0; r < 4; ++r)
            {
                if (r == col)
                    continue;
                const float f = a[r][col];
                if (f == 0.f)
                    continue;
                for (int c = 0; c < 8; ++c)
                    a[r][c] -= f * a[col][c];
            }
        }
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                out[r * 4 + c] = a[r][4 + c];
        return true;
    }

    // N8 M1 1C follow-up: compile the velocity generation shader and
    // create its root signature, PSO and per-slot depth/ID SRV heap.
    HRESULT ensureVelocity(ID3D12Device* device)
    {
        if (velocityPso_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_velocity_shader::source,
            sizeof(level_velocity_shader::source) - 1,
            "level_velocity_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &velocityVs_, &errors);
        if (FAILED(hr) || !velocityVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_velocity_shader::source,
            sizeof(level_velocity_shader::source) - 1,
            "level_velocity_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &velocityPs_, &errors);
        if (FAILED(hr) || !velocityPs_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 2;
        srvRange.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = 36;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&velocityRoot_));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = 2 * kNativeFrameSlots;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&velocitySrvHeap_));
        if (FAILED(hr))
            return hr;
        velocitySrvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (velocitySrvStride_ == 0)
            return R5_UNEXPECTED;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = velocityRoot_.Get();
        desc.VS.pShaderBytecode = velocityVs_->GetBufferPointer();
        desc.VS.BytecodeLength = velocityVs_->GetBufferSize();
        desc.PS.pShaderBytecode = velocityPs_->GetBufferPointer();
        desc.PS.BytecodeLength = velocityPs_->GetBufferSize();
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&velocityPso_));
        return FAILED(hr) ? hr : (velocityPso_ ? S_OK : E_FAIL);
    }

    // N8 M1 1C follow-up: fill the main velocity target with camera
    // velocity reconstructed from depth. Runs only on deferred frames
    // (the depth there is typeless and can be sampled as R32_FLOAT)
    // with a previous view-projection; every other frame keeps the
    // zero clear from the view record. A singular view-projection
    // fails at record time. Per-object velocity from previous draw
    // transforms is layered over this fill by recordObjectVelocity.
    HRESULT recordVelocity(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr || !mainView->deferred ||
            !mainView->motion.hasPrevious)
            return S_OK;
        Target& main = slot.targets[0];
        if (!main.depth || !main.id || !main.velocity)
            return R5_UNEXPECTED;
        float invVp[16] = {};
        if (!invert4x4(mainView->viewProjection, invVp))
            return E_INVALIDARG;
        HRESULT hr = ensureVelocity(device);
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        const auto srvStart = velocitySrvHeap_->GetCPUDescriptorHandleForHeapStart();
        device->CreateShaderResourceView(main.depth.Get(), &srv,
            offset(srvStart, velocitySrvStride_, 2 * slotIndex));
        srv.Format = DXGI_FORMAT_R32_UINT;
        device->CreateShaderResourceView(main.id.Get(), &srv,
            offset(srvStart, velocitySrvStride_, 2 * slotIndex + 1));
        struct Constants
        {
            float invViewProjection[16];
            float prevViewProjection[16];
            float invWidth;
            float invHeight;
            float pad0;
            float pad1;
        };
        static_assert(sizeof(Constants) == 36 * 4);
        Constants constants{};
        std::memcpy(constants.invViewProjection, invVp, sizeof(invVp));
        std::memcpy(constants.prevViewProjection,
            mainView->motion.prevViewProjection.m,
            sizeof(constants.prevViewProjection));
        constants.invWidth = 1.f / static_cast<float>(mainView->width);
        constants.invHeight = 1.f / static_cast<float>(mainView->height);
        // Lead item 74: at high zoom the float inverse followed by a float
        // re-projection is off by up to a pixel in x on a still camera, which
        // moves the history lookup. Strict native passes clip -> previous clip
        // as one matrix computed in double (and identity as the second).
        if (r5_audit::nativeOnlyRequested())
        {
            float reprojection[16] = {};
            if (!clipReprojection(mainView->viewProjection, mainView->motion.prevViewProjection.m, reprojection))
                return E_INVALIDARG;
            std::memcpy(constants.invViewProjection, reprojection, sizeof(reprojection));
            std::fill(std::begin(constants.prevViewProjection), std::end(constants.prevViewProjection), 0.f);
            for (int i = 0; i < 4; ++i)
                constants.prevViewProjection[i * 5] = 1.f;
        }

        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(main.depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            transition(main.id.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        };
        list->ResourceBarrier(2, barriers);
        ID3D12DescriptorHeap* heaps[] = { velocitySrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(velocityRoot_.Get());
        list->SetPipelineState(velocityPso_.Get());
        list->SetGraphicsRoot32BitConstants(0, 36, &constants, 0);
        D3D12_GPU_DESCRIPTOR_HANDLE table =
            velocitySrvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += static_cast<UINT64>(velocitySrvStride_) * (2 * slotIndex);
        list->SetGraphicsRootDescriptorTable(1, table);
        const D3D12_CPU_DESCRIPTOR_HANDLE velocityRtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, 2);
        list->OMSetRenderTargets(1, &velocityRtv, FALSE, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(mainView->width);
        viewport.Height = static_cast<float>(mainView->height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(mainView->width),
            static_cast<LONG>(mainView->height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        return S_OK;
    }

    // Rest-of-M1: per-object velocity overlay. Runs on the same gate
    // as the camera fill (deferred main view with a previous
    // view-projection): bind the velocity target with the main depth
    // and re-issue the rigid, skin, hands and equipment draws with
    // depth testing, so moving objects overwrite the camera value
    // only where they are visible. Hands and equipment use the HUD
    // projection pair and the compressed hands viewport, matching
    // their G-buffer draws.
    HRESULT recordObjectVelocity(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, FrameArena* arena, Slot& slot,
        unsigned slotIndex)
    {
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr || !mainView->deferred ||
            !mainView->motion.hasPrevious)
            return S_OK;
        if (!mainView->rigid.active && !mainView->skin.active &&
            !mainView->hands.active && !mainView->equipment.active &&
            !mainView->windMotion)
            return S_OK;
        Target& main = slot.targets[0];
        if (!main.velocity || !main.depth)
            return R5_UNEXPECTED;
        (void)slotIndex;
        const D3D12_CPU_DESCRIPTOR_HANDLE velocityRtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, 2);
        const D3D12_CPU_DESCRIPTOR_HANDLE dsv =
            slot.dsvHeap->GetCPUDescriptorHandleForHeapStart();
        list->OMSetRenderTargets(1, &velocityRtv, FALSE, &dsv);
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(mainView->width);
        viewport.Height = static_cast<float>(mainView->height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(mainView->width),
            static_cast<LONG>(mainView->height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const float* prevVp = mainView->motion.prevViewProjection.m;
        HRESULT hr = S_OK;
        if (mainView->windMotion)
        {
            UINT grass = 0;
            hr = windMotion_.record(device, list, arena, *mainView, meadow_,
                main.meadowTarget, main.movingTrees, grass);
            if (FAILED(hr))
                return hr;
            if (!mainView->directory.empty())
                coverageRow("R5WINDMOTION %u %u grass=%u trees=%u", mainView->frame, mainView->play,
                    grass, static_cast<unsigned>(main.movingTrees.size()));
        }
        hr = gbufferRigid_.recordVelocity(device, list, arena,
            mainView->viewProjection, prevVp, mainView->rigid, mainView->modelSurface.rigid);
        if (FAILED(hr))
            return hr;
        hr = gbufferSkin_.recordVelocity(device, list, arena,
            mainView->viewProjection, prevVp, mainView->skin);
        if (FAILED(hr))
            return hr;
        if (mainView->hands.active || mainView->equipment.active)
        {
            D3D12_VIEWPORT handsViewport = viewport;
            handsViewport.MinDepth = 0.0f;
            handsViewport.MaxDepth = 0.02f;
            list->RSSetViewports(1, &handsViewport);
            if (mainView->hands.active)
            {
                hr = gbufferSkin_.recordVelocity(device, list, arena,
                    mainView->handsProjection, mainView->prevHandsProjection,
                    mainView->hands, true, &mainView->modelSurface.hands,
                    mainView->lighting.view, &models_, mainView->hudJitterNdc);
                if (FAILED(hr))
                    return hr;
            }
            if (mainView->equipment.active)
            {
                // Equipment and hands share the same per-frame HUD VP.
                hr = gbufferSkin_.recordVelocity(device, list, arena,
                    mainView->handsProjection, mainView->prevHandsProjection,
                    mainView->equipment, true, &mainView->equipmentBindings,
                    mainView->lighting.view, &models_, mainView->hudJitterNdc);
                if (FAILED(hr))
                    return hr;
            }
            list->RSSetViewports(1, &viewport);
        }
        return S_OK;
    }

    // N8 M1 1I: presentation grade on the main view, only under the
    // -level_grade_present token (default off, so every existing path
    // stays byte-identical). The stage order grade -> display map ->
    // encode -> UI is validated before recording; a bad order fails
    // closed. The live phase_pp route writes display RGB in FP16 here.
    // Other grade routes still write SDR scratch directly.
    HRESULT recordGrade(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Slot& slot, unsigned slotIndex)
    {
        if (const level_view::View* pip = findView(true); pip && pip->lensFlare)
            coverageRow("R5OMIT %u shader_lens_flare_pip", pip->frame);
        const level_view::View* mainView = findView(false);
        if (mainView == nullptr)
            return S_OK;
        if (!gradePresentEnabled())
        {
            if (mainView->lensFlare)
                coverageRow("R5OMIT %u shader_lens_flare_no_grade", mainView->frame);
            return S_OK;
        }
        std::string orderError;
        // Deliberate-failure control: -gwo moves
        // UI before Encode; validateOrder must reject it at record
        // time (grade_ui_before_encode) and the frame never presents.
        const bool wrongOrder = r5_diag_gate::has("-gwo");
        const std::vector<level_grade::Stage> order = wrongOrder
            ? std::vector<level_grade::Stage>{
                level_grade::Stage::Grade, level_grade::Stage::DisplayMap,
                level_grade::Stage::Ui, level_grade::Stage::Encode }
            : std::vector<level_grade::Stage>{
                level_grade::Stage::Grade, level_grade::Stage::DisplayMap,
                level_grade::Stage::Encode, level_grade::Stage::Ui };
        if (!level_grade::validateOrder(order, orderError))
            return E_INVALIDARG; // grade_* order rejection, at record time
        Target& main = slot.targets[0];
        if (!main.color)
            return R5_UNEXPECTED;
        const bool toPrePp = mainView->postPp.has_value() && !postTraceTestEnabled();
        // R4 combine_2_naa: the flare shares bloom's m_hud_params / fakescope gate.
        bool lensFlare = mainView->lensFlare &&
            (mainView->postBloomGates.hudX < 1.f || mainView->postBloomGates.fakeScopeRadius <= 0.f) &&
            !postTraceTestEnabled() && !lensFlareOmitted();
        lensFlare = lensFlare && usableImage(device, mainView->lensFlare->noise, ImageUse::blueNoise, mainView->frame);
        HRESULT hr = ensureGrade(device, toPrePp, lensFlare, main.shaftsTermActive,
            reticle_.lensDisplay(slotIndex), main.gradeCas > 0.f, main.shaftsManowar);
        if (FAILED(hr))
            return hr;
        if (lensFlare)
        {
            failedCall_ = "recordGrade: blue noise upload";
            hr = recordPostPpNoise(device, list, mainView->lensFlare->noise, main.lensNoise);
            if (hr != S_OK)
                return FAILED(hr) ? hr : R5_UNEXPECTED;
            failedCall_ = "recordGrade";
        }
        const UINT prePpRtvIndex = slotIndex + kNativeFrameSlots;
        if (!main.gradeScratch || main.gradeWidth != mainView->width ||
            main.gradeHeight != mainView->height)
        {
            main.gradeScratch.Reset();
            main.prePp.Reset();
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_CLEAR_VALUE clear{};
            clear.Format = outputFormat_;
            const D3D12_RESOURCE_DESC desc = textureDesc(mainView->width,
                mainView->height, outputFormat_,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = createTexture(device, heap, desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, &main.gradeScratch);
            if (FAILED(hr))
                return hr;
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = outputFormat_;
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(main.gradeScratch.Get(), &rtv,
                offset(gradeRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
                    gradeRtvStride_, slotIndex));
            main.gradeWidth = mainView->width;
            main.gradeHeight = mainView->height;
        }
        if (toPrePp && !main.prePp)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            const auto desc = textureDesc(mainView->width, mainView->height,
                DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = createTexture(device, heap, desc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, &main.prePp);
            if (FAILED(hr))
                return hr;
            device->CreateRenderTargetView(main.prePp.Get(), nullptr,
                offset(gradeRtvHeap_->GetCPUDescriptorHandleForHeapStart(), gradeRtvStride_, prePpRtvIndex));
        }
        if (main.color->GetDesc().Format !=
            DXGI_FORMAT_R16G16B16A16_FLOAT)
            return R5_UNEXPECTED; // grade_color_not_fp16, at record time
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        const UINT srvIndex = slotIndex * kGradeSrvCount;
        const auto srvStart = gradeSrvHeap_->GetCPUDescriptorHandleForHeapStart();
        device->CreateShaderResourceView(main.color.Get(), &srv, offset(srvStart, gradeSrvStride_, srvIndex));

        main.gradeBloomSkip = postTraceFor(*mainView) ? "v15_trace" :
            level_post_bloom::consumeSkipReason(mainView->postBloomGates, main.postBloomCombineSkip);
        // recordPostBloomCombine leaves the current slot's successful output in PSR.
        auto* bloom = main.gradeBloomSkip ? nullptr : postBloom_.combineOutput(slotIndex);
        if (!main.gradeBloomSkip && !bloom)
            return R5_UNEXPECTED;
        device->CreateShaderResourceView(bloom, &srv, offset(srvStart, gradeSrvStride_, srvIndex + 1));

        device->CreateShaderResourceView(main.shaftsTermActive ? main.shaftsTerm.Get() : nullptr, &srv,
            offset(srvStart, gradeSrvStride_, srvIndex + kGradeShaftsSrvOffset));

        r5_reticle::LensLayerInputs lensLayers{};
        if (!r5_reticle::lensLayersEnabled())
            main.gradeLensLayersSkip = "disabled";
        else if (postTraceTestEnabled() || r5_reticle::lensTraceMode() != 0)
            main.gradeLensLayersSkip = "synthetic_trace";
        else if (!main.postDofSkip)
            main.gradeLensLayersSkip = "live_dof";
        else
        {
            lensLayers = reticle_.lensLayers(slotIndex);
            main.gradeLensLayersSkip = lensLayers ? nullptr : "no_valid_layers";
        }
        // The housing blend needs the layers even when grade does not consume the glass.
        const bool housing = reticle_.lensDisplay(slotIndex);
        const auto bound = housing ? reticle_.lensLayers(slotIndex) : lensLayers;
        // The producer owns these textures and leaves them in pixel shader resource state.
        const std::array<ID3D12Resource*, r5_reticle::kLensLayerCount> lensResources{
            bound.back, bound.scope1, bound.scope2};
        for (UINT i = 0; i < r5_reticle::kLensLayerCount; ++i)
            device->CreateShaderResourceView(lensResources[i], &srv,
                offset(srvStart, gradeSrvStride_, srvIndex + kGradeLensSrvOffset + i));

        D3D12_SHADER_RESOURCE_VIEW_DESC noiseSrv = srv;
        ID3D12Resource* const noiseTexture = lensFlare ? main.lensNoise.texture.Get() : nullptr;
        if (noiseTexture)
        {
            const auto noiseDesc = noiseTexture->GetDesc();
            noiseSrv.Format = noiseDesc.Format;
            noiseSrv.Texture2D.MipLevels = noiseDesc.MipLevels;
        }
        device->CreateShaderResourceView(noiseTexture, &noiseSrv,
            offset(srvStart, gradeSrvStride_, srvIndex + kGradeNoiseSrvOffset));

        GradeConstants constants{};
        constants.consumeLensLayers = lensLayers ? 1u : 0u;
        constants.exposureScale = main.gradeExposureScale;
        const auto& grade = main.gradeMainAces && mainParityFor(*mainView) ?
            mainView->mainParity->grade : mainView->postBloom.grade;
        constants.useMainAces = main.gradeMainAces;
        constants.casIntensity = main.gradeCas;
        if (housing)
        {
            main.lensGradeExposure = constants.exposureScale;
            if (main.lensExposure != main.lensGradeExposure)
                ++lensExposureMismatches_;
        }
        main.lensExposureMismatches = lensExposureMismatches_;
        if (bloom)
        {
            constants.inverseWidth = 1.f / static_cast<float>(mainView->width);
            constants.inverseHeight = 1.f / static_cast<float>(mainView->height);
            constants.consumeBloom = 1;
            constants.useAces = mainView->postBloom.grade.useAces;
        }
        if (bloom || main.gradeMainAces)
        {
            std::copy(grade.color.begin(), grade.color.end(), constants.gradeColor);
            constants.gradeExposure = main.gradeMainAces ?
                level_post_bloom::displayCurveExposure(grade) : grade.exposure;
            constants.gradeSaturation = grade.saturation;
        }

        // R4 runs img_corrections even when the bloom blend is gated off.
        const auto& corrections = mainView->imageCorrections;
        if (postTraceTestEnabled())
            main.imageCorrectionsSkip = "v15_trace";
        else if (!corrections)
            main.imageCorrectionsSkip = "missing_settings";
        else if (!level_post_bloom::valid(*corrections))
            main.imageCorrectionsSkip = "invalid_settings";
        else
        {
            main.imageCorrectionsSkip = nullptr;
            constants.applyImageCorrections = 1;
            constants.imageCorrectionValues[0] = corrections->exposure;
            constants.imageCorrectionValues[1] = corrections->gamma;
            constants.imageCorrectionValues[2] = corrections->saturation;
            std::copy(corrections->color.begin(), corrections->color.end(), constants.imageCorrectionColor);
        }

        D3D12_RESOURCE_BARRIER toSrv = transition(main.color.Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
        ID3D12DescriptorHeap* heaps[] = { gradeSrvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(gradeRoot_.Get());
        list->SetPipelineState(gradePsoFor(toPrePp, lensFlare, main.shaftsTermActive, housing, main.gradeCas > 0.f,
            main.shaftsManowar).Get());
        list->SetGraphicsRoot32BitConstants(0, kGradeConstantCount, &constants, 0);
        if (lensFlare)
        {
            const auto& flare = *mainView->lensFlare;
            const GradeFlareConstants values{{flare.sunUv[0], flare.sunUv[1]}, flare.blend, 0.f,
                {flare.sunColor[0], flare.sunColor[1], flare.sunColor[2]},
                static_cast<float>(mainView->height) / static_cast<float>(mainView->width),
                {1.f / static_cast<float>(mainView->width), 1.f / static_cast<float>(mainView->height)}, {}};
            list->SetGraphicsRoot32BitConstants(2, sizeof(values) / sizeof(std::uint32_t), &values, 0);
        }
        D3D12_GPU_DESCRIPTOR_HANDLE table =
            gradeSrvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += static_cast<UINT64>(gradeSrvStride_) * srvIndex;
        list->SetGraphicsRootDescriptorTable(1, table);
        const D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv = offset(
            gradeRtvHeap_->GetCPUDescriptorHandleForHeapStart(),
            gradeRtvStride_, toPrePp ? prePpRtvIndex : slotIndex);
        list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(mainView->width);
        viewport.Height = static_cast<float>(mainView->height);
        viewport.MaxDepth = 1.f;
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor = { 0, 0,
            static_cast<LONG>(mainView->width),
            static_cast<LONG>(mainView->height) };
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        if (lensFlare)
            frameRow("LEVELLENSFLARE %u %u main issued=1", mainView->frame, mainView->play);
        if (!postTraceFor(*mainView))
            postLog_ += bloom ? " run:ssfx_bloom" : " skip:ssfx_bloom";
        // The linear colour hub remains available for attachment diagnostics.
        D3D12_RESOURCE_BARRIER back = transition(main.color.Get(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &back);
        if (constants.consumeLensLayers && postBlurTraceEnabled() && !mainView->directory.empty())
        {
            for (std::size_t i = 0; i < lensResources.size(); ++i)
            {
                hr = copyPostBlurTrace(device, list,
                    {lensResources[i], {mainView->width, mainView->height},
                        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE},
                    main.gradeLensReadbacks[i]);
                if (FAILED(hr))
                    return hr;
            }
            main.gradeLensCaptured = true;
        }
        return S_OK;
    }

    HRESULT recordPostPpNoise(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const std::shared_ptr<const level_post_pp::NoiseImage>& source, Target::PostPpNoise& noise)
    {
        if (noise.source != source)
            noise = {};
        if (noise.ready)
            return S_OK;

        const auto format = static_cast<DXGI_FORMAT>(source->dxgiFormat);
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
        constexpr UINT required = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE;
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
            (support.Support1 & required) != required)
            return S_FALSE;

        constexpr UINT kMaxMips = 15;
        if (source->mips.empty() || source->mips.size() > kMaxMips)
            return R5_UNEXPECTED;
        const auto mipCount = static_cast<UINT>(source->mips.size());
        auto desc = textureDesc(source->width, source->height, format, D3D12_RESOURCE_FLAG_NONE);
        desc.MipLevels = static_cast<UINT16>(mipCount);
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, kMaxMips> layouts{};
        std::array<UINT, kMaxMips> rows{};
        std::array<UINT64, kMaxMips> rowBytes{};
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, mipCount, 0, layouts.data(), rows.data(), rowBytes.data(), &bytes);
        if (!bytes || bytes == UINT64_MAX)
            return R5_UNEXPECTED;
        if (!noise.texture)
        {
            for (UINT mip = 0; mip < mipCount; ++mip)
            {
                const auto& src = source->mips[mip];
                if (!rows[mip] || src.rowPitch < rowBytes[mip] ||
                    src.bytes.size() / rows[mip] < src.rowPitch)
                    return R5_UNEXPECTED;
            }

            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            HRESULT hr = createTexture(device, heap, desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, &noise.texture);
            if (FAILED(hr))
                return hr;
            hr = createBuffer(device, bytes, D3D12_HEAP_TYPE_UPLOAD,
                D3D12_RESOURCE_STATE_GENERIC_READ, &noise.upload);
            if (FAILED(hr))
                return hr;
            void* mapped = nullptr;
            const D3D12_RANGE noRead{0, 0};
            hr = noise.upload->Map(0, &noRead, &mapped);
            if (FAILED(hr))
                return hr;
            for (UINT mip = 0; mip < mipCount; ++mip)
            {
                const auto& src = source->mips[mip];
                const auto& layout = layouts[mip];
                auto* dst = static_cast<BYTE*>(mapped) + layout.Offset;
                for (UINT row = 0; row < rows[mip]; ++row)
                    std::memcpy(dst + size_t(row) * layout.Footprint.RowPitch,
                        src.bytes.data() + size_t(row) * src.rowPitch, static_cast<size_t>(rowBytes[mip]));
            }
            noise.upload->Unmap(0, nullptr);
            noise.source = source;
        }

        // If recording is abandoned, no transition ran and the next use
        // records the copies again. commit() marks the submitted slot ready.
        for (UINT mip = 0; mip < mipCount; ++mip)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = noise.texture.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = mip;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = noise.upload.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = layouts[mip];
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        const auto toSrv = transition(noise.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
        noise.uploadRecorded = true;
        return S_OK;
    }

    // One row for every frame, only with -r5_frame_log (lead 494).
    template <class... Args>
    static void frameRow(const char* format, Args... args)
    {
        if (r5_diag_gate::frameLog())
            coverageRow(format, args...);
    }

    template <class... Args>
    static void coverageRow(const char* format, Args... args)
    {
        if (!level_flare::sink)
            return;
        char line[128];
        std::snprintf(line, sizeof(line), format, args...);
        level_flare::sink(line);
    }

    HRESULT recordDynamicWallmarks(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slotIndex,
        const level_dynamic_wallmark::Stream& stream, D3D12_CPU_DESCRIPTOR_HANDLE albedo,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor)
    {
        std::array<ID3D12Resource*, level_dynamic_wallmark::kMaxBatches> textures{};
        for (std::size_t i = 0; i < stream.batches.size(); ++i)
        {
            if (!usableImage(device, stream.batches[i].texture, ImageUse::wallmark, stream.frame))
                continue; // the pass skips a batch without a texture
            // Uploads are recorded once per list; a list dropped before
            // commit() records them again.
            Target::PostPpNoise& image = dynamicImages_[stream.batches[i].texture.get()];
            if (!(image.uploadRecorded && !image.ready))
            {
                const HRESULT hr = recordPostPpNoise(device, list, stream.batches[i].texture, image);
                if (hr != S_OK)
                    return FAILED(hr) ? hr : R5_UNEXPECTED;
            }
            textures[i] = image.texture.Get();
        }
        const level_texture::Sampler& sampler = level_texture::instance().sampler;
        return dynamicWallmarkPass_.record(device, list, slotIndex, stream, textures.data(),
            albedo, dsv, viewport, scissor, sampler.anisotropy, sampler.mipBias);
    }

    HRESULT recordWorldUi(ID3D12GraphicsCommandList* list, Target& main,
        const level_view::View& view, ID3D12Resource* target, WorldUiPass& pass,
        unsigned slotIndex, const char* stage)
    {
        ID3D12Resource* position = main.light.texture(LightTargets::Plane::Position);
        if (!position || !gradePresentEnabled())
            return R5_UNEXPECTED;
        if (worldUi_->frame != view.frame)
        {
            dropQueuedWorldUi("stale_frame");
            return S_OK;
        }
        failedCall_ = "recordWorldUi: texture upload";
        HRESULT hr = recordPostPpNoise(device_, list, worldUi_->texture, main.worldUiImage);
        if (hr != S_OK)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        auto barrier = transition(position, D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
        failedCall_ = "recordWorldUi: draw";
        hr = pass.record(device_, list, slotIndex, target,
            main.worldUiImage.texture.Get(), position, *worldUi_);
        barrier = transition(position, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &barrier);
        if (FAILED(hr))
            return hr;
        frameRow("LEVELWORLDUIDRAW %u %u main triangles=%u %s", view.frame, view.play,
            static_cast<unsigned>(worldUi_->vertices.size() / 3), stage);
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        worldUi_.reset();
        return S_OK;
    }

    static bool sunDiscOmitted()
    {
        static const bool omit = exactToken(L"-s7omit");
        return omit;
    }

    static bool lensFlareOmitted()
    {
        static const bool omit = exactToken(L"-s6omit");
        return omit;
    }

    enum class ImageUse : unsigned { sun, moon, flare, blueNoise, wallmark };

    // Lead item 202: R4 substitutes a placeholder for a missing or unsupported
    // effect image. Native skips that draw and says so once. Device errors stay errors.
    static bool usableImage(ID3D12Device* device,
        const std::shared_ptr<const level_post_pp::NoiseImage>& image, ImageUse use, std::uint32_t frame)
    {
        constexpr UINT required = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE;
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{image ? static_cast<DXGI_FORMAT>(image->dxgiFormat) : DXGI_FORMAT_UNKNOWN};
        if (image && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) &&
            (support.Support1 & required) == required)
            return true;
        static unsigned logged = 0;
        const unsigned bit = 1u << static_cast<unsigned>(use);
        if (!(logged & bit))
        {
            logged |= bit;
            constexpr const char* names[] = {"sun", "moon", "flare_gradient", "blue_noise", "wallmark"};
            coverageRow("R5OMIT %u image not_drawn=%s reason=%s", frame, names[static_cast<unsigned>(use)],
                image ? "texture_unsupported" : "texture_missing");
        }
        return false;
    }

    // R4 RenderFlares' sun gradient, drawn before phase_pp samples the scene.
    HRESULT recordFlare(ID3D12Device* device, ID3D12GraphicsCommandList* list, Target& main,
        const level_view::View& view, unsigned slotIndex)
    {
        const auto& quad = *view.flare;
        ID3D12Resource* position = main.light.texture(LightTargets::Plane::Position);
        if (!usableImage(device, quad.texture, ImageUse::flare, view.frame))
            return S_OK;
        if (!position)
        {
            failedCall_ = "recordFlare: no position plane";
            return R5_UNEXPECTED;
        }
        failedCall_ = "recordFlare: gradient upload";
        HRESULT hr = recordPostPpNoise(device, list, quad.texture, main.flareImage);
        if (hr != S_OK)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        auto barrier = transition(position, D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
        failedCall_ = "recordFlare: draw";
        hr = flare_.record(device, list, slotIndex, main.prePp.Get(), main.flareImage.texture.Get(),
            position, view.viewProjection, quad);
        barrier = transition(position, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &barrier);
        if (FAILED(hr))
            return hr;
        failedCall_ = "recordPostPp";
        frameRow("LEVELFLAREDRAW %u %u main issued=%u", view.frame, view.play, hr == S_OK ? 1u : 0u);
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        return S_OK;
    }

    HRESULT recordPostPp(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Slot& slot, unsigned slotIndex)
    {
        const auto* view = findView(false);
        if (!gradePresentEnabled() || !view || !view->postPp || postTraceTestEnabled())
        {
            // No pre-postprocess target exists. Say so; with the grade on, fail.
            if (view && view->flare)
            {
                frameRow("LEVELFLAREDRAW %u %u main issued=0 reason=no_post_chain", view->frame, view->play);
                if (gradePresentEnabled() && !postTraceTestEnabled())
                    return R5_UNEXPECTED;
            }
            return S_OK;
        }

        auto& main = slot.targets[0];
        const auto& settings = *view->postPp;
        if (!main.prePp || !main.gradeScratch)
            return R5_UNEXPECTED;
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);

        main.postPpSkip = level_post_pp::skipReason(settings);
        if (!main.postPpSkip)
        {
            const HRESULT hr = recordPostPpNoise(device, list, settings.noiseImage, main.postPpNoise);
            if (FAILED(hr))
                return hr;
            if (hr == S_FALSE)
                main.postPpSkip = "unsupported_fx_noise2_format";
        }

        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        constexpr auto kSrv = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (view->flare)
        {
            const HRESULT hr = recordFlare(device, list, main, *view, slotIndex);
            if (FAILED(hr))
                return hr;
        }
        if (postBlurTraceEnabled() && !view->directory.empty())
        {
            const HRESULT hr = copyPostBlurTrace(device, list,
                {main.prePp.Get(), {view->width, view->height}, kRt}, main.prePpReadback);
            if (FAILED(hr))
                return hr;
            main.prePpCaptured = true;
        }
        auto barrier = transition(main.prePp.Get(), kRt, kSrv);
        list->ResourceBarrier(1, &barrier);
        ID3D12Resource* noise = main.postPpSkip ? nullptr : main.postPpNoise.texture.Get();
        const HRESULT hr = postPp_.record(device, list, slotIndex,
            main.prePp.Get(), noise, main.gradeScratch.Get(), settings);
        if (FAILED(hr))
            return hr;
        barrier = transition(main.prePp.Get(), kSrv, kRt);
        list->ResourceBarrier(1, &barrier);
        if (main.postPpSkip)
        {
            postLog_ += " skip:phase_pp(";
            postLog_ += main.postPpSkip;
            postLog_ += ")";
        }
        else
            postLog_ += " run:phase_pp";
        return S_OK;
    }

    HRESULT ensureTargets(ID3D12Device* device, unsigned slotIndex)
    {
        r5_timing::Span span("live_targets");
        Slot& slot = slots_[slotIndex];
        if (!slot.rtvHeap)
        {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            // N8 M1 1C: three RTVs per target (id, color, velocity) x 2 views.
            heap.NumDescriptors = 6;
            HRESULT hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&slot.rtvHeap));
            if (FAILED(hr))
                return hr;
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
            heap.NumDescriptors = 2;
            hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&slot.dsvHeap));
            if (FAILED(hr))
                return hr;
            slot.rtvStride = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            slot.dsvStride = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            if (slot.rtvStride == 0 || slot.dsvStride == 0)
                return R5_UNEXPECTED;
        }

        bool any = false;
        for (const level_view::View& view : active_)
        {
            const std::size_t index = view.pip ? 1 : 0;
            Target& target = slot.targets[index];
            if (target.width != view.width || target.height != view.height ||
                target.depthTypeless != view.deferred)
            {
                resetTarget(target);
                if (index == 0)
                    resetOutputReadback(slot);
                HRESULT hr = createTarget(device, target, view);
                if (FAILED(hr))
                    return hr;
            }
            // N8 M1 1B: history targets follow the view's frame record,
            // independent of the scene target's own reset cycle above.
            {
                HRESULT historyHr = ensureHistory(device, view);
                if (FAILED(historyHr))
                    return historyHr;
            }
            const bool sampled = !view.directory.empty();
            if (sampled)
            {
                HRESULT hr = ensureReadbacks(device, target);
                if (FAILED(hr))
                    return hr;
                if (index == 0)
                {
                    hr = ensureOutputReadback(device, slot, target);
                    if (FAILED(hr))
                        return hr;
                }
            }
            // N7 M1 deferred (G): G-buffer planes alias the existing ID
            // (non-owned) and are ensured only for deferred views.
            if (view.deferred)
            {
                HRESULT lightHr = target.light.ensure(device, view.width,
                    view.height, target.id.Get(), sampled);
                if (FAILED(lightHr))
                    return lightHr;
                if (view.wallmarks.active && sampled)
                {
                    const HRESULT captureHr = target.fxCapture.prepare(
                        device, target.light.texture(
                            LightTargets::Plane::Scene));
                    if (FAILED(captureHr))
                        return captureHr;
                }
                else
                {
                    target.fxCapture.invalidate();
                }
                // N7 M4 emissive: prepare the target against the light
                // Accum on every emissive-active view, sampled or not;
                // otherwise invalidate the stale target. The issued
                // receipts are cleared even when the stream is empty.
                if (view.emissive.active)
                {
                    const HRESULT emissiveHr =
                        target.emissiveTarget.prepare(device,
                            target.light.texture(
                                LightTargets::Plane::Accum),
                            view.pip, sampled);
                    if (FAILED(emissiveHr))
                        return emissiveHr;
                }
                else
                {
                    target.emissiveTarget.invalidate();
                }
                target.emissiveIssued.clear();
                // N7 M4 transparent: invalidate the stale per-view target
                // when inactive. Active views are prepared by
                // TransparentPass::begin during the deferred record below.
                if (!view.transparent.active)
                    target.transparentTarget.invalidate();
                // N7 M4 meadow: invalidate the stale per-view target when
                // inactive. Active views record into the target during
                // the deferred record below; the pass needs no prepare.
                if (!view.meadow.active)
                    target.meadowTarget.invalidate();
                // N7 local (L): the one shared depth array is ensured
                // only for active nonempty views at retired slot reuse;
                // the per-view capture is prepared only when sampled and
                // invalidated otherwise. Stale issued receipts are dropped
                // at retired reuse either way.
                target.localIssued.clear();
                // Lamp cones: with the option on the target exists before the first cone, so a torch
                // lit at night creates nothing in play. This slot has retired, so it can also go.
                if (view.local.cones)
                {
                    HRESULT conesHr = target.cones.begin(device, view.width, view.height);
                    if (SUCCEEDED(conesHr))
                        conesHr = deferred_.prepareCones(device);
                    if (FAILED(conesHr))
                        return conesHr;
                }
                else if (view.local.active)
                    target.cones.reset();
                if (view.local.active && !view.local.volumes.empty())
                {
                    const HRESULT localHr = localTargets(view.local).ensure(device, view.local.sizes.array);
                    if (FAILED(localHr))
                        return localHr;
                    if (view.local.volumes.size() <= level_local::kMaxVolumes)
                    {
                        const HRESULT localCaptureHr =
                            target.localCapture.prepare(device, view.local,
                                sampled);
                        if (FAILED(localCaptureHr))
                            return localCaptureHr;
                    }
                    else
                    {
                        target.localCapture.invalidate();
                    }
                }
                else
                {
                    target.localCapture.invalidate();
                }
                if (view.particles.active)
                {
                    const HRESULT positionHr = models_.position(
                        target.light.texture(LightTargets::Plane::Position),
                        static_cast<UINT>(slotIndex),
                        static_cast<UINT>(index),
                        target.particlePositionSrv);
                    if (FAILED(positionHr))
                        return positionHr;
                    const HRESULT distortionHr = target.distortionTarget.ensure(
                        device, view.width, view.height,
                        target.light.texture(LightTargets::Plane::Scene),
                        target.light.texture(LightTargets::Plane::Position),
                        sampled);
                    if (FAILED(distortionHr))
                        return distortionHr;
                }
                else
                {
                    target.particlePositionSrv = {};
                    target.distortionTarget.invalidate();
                }
            }
            else
            {
                target.fxCapture.invalidate();
                target.particlePositionSrv = {};
                target.distortionTarget.invalidate();
            }
            // N7 M2 sun shadows (L): only active streams allocate, at
            // retired slot reuse while no fence references the contents.
            if (view.shadows.active)
            {
                const HRESULT shadowHr = target.shadowTargets.ensure(device,
                    sampled, view.shadows.sizes);
                if (FAILED(shadowHr))
                    return shadowHr;
            }
            if (view.wallmarks.active)
            {
                const HRESULT wallmarkHr = target.wallmarkTarget.prepare(
                    device, target.id.Get(), view.wallmarks);
                if (FAILED(wallmarkHr))
                    return wallmarkHr;
            }
            else
            {
                target.wallmarkTarget.reset();
            }
            if (view.forward.active)
            {
                const HRESULT forwardHr = target.forwardTarget.prepare(
                    device, view.forward, view.width, view.height);
                if (FAILED(forwardHr))
                    return forwardHr;
            }
            else
            {
                target.forwardTarget.reset();
            }
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
                slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
                slot.rtvStride, index * 3);
            D3D12_RENDER_TARGET_VIEW_DESC idView{};
            idView.Format = DXGI_FORMAT_R32_UINT;
            idView.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(target.id.Get(), &idView, rtv);
            D3D12_RENDER_TARGET_VIEW_DESC colorView{};
            colorView.Format = colorFormat();
            colorView.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(target.color.Get(), &colorView,
                offset(rtv, slot.rtvStride, 1));
            D3D12_RENDER_TARGET_VIEW_DESC velocityView{};
            velocityView.Format = DXGI_FORMAT_R16G16_FLOAT;
            velocityView.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(target.velocity.Get(), &velocityView,
                offset(rtv, slot.rtvStride, 2));
            D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
                slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
                slot.dsvStride, index);
            D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
            depthView.Format = DXGI_FORMAT_D32_FLOAT;
            depthView.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            device->CreateDepthStencilView(target.depth.Get(), &depthView, dsv);
            any = true;
        }
        return any ? S_OK : R5_UNEXPECTED;
    }

    HRESULT createTarget(ID3D12Device* device, Target& target,
        const level_view::View& view)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_CLEAR_VALUE idClear{};
        D3D12_RESOURCE_DESC idDesc = textureDesc(view.width, view.height,
            DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        idClear.Format = idDesc.Format;
        HRESULT hr = createTexture(device, heap, idDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &idClear, &target.id);
        if (FAILED(hr))
            return hr;
        D3D12_CLEAR_VALUE colorClear{};
        D3D12_RESOURCE_DESC colorDesc = textureDesc(view.width, view.height,
            colorFormat(), D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        colorClear.Format = colorDesc.Format;
        hr = createTexture(device, heap, colorDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &colorClear, &target.color);
        if (FAILED(hr))
            return hr;
        D3D12_CLEAR_VALUE depthClear{};
        depthClear.Format = DXGI_FORMAT_D32_FLOAT;
        depthClear.DepthStencil.Depth = 1.0f;
        D3D12_RESOURCE_DESC depthDesc = textureDesc(view.width, view.height,
            view.deferred ? DXGI_FORMAT_R32_TYPELESS :
                DXGI_FORMAT_D32_FLOAT,
            D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        hr = createTexture(device, heap, depthDesc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClear, &target.depth);
        if (FAILED(hr))
            return hr;
        // N8 M1 1C: velocity texture, same extent, cleared per main frame.
        D3D12_CLEAR_VALUE velocityClear{};
        velocityClear.Format = DXGI_FORMAT_R16G16_FLOAT;
        D3D12_RESOURCE_DESC velocityDesc = textureDesc(view.width, view.height,
            DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        hr = createTexture(device, heap, velocityDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &velocityClear, &target.velocity);
        if (FAILED(hr))
            return hr;
        target.width = view.width;
        target.height = view.height;
        target.depthTypeless = view.deferred;

        UINT rows = 0;
        UINT64 bytes = 0;
        hr = footprint(device, idDesc, target.idFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        target.outputFootprint = {};
        hr = footprint(device, colorDesc, target.colorFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        if (!view.pip && gradePresentEnabled())
        {
            // The present source under the token is the SDR grade
            // scratch, so the output footprint stays 4 bytes/px even
            // though the colour hub is FP16.
            const D3D12_RESOURCE_DESC outDesc = textureDesc(view.width,
                view.height, outputFormat_,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            hr = footprint(device, outDesc, target.outputFootprint,
                rows, bytes);
            if (FAILED(hr) || rows != view.height)
                return FAILED(hr) ? hr : R5_UNEXPECTED;
        }
        else
        {
            target.outputFootprint = target.colorFootprint;
        }
        target.outputBytes = bytes;
        hr = footprint(device, depthDesc, target.depthFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        // Rest-of-M1: FP16 post trace footprint (RGBA16F, 8 bytes/px).
        const D3D12_RESOURCE_DESC postDesc = textureDesc(view.width, view.height,
            DXGI_FORMAT_R16G16B16A16_FLOAT,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        hr = footprint(device, postDesc, target.postFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        hr = footprint(device, velocityDesc, target.velocityFootprint,
            rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        return S_OK;
    }

    HRESULT ensureReadbacks(ID3D12Device* device, Target& target)
    {
        HRESULT hr = ensureReadback(device, target.idFootprint,
            target.idReadback);
        if (FAILED(hr))
            return hr;
        hr = ensureReadbackBpp(device, target.colorFootprint,
            target.colorReadback, gradePresentEnabled() ? 8 : 4);
        if (FAILED(hr))
            return hr;
        hr = ensureReadback(device, target.depthFootprint, target.depthReadback);
        if (FAILED(hr))
            return hr;
        hr = ensureReadback(device, target.velocityFootprint,
            target.velocityReadback);
        if (FAILED(hr))
            return hr;
        // Rest-of-M1: FP16 post trace readback (8 bytes per pixel).
        return ensureReadbackBpp(device, target.postFootprint,
            target.postReadback, 8);
    }

    HRESULT ensureReadbackBpp(ID3D12Device* device,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, Readback& readback,
        UINT bytesPerPixel)
    {
        if (readback.resource)
            return S_OK;
        const UINT64 rowBytes = align(
            static_cast<UINT64>(footprint.Width) * bytesPerPixel,
            D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        const UINT64 bytes = rowBytes * footprint.Height;
        if (bytes > kMaxReadbackBytes)
            return E_INVALIDARG;
        HRESULT hr = createBuffer(device, bytes, D3D12_HEAP_TYPE_READBACK,
            D3D12_RESOURCE_STATE_COPY_DEST, &readback.resource);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE read{ 0, static_cast<SIZE_T>(bytes) };
        void* cpu = nullptr;
        hr = readback.resource->Map(0, &read, &cpu);
        if (FAILED(hr))
        {
            readback.resource.Reset();
            return hr;
        }
        readback.cpu = static_cast<BYTE*>(cpu);
        readback.bytes = bytes;
        readback.footprint = footprint;
        return S_OK;
    }

    HRESULT ensureReadback(ID3D12Device* device,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, Readback& readback)
    {
        if (readback.resource)
            return S_OK;
        const UINT64 rowBytes = align(
            static_cast<UINT64>(footprint.Width) * 4, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        const UINT64 bytes = rowBytes * footprint.Height;
        if (bytes > kMaxReadbackBytes)
            return E_INVALIDARG;
        HRESULT hr = createBuffer(device, bytes, D3D12_HEAP_TYPE_READBACK,
            D3D12_RESOURCE_STATE_COPY_DEST, &readback.resource);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE read{ 0, static_cast<SIZE_T>(bytes) };
        void* cpu = nullptr;
        hr = readback.resource->Map(0, &read, &cpu);
        if (FAILED(hr))
        {
            readback.resource.Reset();
            return hr;
        }
        readback.cpu = static_cast<BYTE*>(cpu);
        readback.bytes = bytes;
        readback.footprint = footprint;
        return S_OK;
    }

    HRESULT ensureOutputReadback(ID3D12Device* device, Slot& slot, Target& main)
    {
        if (slot.outputReadback)
            return S_OK;
        if (main.outputBytes == 0 || main.outputBytes > kMaxReadbackBytes)
            return E_INVALIDARG;
        HRESULT hr = createBuffer(device, main.outputBytes, D3D12_HEAP_TYPE_READBACK,
            D3D12_RESOURCE_STATE_COPY_DEST, &slot.outputReadback);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE read{ 0, static_cast<SIZE_T>(main.outputBytes) };
        void* cpu = nullptr;
        hr = slot.outputReadback->Map(0, &read, &cpu);
        if (FAILED(hr))
        {
            slot.outputReadback.Reset();
            return hr;
        }
        slot.outputCpu = static_cast<BYTE*>(cpu);
        return S_OK;
    }

    HRESULT recordView(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const level_view::View& view, Slot& slot,
        std::size_t targetIndex, bool surface)
    {
        // N7 M1 deferred (G): separate G-buffer record; the old path
        // below is untouched.
        if (view.deferred)
            return recordDeferredView(device, list, arena, view, slot, targetIndex);
        Target& target = slot.targets[targetIndex];
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, targetIndex * 3);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.dsvStride, targetIndex);
        constexpr float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        list->ClearRenderTargetView(rtv, zero, 0, nullptr);
        list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 1), zero, 0, nullptr);
        // N8 M1 1C: zero velocity on the main view only (PiP unbound).
        if (!view.pip)
            list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 2), zero, 0, nullptr);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(view.width);
        viewport.Height = static_cast<float>(view.height);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(view.width);
        scissor.bottom = static_cast<LONG>(view.height);
        // N8 M1 round 5: the PiP view rasterizes only inside the
        // published sampling bounds, matching R4 ApplyPipScissor for
        // the whole scope Render(). Invalid active bounds fail closed.
        if (view.pip && view.pipSampling.active)
        {
            if (!level_pip::validRect(view.pipSampling.bounds,
                    static_cast<int>(view.width),
                    static_cast<int>(view.height)))
                return E_INVALIDARG; // pip_bad_sampling_bounds
            const level_pip::Rect& b = view.pipSampling.bounds;
            scissor.left = b.x;
            scissor.top = b.y;
            scissor.right = b.x + b.width;
            scissor.bottom = b.y + b.height;
        }
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(2, &rtv, TRUE, &dsv);
        target.issued.clear();
        target.issuedTrees.clear();
        target.issuedRigid.clear();
        target.rigidGeneration = 0;
        target.issuedSkin.clear();
        target.skinGeneration = 0;
        target.issuedHands.clear();
        target.handsGeneration = 0;
        target.issuedEquipment.clear();
        target.equipmentGeneration = 0;
        if (view.lit)
        {
            const HRESULT hr = surface_.sky(list, arena, view);
            if (FAILED(hr))
                return hr;
            list->DrawInstanced(3, 1, 0, 0);
        }
        std::vector<level_view::TreeBatch> receiptPool;
        try
        {
            target.issued.reserve(view.draws.size());
            if (view.foliage && !view.directory.empty())
            {
                target.issuedTrees.reserve(view.trees.size());
                receiptPool.resize(view.trees.size());
                for (std::size_t i = 0; i < view.trees.size(); ++i)
                    receiptPool[i].instances.resize(
                        view.trees[i].instances.size());
            }
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        std::size_t treeIndex = 0;
        for (const level_view::Draw& draw : view.draws)
        {
            const level_view::TreeBatch* tree = nullptr;
            if (treeIndex < view.trees.size())
            {
                const level_view::TreeBatch& next = view.trees[treeIndex];
                if (next.ordinal < draw.ordinal)
                    return R5_UNEXPECTED;
                if (next.ordinal == draw.ordinal)
                {
                    tree = &next;
                    ++treeIndex;
                }
            }
            ID3D12Resource* vertex = nullptr;
            ID3D12Resource* indexBuffer = nullptr;
            UINT64 vertexBytes = 0;
            UINT64 indexBytes = 0;
            HRESULT hr = levelLookup(false, false, draw.vb, &vertex, &vertexBytes);
            if (FAILED(hr))
                return hr;
            hr = levelLookup(false, true, draw.ib, &indexBuffer, &indexBytes);
            if (FAILED(hr))
                return hr;
            const UINT64 vertexEnd = static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
            const UINT64 indexEnd = static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
            if (vertexBytes > UINT_MAX || indexBytes > UINT_MAX ||
                vertexEnd > vertexBytes / draw.stride ||
                indexEnd > indexBytes / sizeof(std::uint16_t))
            {
                return E_INVALIDARG;
            }

            if (surface)
            {
                hr = surface_.bind(list, arena, view, draw, tree);
                if (FAILED(hr))
                    return hr;
            }
            else
            {
                if (tree != nullptr)
                    return E_INVALIDARG;
                Constants constants{};
                std::memcpy(constants.viewProjection, view.viewProjection,
                    sizeof constants.viewProjection);
                constants.visual = draw.visual;
                constants.material = draw.material;
                UploadSlice upload{};
                hr = arena->constants(&constants, sizeof constants, upload);
                if (FAILED(hr))
                    return hr;
                list->SetGraphicsRootConstantBufferView(0, upload.gpu);
            }
            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = vertex->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(vertexBytes);
            vb.StrideInBytes = draw.stride;
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(indexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            list->IASetIndexBuffer(&ib);
            UINT instanceCount = 1;
            UploadSlice instanceUpload{};
            if (tree != nullptr)
            {
                if (tree->instances.empty() ||
                    tree->instances.size() > std::numeric_limits<UINT>::max() ||
                    tree->instances.size() >
                        std::numeric_limits<UINT64>::max() /
                            sizeof(level_view::TreeInstance))
                {
                    return E_INVALIDARG;
                }
                instanceCount = static_cast<UINT>(tree->instances.size());
                const UINT64 instanceBytes = static_cast<UINT64>(instanceCount) *
                    sizeof(level_view::TreeInstance);
                if (instanceBytes > UINT_MAX)
                    return E_INVALIDARG;
                const std::vector<level_view::TreeInstance>* instances =
                    &tree->instances;
                if (view.foliage && !view.directory.empty())
                {
                    level_view::TreeBatch& receipt =
                        receiptPool[treeIndex - 1];
                    receipt.ordinal = tree->ordinal;
                    receipt.lod = tree->lod;
                    for (std::size_t i = 0; i < tree->instances.size(); ++i)
                    {
                        std::memcpy(receipt.instances[i].data,
                            tree->instances[i].data,
                            sizeof(level_view::TreeInstance));
                    }
                    target.issuedTrees.push_back(std::move(receipt));
                    instances = &target.issuedTrees.back().instances;
                }
                hr = arena->upload(instanceBytes, 16, instanceUpload);
                if (FAILED(hr))
                    return hr;
                for (std::size_t i = 0; i < instances->size(); ++i)
                {
                    std::memcpy(instanceUpload.cpu +
                        i * sizeof(level_view::TreeInstance),
                        (*instances)[i].data,
                        sizeof(level_view::TreeInstance));
                }
                D3D12_VERTEX_BUFFER_VIEW instanceView{};
                instanceView.BufferLocation = instanceUpload.gpu;
                instanceView.SizeInBytes = static_cast<UINT>(instanceBytes);
                instanceView.StrideInBytes =
                    static_cast<UINT>(sizeof(level_view::TreeInstance));
                D3D12_VERTEX_BUFFER_VIEW views[] = { vb, instanceView };
                list->IASetVertexBuffers(0, 2, views);
            }
            else
            {
                list->IASetVertexBuffers(0, 1, &vb);
            }
            list->DrawIndexedInstanced(draw.indexCount, instanceCount,
                draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);
            target.issued.push_back(draw);
        }
        if (treeIndex != view.trees.size())
            return R5_UNEXPECTED;

        // N6 M1: rigid overlay after all static geometry, before the
        // readback transitions below. Restores the caller's root
        // signature and PSO whenever at least one rigid draw changed them.
        bool rigidDrew = false;
        const HRESULT rigidHr = rigid_.record(device, list, arena,
            view.viewProjection, view.rigid, target.issuedRigid,
            target.rigidGeneration, rigidDrew);
        if (FAILED(rigidHr))
            return rigidHr;
        if (rigidDrew)
        {
            if (surface)
            {
                const HRESULT restoreHr = surface_.prepare(device, list);
                if (FAILED(restoreHr))
                    return restoreHr;
            }
            else
            {
                list->SetGraphicsRootSignature(cache_->root());
                list->SetPipelineState(pso_);
            }
        }

        // N6 M2: skin overlay after rigid, before the readback
        // transitions below. Same restore discipline as rigid: the
        // caller rebinds its own root signature and PSO whenever at
        // least one skin draw changed them.
        bool skinDrew = false;
        const HRESULT skinHr = skin_.record(device, list, arena,
            view.viewProjection, view.skin, target.issuedSkin,
            target.skinGeneration, skinDrew);
        if (FAILED(skinHr))
            return skinHr;
        if (skinDrew)
        {
            if (surface)
            {
                const HRESULT restoreHr = surface_.prepare(device, list);
                if (FAILED(restoreHr))
                    return restoreHr;
            }
            else
            {
                list->SetGraphicsRootSignature(cache_->root());
                list->SetPipelineState(pso_);
            }
        }

        // N6 M3: hand overlay immediately after skin into the same ID,
        // colour and depth targets with depth LESS writes. Main views
        // only when armed; PiP never carries hands (enqueue validation
        // already rejects an armed PiP view, fail closed again here). The
        // stream was validated above via level_hands::validate;
        // recordHands reuses the shared skin shader, PSO and mesh cache
        // with the 0xE0000000u ID space. The 0..0.02 viewport matches
        // CRender::rmNear; the original full viewport and pipeline are
        // restored afterwards. Depth is never cleared here.
        if (view.pip)
        {
            if (view.hands.active)
                return E_INVALIDARG;
        }
        else if (view.hands.active)
        {
            if (!level_hands::validate(view))
                return E_INVALIDARG;
            D3D12_VIEWPORT handsViewport = viewport;
            handsViewport.MinDepth = 0.0f;
            handsViewport.MaxDepth = 0.02f;
            list->RSSetViewports(1, &handsViewport);
            bool handsDrew = false;
            const HRESULT handsHr = skin_.recordHands(device, list, arena,
                view.handsProjection, view.hands, target.issuedHands,
                target.handsGeneration, handsDrew);
            list->RSSetViewports(1, &viewport);
            if (FAILED(handsHr))
                return handsHr;
            if (handsDrew)
            {
                if (surface)
                {
                    const HRESULT restoreHr = surface_.prepare(device, list);
                    if (FAILED(restoreHr))
                        return restoreHr;
                }
                else
                {
                    list->SetGraphicsRootSignature(cache_->root());
                    list->SetPipelineState(pso_);
                }
            }
        }

        // Attachments stay RT/DEPTH_WRITE here; recordFrame moves them
        // to COPY_SOURCE once, after every N8 pass, per active view.
        return S_OK;
    }

    // N7 M1 deferred animated models (L): registers one stream's binding
    // geometries plus every non-null image on the recording list into the
    // frame-slot staging. Shared images dedupe inside the cache; failures
    // propagate without releasing anything (idle drain/reset owns that).
    HRESULT stageModelBindings(ID3D12GraphicsCommandList* list,
        ModelCache::Upload& upload,
        const std::vector<level_model_surface::Binding>& bindings)
    {
        for (const level_model_surface::Binding& binding : bindings)
        {
            HRESULT hr = models_.geometry(list, upload, binding.geometry);
            if (FAILED(hr))
                return hr;
            for (const auto& image : binding.images)
            {
                if (image)
                {
                    hr = models_.image(list, upload, image);
                    if (FAILED(hr))
                        return hr;
                }
            }
        }
        return S_OK;
    }

    // N7 M4 transparent: registers one draw's base image in the shared
    // frame-slot ModelCache staging plus its normal set and (Environment
    // only) reflection cube in the shared TransparentCache. Lightmap
    // draws carry no model payload and stage nothing. Failures propagate
    // without releasing anything (idle drain/reset owns the caches).
    HRESULT stageTransparentDraw(ID3D12GraphicsCommandList* list,
        ModelCache::Upload& modelUpload, TransparentCache::Upload& upload,
        const level_transparent::Draw& draw)
    {
        if (draw.family == level_transparent::Family::Lightmap)
            return S_OK;
        if (!draw.base || !draw.normals)
            return E_INVALIDARG;
        HRESULT hr = models_.image(list, modelUpload, draw.base);
        if (FAILED(hr))
            return hr;
        hr = transparent_.normals(draw.normals);
        if (FAILED(hr))
            return hr;
        if (draw.family == level_transparent::Family::Environment)
        {
            if (!draw.cube)
                return E_INVALIDARG;
            hr = transparent_.cube(list, upload, draw.cube);
            if (FAILED(hr))
                return hr;
        }
        else if (draw.cube)
        {
            return E_INVALIDARG;
        }
        return S_OK;
    }

    // N7 M1 deferred geometry + lighting (G). Sky first into the Scene
    // plane as the single RTV (no ID, no depth), then static geometry,
    // trees, rigid, skin and hands into the existing ID plus the Albedo
    // and Position planes with the original DSV and the full N6
    // viewport/scissor, then one shared DeferredPass::record into the
    // existing color target as the display. All textures stay RT around
    // the deferred call; capture runs on sampled views only, before the
    // original COPY_SOURCE transitions below.
    HRESULT recordDeferredView(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view, Slot& slot, std::size_t targetIndex)
    {
        Target& target = slot.targets[targetIndex];
        if (!level_lighting::validate(view.lighting) || !view.lighting.active)
            return E_INVALIDARG;
        if (!view.lit)
            return E_INVALIDARG;
        if (!equipmentGate(view))
        {
            return E_INVALIDARG;
        }
        if (!particleGate(view))
            return E_INVALIDARG;
        if (!forwardGate(view))
            return E_INVALIDARG;
        if (!emissiveGate(view))
            return E_INVALIDARG;
        if (!transparentGate(view))
            return E_INVALIDARG;
        if (!meadowGate(view))
            return E_INVALIDARG;
        if (!localGate(view))
            return E_INVALIDARG;
        // Same deferred gate as enqueue, fail closed on a view that
        // changed after enqueue: one shared lighting/rigid/skin
        // generation, rigid and skin on both views, hands exactly on
        // the main view (hands generation is already tied to skin by
        // level_hands validation).
        if (view.lighting.generation != view.rigid.generation ||
            view.lighting.generation != view.skin.generation)
            return E_INVALIDARG;
        if (view.staticGloss.size() != view.draws.size())
            return E_INVALIDARG;
        if (!view.rigid.active || !view.skin.active)
            return E_INVALIDARG;
        if (view.hands.active == view.pip)
            return E_INVALIDARG;
        LightTargets& light = target.light;
        const D3D12_CPU_DESCRIPTOR_HANDLE albedoRtv =
            light.rtv(LightTargets::Plane::Albedo);
        const D3D12_CPU_DESCRIPTOR_HANDLE positionRtv =
            light.rtv(LightTargets::Plane::Position);
        const D3D12_CPU_DESCRIPTOR_HANDLE accumRtv =
            light.rtv(LightTargets::Plane::Accum);
        const D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv =
            light.rtv(LightTargets::Plane::Scene);
        if (albedoRtv.ptr == 0 || positionRtv.ptr == 0 ||
            accumRtv.ptr == 0 || sceneRtv.ptr == 0)
        {
            return R5_UNEXPECTED;
        }
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, targetIndex * 3);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.dsvStride, targetIndex);
        constexpr float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        list->ClearRenderTargetView(rtv, zero, 0, nullptr);
        list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 1), zero, 0, nullptr);
        // N8 M1 1C: zero velocity on the main view only. PiP velocity
        // stays explicitly unbound (never cleared, never written here).
        if (!view.pip)
            list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 2), zero, 0, nullptr);
        list->ClearRenderTargetView(albedoRtv, zero, 0, nullptr);
        list->ClearRenderTargetView(positionRtv, zero, 0, nullptr);
        list->ClearRenderTargetView(accumRtv, zero, 0, nullptr);
        list->ClearRenderTargetView(sceneRtv, zero, 0, nullptr);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(view.width);
        viewport.Height = static_cast<float>(view.height);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(view.width);
        scissor.bottom = static_cast<LONG>(view.height);
        // N8 M1 round 5: same PiP scissor rule as recordView; every
        // restore below rebinds this rect, and the deferred resolve
        // receives it through setScissorOverride.
        if (view.pip && view.pipSampling.active)
        {
            if (!level_pip::validRect(view.pipSampling.bounds,
                    static_cast<int>(view.width),
                    static_cast<int>(view.height)))
                return E_INVALIDARG; // pip_bad_sampling_bounds
            const level_pip::Rect& b = view.pipSampling.bounds;
            scissor.left = b.x;
            scissor.top = b.y;
            scissor.right = b.x + b.width;
            scissor.bottom = b.y + b.height;
        }
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->OMSetRenderTargets(1, &sceneRtv, FALSE, nullptr);
        target.issued.clear();
        target.issuedTrees.clear();
        target.issuedRigid.clear();
        target.rigidGeneration = 0;
        target.issuedSkin.clear();
        target.skinGeneration = 0;
        target.issuedHands.clear();
        target.handsGeneration = 0;
        target.issuedEquipment.clear();
        target.equipmentGeneration = 0;
        // N7 M1 native weather (L): sky plus the optional dome into the
        // Accum plane, composited into the Scene plane. Restores the
        // G-buffer heap/root, viewport/scissor and triangle list before
        // geometry: the binds below assume the G-buffer state and never an
        // empty first draw.
        {
            const bool sampled = !view.directory.empty();
            if (!target.weatherPass)
            {
                try
                {
                    target.weatherPass = std::make_unique<WeatherPass>();
                }
                catch (...)
                {
                    return E_OUTOFMEMORY;
                }
                if (!target.weatherPass)
                    return E_OUTOFMEMORY;
            }
            std::function<HRESULT()> sunDisc;
            if (view.sunDisc && !sunDiscOmitted())
            {
                sunDisc = [&]() -> HRESULT {
                    const auto& quad = *view.sunDisc;
                    failedCall_ = "recordSunDisc";
                    if (!usableImage(device, quad.texture, quad.opaque ? ImageUse::moon : ImageUse::sun, view.frame))
                        return S_OK;
                    HRESULT hr = recordPostPpNoise(device, list, quad.texture, target.sunImage);
                    if (hr != S_OK)
                        return FAILED(hr) ? hr : R5_UNEXPECTED;
                    auto& pass = quad.opaque ? moonDisc_ : sunDisc_;
                    ID3D12Resource* texture = target.sunImage.texture.Get();
                    hr = pass.record(device, list, static_cast<unsigned>((&slot - &slots_[0]) * 2 + targetIndex),
                        light.texture(LightTargets::Plane::Accum), texture, texture, view.viewProjection, quad);
                    if (FAILED(hr))
                        return hr;
                    frameRow("LEVELSUNDISC %u %u %s issued=1", view.frame, view.play, view.pip ? "pip" : "main");
                    return S_OK;
                };
            }
            const HRESULT weatherHr = target.weatherPass->record(device, list,
                view.weather, view.width, view.height,
                light.texture(LightTargets::Plane::Accum), accumRtv, sceneRtv,
                sampled, target.weatherUpload, sunDisc);
            if (FAILED(weatherHr))
                return weatherHr;
            const HRESULT weatherRestoreHr =
                gbufferSurface_.prepare(device, list, true);
            if (FAILED(weatherRestoreHr))
                return weatherRestoreHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }
        D3D12_CPU_DESCRIPTOR_HANDLE geometryRtvs[3] = {
            rtv, albedoRtv, positionRtv,
        };
        list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
        D3D12_GPU_DESCRIPTOR_HANDLE pipWindTable{};
        if (level_view::treeWindEnabled(view))
        {
            const HRESULT windHr = gbufferSurface_.prepareTreeWind(device, view, pipWindTable);
            if (FAILED(windHr))
                return windHr;
        }
        std::vector<level_view::TreeBatch> receiptPool;
        try
        {
            target.issued.reserve(view.draws.size());
            if (view.foliage && !view.directory.empty())
            {
                target.issuedTrees.reserve(view.trees.size());
                receiptPool.resize(view.trees.size());
                for (std::size_t i = 0; i < view.trees.size(); ++i)
                    receiptPool[i].instances.resize(
                        view.trees[i].instances.size());
            }
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        target.movingTrees.clear();
        std::size_t treeIndex = 0;
        for (const level_view::Draw& draw : view.draws)
        {
            const level_view::TreeBatch* tree = nullptr;
            if (treeIndex < view.trees.size())
            {
                const level_view::TreeBatch& next = view.trees[treeIndex];
                if (next.ordinal < draw.ordinal)
                    return R5_UNEXPECTED;
                if (next.ordinal == draw.ordinal)
                {
                    tree = &next;
                    ++treeIndex;
                }
            }
            ID3D12Resource* vertex = nullptr;
            ID3D12Resource* indexBuffer = nullptr;
            UINT64 vertexBytes = 0;
            UINT64 indexBytes = 0;
            HRESULT hr = levelLookup(false, false, draw.vb, &vertex, &vertexBytes);
            if (FAILED(hr))
                return hr;
            hr = levelLookup(false, true, draw.ib, &indexBuffer, &indexBytes);
            if (FAILED(hr))
                return hr;
            const UINT64 vertexEnd = static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
            const UINT64 indexEnd = static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
            if (vertexBytes > UINT_MAX || indexBytes > UINT_MAX ||
                vertexEnd > vertexBytes / draw.stride ||
                indexEnd > indexBytes / sizeof(std::uint16_t))
            {
                return E_INVALIDARG;
            }

            hr = gbufferSurface_.bind(list, arena, view, draw, tree, pipWindTable);
            if (FAILED(hr))
                return hr;
            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = vertex->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(vertexBytes);
            vb.StrideInBytes = draw.stride;
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(indexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            list->IASetIndexBuffer(&ib);
            UINT instanceCount = 1;
            UploadSlice instanceUpload{};
            if (tree != nullptr)
            {
                if (tree->instances.empty() ||
                    tree->instances.size() > std::numeric_limits<UINT>::max() ||
                    tree->instances.size() >
                        std::numeric_limits<UINT64>::max() /
                            sizeof(level_view::TreeInstance))
                {
                    return E_INVALIDARG;
                }
                instanceCount = static_cast<UINT>(tree->instances.size());
                const UINT64 instanceBytes = static_cast<UINT64>(instanceCount) *
                    sizeof(level_view::TreeInstance);
                if (instanceBytes > UINT_MAX)
                    return E_INVALIDARG;
                const std::vector<level_view::TreeInstance>* instances =
                    &tree->instances;
                if (view.foliage && !view.directory.empty())
                {
                    level_view::TreeBatch& receipt =
                        receiptPool[treeIndex - 1];
                    receipt.ordinal = tree->ordinal;
                    receipt.lod = tree->lod;
                    for (std::size_t i = 0; i < tree->instances.size(); ++i)
                    {
                        std::memcpy(receipt.instances[i].data,
                            tree->instances[i].data,
                            sizeof(level_view::TreeInstance));
                    }
                    target.issuedTrees.push_back(std::move(receipt));
                    instances = &target.issuedTrees.back().instances;
                }
                hr = arena->upload(instanceBytes, 16, instanceUpload);
                if (FAILED(hr))
                    return hr;
                for (std::size_t i = 0; i < instances->size(); ++i)
                {
                    std::memcpy(instanceUpload.cpu +
                        i * sizeof(level_view::TreeInstance),
                        (*instances)[i].data,
                        sizeof(level_view::TreeInstance));
                }
                D3D12_VERTEX_BUFFER_VIEW instanceView{};
                instanceView.BufferLocation = instanceUpload.gpu;
                instanceView.SizeInBytes = static_cast<UINT>(instanceBytes);
                instanceView.StrideInBytes =
                    static_cast<UINT>(sizeof(level_view::TreeInstance));
                D3D12_VERTEX_BUFFER_VIEW views[] = { vb, instanceView };
                list->IASetVertexBuffers(0, 2, views);
                if (view.windMotion && level_view::treeWindEnabled(view) &&
                    level_pip_wind::moving(tree->wind.variant))
                {
                    target.movingTrees.push_back({{vb, instanceView}, ib, draw.indexCount,
                        instanceCount, draw.firstIndex, static_cast<INT>(draw.baseVertex),
                        tree->wind.variant == level_pip_wind::Variant::Branch});
                }
            }
            else
            {
                list->IASetVertexBuffers(0, 1, &vb);
            }
            list->DrawIndexedInstanced(draw.indexCount, instanceCount,
                draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);
            target.issued.push_back(draw);
        }
        if (treeIndex != view.trees.size())
            return R5_UNEXPECTED;
        if (level_view::treeWindEnabled(view))
        {
            const HRESULT restoreHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(restoreHr))
                return restoreHr;
        }

        // N7 M1 deferred animated models (L): register every binding
        // geometry plus each non-null image on this list into the shared
        // frame-slot staging before the animated draws that look them up.
        HRESULT modelHr = stageModelBindings(list, slot.modelUpload,
            view.modelSurface.rigid);
        if (FAILED(modelHr))
            return modelHr;
        modelHr = stageModelBindings(list, slot.modelUpload,
            view.modelSurface.skin);
        if (FAILED(modelHr))
            return modelHr;
        modelHr = stageModelBindings(list, slot.modelUpload,
            view.modelSurface.hands);
        if (FAILED(modelHr))
            return modelHr;
        modelHr = stageModelBindings(list, slot.modelUpload,
            view.equipmentBindings);
        if (FAILED(modelHr))
            return modelHr;

        bool rigidDrew = false;
        HRESULT rigidHr = gbufferRigid_.record(device, list, arena,
            view.viewProjection, view.rigid, target.issuedRigid,
            target.rigidGeneration, rigidDrew, view.lighting.view,
            &models_, &view.modelSurface.rigid, view.modelSurface.worldLensVP);
        if (FAILED(rigidHr))
            return rigidHr;
        if (rigidDrew)
        {
            const HRESULT restoreHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(restoreHr))
                return restoreHr;
        }

        bool skinDrew = false;
        HRESULT skinHr = gbufferSkin_.record(device, list, arena,
            view.viewProjection, view.skin, target.issuedSkin,
            target.skinGeneration, skinDrew, view.lighting.view,
            &models_, &view.modelSurface.skin);
        if (FAILED(skinHr))
            return skinHr;
        if (skinDrew)
        {
            const HRESULT restoreHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(restoreHr))
                return restoreHr;
        }

        // N7 M4 meadow (L): after all opaque camera geometry (world skin
        // above) and before the PiP/hands viewport below. Stages every
        // base/hemi image in the shared frame-slot ModelCache, then draws
        // LOD quads first and grass batches into the real G-buffer MRT
        // triple with the DSV and the full viewport. Restores the
        // G-buffer binding, MRT/DSV, viewport/scissor and triangle list
        // after. Records on every meadow-active view, even empty and
        // unsampled.
        if (view.meadow.active)
        {
            for (const level_meadow::Lod& lod : view.meadow.lods)
            {
                if (!lod.base || !lod.hemi)
                    return E_INVALIDARG;
                HRESULT stageHr = models_.image(list, slot.modelUpload,
                    lod.base);
                if (FAILED(stageHr))
                    return stageHr;
                stageHr = models_.image(list, slot.modelUpload, lod.hemi);
                if (FAILED(stageHr))
                    return stageHr;
            }
            for (const level_meadow::Grass& batch : view.meadow.batches)
            {
                if (!batch.base)
                    return E_INVALIDARG;
                const HRESULT stageHr = models_.image(list,
                    slot.modelUpload, batch.base);
                if (FAILED(stageHr))
                    return stageHr;
            }
            const bool meadowSampled = !view.directory.empty();
            const HRESULT meadowHr = meadow_.record(device, list,
                target.meadowTarget, view, models_, geometryRtvs, dsv,
                meadowSampled);
            if (FAILED(meadowHr))
                return meadowHr;
            const HRESULT meadowRestoreHr =
                gbufferSurface_.prepare(device, list, true);
            if (FAILED(meadowRestoreHr))
                return meadowRestoreHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
        }

        // R4 copies world depth after LOD/detail geometry and before the
        // compressed main HUD draws. The companion PiP view has its own DSV.
        auto& heat = target.thermal;
        heat.valid = false;
        heat.blur.Reset();
        const auto& optics = view.reticle;
        const bool thermal = !view.pip && optics.active && optics.r4.valid &&
            r5_reticle::r4ReticleEnabled() && r5_audit::nativeOnlyRequested() &&
            r5_reticle::lensLayersEnabled() && r5_reticle::r4AcesOrderEnabled() &&
            r5_reticle::lensTraceMode() == 0 && scopeGrade(view) &&
            previousDisplayBlur_ && previousDisplayBlur_->GetDesc().Width == view.width / 2 &&
            previousDisplayBlur_->GetDesc().Height == view.height / 2 &&
            std::any_of(optics.draws.begin(), optics.draws.end(), [&](const auto& draw) {
                return level_reticle::usesThermalPixelShader(draw, optics.exports);
            });
        if (!thermal)
            heat = {};
        std::vector<level_scope_depth::Vertex> scopeDepthVertices;
        if (!view.pip && gradePresentEnabled() && !legacyN7Mode() &&
            !postTraceTestEnabled() && ScopeDepthPass::enabled() &&
            (thermal || level_reticle::hasEligibleGenericDraws(view.reticle)))
        {
            try
            {
                std::string reticleError;
                if (!level_reticle::validateStream(view.reticle, reticleError) ||
                    !level_scope_depth::buildVertices(view.reticle, scopeDepthVertices, thermal))
                    return E_INVALIDARG;
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }
            if (!scopeDepthVertices.empty())
            {
                const HRESULT hr = ScopeDepthPass::snapshot(
                    device, list, target.depth.Get(), target.scopeWorldDepth);
                if (FAILED(hr))
                    return hr;
                if (thermal)
                {
                    // R4 element 0 precedes the hands. Keep the world IDs and Position
                    // behind glass by rejecting HUD fragments there until the restore.
                    auto hud = viewport;
                    hud.MinDepth = 0.f;
                    hud.MaxDepth = 0.02f;
                    const HRESULT prime = thermalGlass_.record(device, list, *arena,
                        target.scopeWorldDepth.Get(), dsv, hud, scissor, scopeDepthVertices);
                    if (FAILED(prime))
                        return prime;
                    list->RSSetViewports(1, &viewport);
                    const HRESULT prepare = gbufferSurface_.prepare(device, list, true);
                    if (FAILED(prepare))
                        return prepare;
                }
                list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
            }
        }

        if (view.pip)
        {
            if (view.hands.active)
                return E_INVALIDARG;
        }
        else if (view.hands.active)
        {
            if (!level_hands::validate(view))
                return E_INVALIDARG;
            D3D12_VIEWPORT handsViewport = viewport;
            handsViewport.MinDepth = 0.0f;
            handsViewport.MaxDepth = 0.02f;
            list->RSSetViewports(1, &handsViewport);
            bool handsDrew = false;
            const bool particleHud = std::any_of(view.equipmentBindings.begin(),
                view.equipmentBindings.end(), [](const auto& b) { return level_model_surface::hudParticle(b.mode); });
            const HRESULT handsHr = particleHud ?
                gbufferSkin_.recordParticleHud(device, list, arena, view, &models_,
                    target.issuedHands, target.handsGeneration,
                    target.issuedEquipment, target.equipmentGeneration) :
                gbufferSkin_.recordHands(device, list, arena,
                view.handsProjection, view.hands, target.issuedHands,
                target.handsGeneration, handsDrew, view.lighting.view,
                &models_, &view.modelSurface.hands);
            if (FAILED(handsHr))
            {
                list->RSSetViewports(1, &viewport);
                return handsHr;
            }
            bool equipmentDrew = particleHud;
            HRESULT equipmentHr = S_OK;
            if (view.equipment.active && !particleHud)
            {
                equipmentHr = gbufferSkin_.recordEquipment(
                    device, list, arena, view.handsProjection,
                    view.equipment, target.issuedEquipment,
                    target.equipmentGeneration, equipmentDrew,
                    view.lighting.view, &models_, &view.equipmentBindings);
            }
            list->RSSetViewports(1, &viewport);
            if (FAILED(equipmentHr))
                return equipmentHr;
            if (handsDrew || equipmentDrew)
            {
                const HRESULT restoreHr = gbufferSurface_.prepare(device, list, true);
                if (FAILED(restoreHr))
                    return restoreHr;
            }
        }

        if (const HRESULT depthHr = snapshotPostDofDepth(device, list, view, target, geometryRtvs, dsv);
            FAILED(depthHr))
            return depthHr;

        if (!scopeDepthVertices.empty())
        {
            // DOF keeps its post-HUD snapshot. Only the live DSV receives
            // the world depth under the glass, before deferred consumers.
            auto& restore = thermal ? thermalRestore_ : scopeDepth_;
            const HRESULT hr = restore.record(device, list, *arena, target.scopeWorldDepth.Get(),
                dsv, viewport, scissor, scopeDepthVertices);
            if (FAILED(hr))
                return hr;
            target.scopeDepthRestored = true;
            list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
            const HRESULT restoreHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(restoreHr))
                return restoreHr;
        }

        // N7 M4 native wallmarks (A): after all opaque camera geometry and
        // the restored hands viewport, before sun-shader work and lighting.
        // The pass reads the existing R32 ID as PS SRV, writes only Albedo
        // RGB with source-alpha blending, and restores the G-buffer binding.
        // N8 M3 engine wallmarks: R4 draws them before the level wmarks.
        if (auto& dynamic = dynamicWallmarks_[view.pip ? 1 : 0]; dynamic && dynamic->frame == view.frame)
        {
            failedCall_ = "recordDynamicWallmarks";
            const HRESULT dynamicHr = recordDynamicWallmarks(
                device, list, recordingSlot_, *dynamic, albedoRtv, dsv, viewport, scissor);
            dynamic.reset();
            if (FAILED(dynamicHr))
                return dynamicHr;
            const HRESULT dynamicRestoreHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(dynamicRestoreHr))
                return dynamicRestoreHr;
            list->OMSetRenderTargets(3, geometryRtvs, FALSE, &dsv);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }

        if (view.wallmarks.active)
        {
            const HRESULT wallmarkHr = wallmark_.record(
                list, arena, view, target.wallmarkTarget, target.id.Get(),
                albedoRtv, dsv, viewport, scissor);
            if (FAILED(wallmarkHr))
                return wallmarkHr;
            const HRESULT wallmarkRestoreHr =
                gbufferSurface_.prepare(device, list, true);
            if (FAILED(wallmarkRestoreHr))
                return wallmarkRestoreHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }

        // N7 M2 sun shadows (L): after all geometry including models,
        // before the lighting resolve. Revalidates the stream, draws the
        // three cascades, then restores the G-buffer heap/root plus the
        // full viewport/scissor/topology so the deferred pass below and
        // the next view (main after a PiP) rebind cleanly. Inactive views
        // record nothing. The pre-record check takes the published O(1)
        // model path: the full rehash ran at publication.
        {
            const bool shadowSampled = !view.directory.empty();
            const std::uint32_t shadowImages = static_cast<std::uint32_t>(
                level_texture::instance().names.size());
            const level_peaks::ViewScope peakView(view.pip);
            if (!level_shadow::validatePublished(view.shadows,
                    level_catalog::instance(), shadowImages))
            {
                return E_INVALIDARG;
            }
            if (view.shadows.active && !shadowGate(view))
                return E_INVALIDARG;
            if (view.shadows.active)
            {
                // N7 M2 models (L): stage every shadow-model alpha image
                // on this same list into the retired frame slot before
                // the shadow record, after all camera geometry and
                // uploads above. Failures propagate without releasing
                // anything: idle drain/reset owns the cache.
                for (unsigned cascade = 0; cascade < 3; ++cascade)
                {
                    for (const level_shadow_model::Draw& model :
                        view.shadows.cascades[cascade].models)
                    {
                        if (model.alpha)
                        {
                            const HRESULT stageHr = models_.image(list,
                                slot.modelUpload, model.alpha);
                            if (FAILED(stageHr))
                                return stageHr;
                        }
                    }
                }
                const HRESULT shadowHr = shadow_.record(device, list,
                    view.shadows, target.shadowTargets, shadowSampled,
                    target.shadowIssued, arena, target.treeIssued,
                    models_, target.modelIssued
#if defined(OGSR_N7_SHADOW_CONTROLS)
                    , target.shadowControl
#endif
                    );
                if (FAILED(shadowHr))
                    return shadowHr;
                const HRESULT shadowRestoreHr = gbufferSurface_.prepare(device,
                    list, true);
                if (FAILED(shadowRestoreHr))
                    return shadowRestoreHr;
                list->RSSetViewports(1, &viewport);
                list->RSSetScissorRects(1, &scissor);
                list->IASetPrimitiveTopology(
                    D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            }
        }

        // R4 render_rain: the rain occlusion map for the wet-surface passes of
        // the deferred record, drawn like one local shadow volume.
        if (view.storm && view.storm->wet)
        {
            const level_storm::Wet& wet = *view.storm->wet;
            const std::uint32_t wetImages = static_cast<std::uint32_t>(
                level_texture::instance().names.size());
            const level_peaks::ViewScope peakView(view.pip);
            if (!level_shadow::validateDraws(wet.map, level_catalog::instance(), wetImages, false) ||
                level_shadow::branchWithoutWind(wet.map, wet.wind))
                return E_INVALIDARG;
            for (const level_shadow_model::Draw& model : wet.map.models)
            {
                if (model.alpha)
                {
                    const HRESULT stageHr = models_.image(list, slot.modelUpload, model.alpha);
                    if (FAILED(stageHr))
                        return stageHr;
                }
            }
            D3D12_CPU_DESCRIPTOR_HANDLE rainDsv{};
            HRESULT wetHr = deferred_.wet().prepareMap(device, wet.edge, rainDsv);
            if (FAILED(wetHr))
                return wetHr;
            std::vector<std::uint32_t> statics, trees, casters;
            wetHr = shadow_.recordLocal(device, list, wet.generation, wet.wind, wet.map, wet.edge,
                rainDsv, false, statics, arena, trees, models_, casters);
            if (FAILED(wetHr))
                return wetHr;
            deferred_.wet().mapRecorded();
            wetHr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(wetHr))
                return wetHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }

        // N7 local (L): after the sun cascades, before the lighting
        // resolve. Stages the spot cookie plus every volume graph's
        // model alpha images in the shared frame-slot ModelCache, then
        // records every volume in order into its ordinal slice via
        // ShadowPass::recordLocal with the real sun wind — even empty
        // graphs, unsampled too (which draws with no receipts). Sampled
        // nonempty views capture into the per-view capture afterwards;
        // the G-buffer binding, viewport/scissor and triangle list are
        // restored after, matching the sun block above. The shared
        // depth array rides the deferred record below only when this
        // view is active and nonempty, null otherwise.
        ID3D12Resource* localDepth = nullptr;
        level_local::Batches batches;
        std::function<HRESULT(std::uint32_t)> renderBatch;
        LocalTargets* batchMaps = nullptr;
        if (view.local.active && !view.local.volumes.empty())
        {
            if (view.local.volumes.size() > level_local::kMaxTotalVolumes)
                return E_INVALIDARG;
            const std::shared_ptr<const level_model_surface::Image>
                spotCookies[2] = {view.local.cookie, view.local.cookie2};
            for (const auto& spotCookie : spotCookies)
            {
                if (spotCookie)
                {
                    const HRESULT cookieHr = models_.image(list,
                        slot.modelUpload, spotCookie);
                    if (FAILED(cookieHr))
                        return cookieHr;
                }
            }
            const std::uint32_t localImages = static_cast<std::uint32_t>(
                level_texture::instance().names.size());
            try
            {
                target.localIssued.resize(view.local.volumes.size());
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
            LocalTargets& maps = localTargets(view.local);
            batchMaps = &maps;
            const bool localSampled = !view.directory.empty();
            // One lamp batch into the shadow slices; further batches run inside deferred_.record.
            if (!level_local::planBatches(view.local.volumes, batches))
                return E_INVALIDARG;
            renderBatch = [&, localImages, batchMaps, localSampled](std::uint32_t batch) -> HRESULT
            {
                for (std::size_t volume = batches.first(batch);
                    volume < batches.end[batch]; ++volume)
                {
                    const level_local::Volume& entry =
                        view.local.volumes[volume];
                    if (entry.ordinal != static_cast<std::uint32_t>(volume))
                        return E_INVALIDARG;
                    const level_peaks::ViewScope peakView(view.pip);
                    if (!level_shadow::validateDraws(entry.graph,
                            level_catalog::instance(), localImages, false) ||
                        level_shadow::branchWithoutWind(entry.graph, view.shadows.wind))
                    {
                        return E_INVALIDARG;
                    }
                    for (const level_shadow_model::Draw& model :
                        entry.graph.models)
                    {
                        if (model.alpha)
                        {
                            const HRESULT stageHr = models_.image(list,
                                slot.modelUpload, model.alpha);
                            if (FAILED(stageHr))
                                return stageHr;
                        }
                    }
                    LocalIssuedVolume& receipts = target.localIssued[volume];
                    const HRESULT localHr = shadow_.recordLocal(device, list,
                        view.local.generation, view.shadows.wind, entry.graph,
                        entry.edge, batchMaps->dsv(static_cast<UINT>(volume - batches.first(batch))),
                        localSampled, receipts.statics, arena, receipts.trees,
                        models_, receipts.models);
                    if (FAILED(localHr))
                        return localHr;
                }
                return S_OK;
            };
            const HRESULT firstBatchHr = renderBatch(0);
            if (FAILED(firstBatchHr))
                return firstBatchHr;
            const HRESULT localRestoreHr =
                gbufferSurface_.prepare(device, list, true);
            if (FAILED(localRestoreHr))
                return localRestoreHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            // Depth dumps hold one batch; the issued receipts cover all.
            if (localSampled && view.local.volumes.size() <= level_local::kMaxVolumes)
            {
                const HRESULT captureHr = maps.capture(list, view.local,
                    target.localCapture);
                if (FAILED(captureHr))
                    return captureHr;
            }
            localDepth = maps.texture();
        }

        // N7 M4 particles: stage every stream image (including Phase 3)
        // through the shared ModelCache once/cached before Resolve binds
        // the Position plane as a readable input.
        if (view.particles.active)
        {
            for (const level_particles::Draw& draw : view.particles.draws)
            {
                if (!draw.image)
                    return E_INVALIDARG;
                const HRESULT stageHr = models_.image(list,
                    slot.modelUpload, draw.image);
                if (FAILED(stageHr))
                    return stageHr;
            }
        }

        // N7 M4 water: stage every water image in the shared frame-slot
        // ModelCache upload before the deferred pass records, so t6..t9
        // resolve from registered borrowed resources.
        if (view.forward.active)
        {
            for (const level_forward::Draw& draw : view.forward.draws)
            {
                if (draw.kind != level_forward::Kind::Water)
                    continue;
                for (const auto& image : draw.waterImages)
                {
                    if (!image)
                        return E_INVALIDARG;
                    const HRESULT stageHr = models_.image(list,
                        slot.modelUpload, image);
                    if (FAILED(stageHr))
                        return stageHr;
                }
            }
        }

        // N7 M4 emissive: stage every base image in the shared
        // frame-slot ModelCache upload before the deferred pass
        // records, so the pass resolves from registered resources. The
        // cache dedupes shared images: no double counting.
        if (view.emissive.active)
        {
            for (const level_emissive::Draw& draw : view.emissive.draws)
            {
                if (!draw.base)
                    return E_INVALIDARG;
                const HRESULT stageHr = models_.image(list,
                    slot.modelUpload, draw.base);
                if (FAILED(stageHr))
                    return stageHr;
                if (draw.numbers)
                {
                    const HRESULT numbersHr = models_.image(list,
                        slot.modelUpload, draw.numbers);
                    if (FAILED(numbersHr))
                        return numbersHr;
                }
            }
        }

        // N7 M4 transparent: stage every sorted and distort draw's base
        // image through the shared ModelCache plus the normal sets and
        // Environment cubes through the shared TransparentCache, before
        // the deferred pass records (begin resolves from registered
        // resources). Shared payloads dedupe inside the caches.
        if (view.transparent.active)
        {
            for (const level_transparent::Draw& draw :
                view.transparent.sorted)
            {
                const HRESULT stageHr = stageTransparentDraw(list,
                    slot.modelUpload, slot.transparentUpload, draw);
                if (FAILED(stageHr))
                    return stageHr;
            }
            for (const level_transparent::Draw& draw :
                view.transparent.priority)
            {
                const HRESULT stageHr = stageTransparentDraw(list,
                    slot.modelUpload, slot.transparentUpload, draw);
                if (FAILED(stageHr))
                    return stageHr;
            }
            for (const level_transparent::Draw& draw :
                view.transparent.hud)
            {
                const HRESULT stageHr = stageTransparentDraw(list,
                    slot.modelUpload, slot.transparentUpload, draw);
                if (FAILED(stageHr))
                    return stageHr;
            }
            for (const level_transparent::Draw& draw :
                view.transparent.distort)
            {
                const HRESULT stageHr = stageTransparentDraw(list,
                    slot.modelUpload, slot.transparentUpload, draw);
                if (FAILED(stageHr))
                    return stageHr;
            }
        }

        const D3D12_CPU_DESCRIPTOR_HANDLE displayRtv =
            offset(rtv, slot.rtvStride, 1);
        const ShadowTargets* receiverShadows =
            view.receiver.active ? &target.shadowTargets : nullptr;
        FxCapture* fxCapture = view.wallmarks.active &&
            !view.directory.empty() ? &target.fxCapture : nullptr;
        ParticlePass* particlePass =
            view.particles.active ? &particles_ : nullptr;
        ParticlePass::Target* particleTarget =
            view.particles.active ? &target.particleTarget : nullptr;
        const level_particles::Stream* particleStream =
            view.particles.active ? &view.particles : nullptr;
        DistortionPass* distortionPass =
            view.particles.active ? &distortion_ : nullptr;
        DistortionPass::Target* distortionTarget =
            view.particles.active ? &target.distortionTarget : nullptr;
        ForwardPass* forwardPass =
            view.forward.active ? &forward_ : nullptr;
        ForwardPass::Target* forwardTarget =
            view.forward.active ? &target.forwardTarget : nullptr;
        const level_view::View* forwardView =
            view.forward.active ? &view : nullptr;
        deferred_.setPuddleSky(target.weatherUpload.sky(0), target.weatherUpload.sky(1));
        const bool forwardWater = view.forward.active &&
            ForwardPass::hasWater(view.forward);
        WaterPipeline* waterPipeline =
            forwardWater ? &water_ : nullptr;
        ID3D12Resource* waterSky0 =
            forwardWater ? target.weatherUpload.sky(0) : nullptr;
        ID3D12Resource* waterSky1 =
            forwardWater ? target.weatherUpload.sky(1) : nullptr;
        // N7 M4 emissive: the pass records on every emissive-active
        // view (sampled or not) inside the deferred pass. Inactive views
        // pass nulls and record nothing; the deferred pass revalidates
        // the stream against forwardView before recording.
        EmissivePass* emissivePass =
            view.emissive.active ? &emissive_ : nullptr;
        EmissiveTarget* emissiveTarget =
            view.emissive.active ? &target.emissiveTarget : nullptr;
        std::vector<std::uint32_t>* emissiveIssued =
            view.emissive.active ? &target.emissiveIssued : nullptr;
        ShadowModels* emissiveMeshes =
            view.emissive.active ? &shadow_.modelCache() : nullptr;
        // N7 M4 transparent: the pass, per-view target and shared cache
        // ride the deferred record on every transparent-active view
        // (sampled or not). Inactive views pass nulls and record nothing;
        // the deferred pass revalidates the stream before recording.
        TransparentPass* transparentPass =
            view.transparent.active ? &transparentPass_ : nullptr;
        TransparentPass::Target* transparentTarget =
            view.transparent.active ? &target.transparentTarget : nullptr;
        const TransparentCache* transparentCache =
            view.transparent.active ? &transparent_ : nullptr;
        // Rest-of-M1: with the grade token on, the deferred display
        // writes linear colour and the grade pass applies the single
        // display map; otherwise the provisional SDR map stays, so
        // every frame is mapped exactly once either way.
        deferred_.setDisplayLinear(gradePresentEnabled());
        // Rain streaks sample the previous main frame's blur_4, as R4 does. A
        // resize recreates a slot's targets, so only a same-sized one is bound.
        const auto stormBlur = postBlur_.output(lastBlurSlot_, BlurImage::blur4);
        const level_view::View* mainView = findView(false);
        deferred_.setStormBlur(mainView && stormBlur.extent.width == mainView->width / 4 &&
                stormBlur.extent.height == mainView->height / 4 ? stormBlur.resource : nullptr);
        static const bool forwardEncoded = r5_audit::nativeOnlyRequested() && !exactToken(L"-level_forward_linear");
        deferred_.setForwardEncoded(forwardEncoded);
        // R4's volumetric sun, main view only; O1's combine adds it with the lamp cones.
        if (const auto& volumetric = view.postShafts.volumetric; volumetric.selected && !view.pip)
        {
            failedCall_ = "prepareVolumetric";
            if (const HRESULT sunHr = deferred_.prepareVolumetric(device); FAILED(sunHr))
                return sunHr;
            failedCall_ = "sunVolume.begin";
            if (const HRESULT sunHr = sunVolume_.ensure(device); FAILED(sunHr))
                return sunHr;
            if (const HRESULT sunHr = target.sunVolume.begin(device, view.width, view.height); FAILED(sunHr))
                return sunHr;
            deferred_.setSunVolume(&sunVolume_, &target.sunVolume, &volumetric);
        }
        else
        {
            deferred_.setSunVolume(nullptr, nullptr, nullptr);
            target.sunVolume.reset(); // the slot has retired
        }
        deferred_.setSsr(&view.ssr, view.pip, view.frame);
        deferred_.setCones(view.local.cones ? &target.cones : nullptr);
        const bool liveParity = mainParityFor(view);
        static const auto pointRawOverride = mainParityOverride(L"OGSR_N8_POINT_RAW");
        static const auto heightFogOverride = mainParityOverride(L"OGSR_N8_MAIN_HEIGHT_FOG");
        const bool pointRaw = level_deferred::pointRawForView(
            level_view::mainParityRequested(pointRawOverride, liveParity), gradePresentEnabled(), !view.pip);
        bool heightFog = level_deferred::heightFogForView(
            level_view::mainParityRequested(heightFogOverride, liveParity), gradePresentEnabled(), !view.pip,
            !liveParity || view.mainParity->heightFog);
        // M3: R4 runs the same combine_1 (height fog, gamma-space mix) for
        // the scope view. mainParity is set on the PiP view by the same capture.
        static const bool fogItemsOmitted = exactToken(L"-s0omit"); // both, for base comparisons
        static const bool scopeFogOmitted = fogItemsOmitted || exactToken(L"-s11omit");
        // Lead 44A: native only; hybrid keeps its M1 output.
        if (r5_audit::nativeOnlyRequested() && view.pip && !scopeFogOmitted && gradePresentEnabled() && heightFogOverride != L'0' &&
            view.mainParity.has_value() && view.mainParity->heightFog)
        {
            heightFog = true;
        }
        static const bool skyBlendOmitted = fogItemsOmitted || exactToken(L"-s10omit");
        const bool skyBlend = r5_audit::nativeOnlyRequested() && view.weather.active && !skyBlendOmitted;
        deferred_.setScissorOverride(
            (view.pip && view.pipSampling.active) ? &scissor : nullptr);
        const LocalBatchDraw batchDraw{&renderBatch, [](void* context, std::uint32_t batch) -> HRESULT
        {
            return (*static_cast<std::function<HRESULT(std::uint32_t)>*>(context))(batch);
        }};
        D3D12_CPU_DESCRIPTOR_HANDLE heatRtv{};
        if (thermal && target.scopeDepthRestored) {
            heat.blur = previousDisplayBlur_;
            HRESULT result = thermalResolve_.record(device, list, arena, view, target.id.Get(), heat);
            if (FAILED(result)) return result;
            heatRtv = heat.rtv->GetCPUDescriptorHandleForHeapStart();
        }
        if (particlePass) particlePass->thermalRtv = heatRtv;
        if (transparentPass) transparentPass->thermalRtv = heatRtv;
        HRESULT hr = deferred_.record(device, list, light, target.id.Get(),
            displayRtv, view.lighting, target.upload, view.atmosphere.fogNear,
            view.atmosphere.fogFar, target.weatherUpload.environment(0),
            target.weatherUpload.environment(1), view.direct, view.receiver,
            receiverShadows, target.depth.Get(), fxCapture,
            arena, particlePass, particleTarget, particleStream,
            view.viewProjection, &models_, target.particlePositionSrv, dsv,
            distortionPass, distortionTarget, forwardPass, forwardTarget,
            forwardView, waterPipeline, waterSky0, waterSky1,
            emissivePass, emissiveTarget, emissiveIssued, emissiveMeshes,
            transparentPass, transparentTarget, transparentCache,
            localDepth, pointRaw, heightFog, skyBlend, &batchDraw);
        if (FAILED(hr))
            return hr;
        // Restore the G-buffer heaps/root plus viewport/topology for the
        // next view (the main after a PiP): recordView rebinds its own
        // RTVs, but the heaps and root are the deferred pass's now.
        hr = gbufferSurface_.prepare(device, list, true);
        if (FAILED(hr))
            return hr;
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (!view.directory.empty())
        {
            hr = light.capture(list);
            if (FAILED(hr))
                return hr;
        }

        // Attachments stay RT/DEPTH_WRITE here; recordFrame moves them
        // to COPY_SOURCE once, after every N8 pass, per active view.
        return S_OK;
    }

    HRESULT copyAttachments(ID3D12GraphicsCommandList* list, Target& target)
    {
        if (!target.idReadback.resource || !target.colorReadback.resource ||
            !target.depthReadback.resource)
        {
            return R5_UNEXPECTED;
        }
        copyToReadback(list, target.idReadback.resource.Get(),
            target.idReadback.footprint, target.id.Get());
        copyToReadback(list, target.colorReadback.resource.Get(),
            target.colorReadback.footprint, target.color.Get());
        copyToReadback(list, target.depthReadback.resource.Get(),
            target.depthReadback.footprint, target.depth.Get());
        // Rest-of-M1: sampled velocity readback. The velocity target
        // is back in RENDER_TARGET state after the temporal resolve,
        // so it transitions around its own copy like the post trace.
        if (target.velocityReadback.resource && target.velocity)
        {
            D3D12_RESOURCE_BARRIER toCopy = transition(target.velocity.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toCopy);
            copyToReadback(list, target.velocityReadback.resource.Get(),
                target.velocityReadback.footprint, target.velocity.Get());
            D3D12_RESOURCE_BARRIER back = transition(target.velocity.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &back);
        }
        // N8 M1 scope audit: sampled scope target (PiP only), in
        // RENDER_TARGET state after recordPipResolve.
        if (target.scopeReadback.resource && target.scope &&
            target.scopeValid)
        {
            D3D12_RESOURCE_BARRIER toCopy = transition(target.scope.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toCopy);
            copyToReadback(list, target.scopeReadback.resource.Get(),
                target.scopeReadback.footprint, target.scope.Get());
            D3D12_RESOURCE_BARRIER back = transition(target.scope.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &back);
        }
        // Rest-of-M1: sampled FP16 post trace (main target only; the
        // PiP target never allocates post scratch). The scratch is in
        // RENDER_TARGET state after recordPost, unlike the attachments
        // above, so it transitions around its own copy.
        if (!target.postSceneCaptured && target.postReadback.resource && target.postFinalIndex >= 0 &&
            target.postScratch[target.postFinalIndex])
        {
            ID3D12Resource* scratch =
                target.postScratch[target.postFinalIndex].Get();
            D3D12_RESOURCE_BARRIER toCopy = transition(scratch,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toCopy);
            copyToReadback(list, target.postReadback.resource.Get(),
                target.postReadback.footprint, scratch);
            D3D12_RESOURCE_BARRIER back = transition(scratch,
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &back);
        }
        return S_OK;
    }

    void restoreAttachments(ID3D12GraphicsCommandList* list)
    {
        D3D12_RESOURCE_BARRIER barriers[6]{};
        UINT count = 0;
        Slot& slot = slots_[recordingSlot_];
        for (std::size_t i = 0; i < active_.size(); ++i)
        {
            const std::size_t index = active_[i].pip ? 1 : 0;
            Target& target = slot.targets[index];
            barriers[count++] = transition(target.id.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            barriers[count++] = transition(target.color.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            barriers[count++] = transition(target.depth.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        }
        list->ResourceBarrier(count, barriers);
    }

    const level_view::View* findView(bool pip) const
    {
        for (const level_view::View& view : active_)
            if (view.pip == pip)
                return &view;
        return nullptr;
    }

#if defined(OGSR_PRIVATE_FAULT)
    static bool historyPoisonArmed()
    {
        static const bool armed = exactToken(L"-level_pip_hpoison");
        return armed;
    }

    // Sampled PiP views: read the poisoned history slot back at the end of the
    // frame, so the run proves the injection reached the live resource.
    HRESULT copyPoisonedHistory(ID3D12GraphicsCommandList* list)
    {
        poisonedHistoryPath_.clear();
        const level_view::View* pip = historyPoisonArmed() ? findView(true) : nullptr;
        if (pip == nullptr || pip->directory.empty() ||
            pip->frameRecord.historySlot >= level_targets::kSlotsPerView)
            return S_OK;
        HistoryTarget& h = history_[static_cast<std::size_t>(pip->frameRecord.viewId)]
            [pip->frameRecord.historySlot];
        if (!h.color)
            return R5_UNEXPECTED;
        const D3D12_RESOURCE_DESC desc = h.color->GetDesc();
        if (poisonedHistory_.resource && (poisonedHistory_.footprint.Width != static_cast<UINT>(desc.Width) ||
            poisonedHistory_.footprint.Height != desc.Height))
            resetReadback(poisonedHistory_);
        D3D12_SUBRESOURCE_FOOTPRINT layout{};
        UINT rows = 0;
        UINT64 bytes = 0;
        HRESULT hr = footprint(device_, desc, layout, rows, bytes);
        if (FAILED(hr))
            return hr;
        hr = ensureReadbackBpp(device_, layout, poisonedHistory_, 8);
        if (FAILED(hr))
            return hr;
        D3D12_RESOURCE_BARRIER barrier = transition(h.color.Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &barrier);
        copyToReadback(list, poisonedHistory_.resource.Get(), poisonedHistory_.footprint, h.color.Get());
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        poisonedHistoryPath_ = filePath(pip->directory, L"pip", L".hook_hist.raw");
        return S_OK;
    }

    HRESULT writePoisonedHistory()
    {
        if (poisonedHistoryPath_.empty())
            return S_OK;
        const std::size_t rowBytes = static_cast<std::size_t>(poisonedHistory_.footprint.Width) * 8u;
        std::vector<BYTE> tight(rowBytes * poisonedHistory_.footprint.Height);
        for (UINT y = 0; y < poisonedHistory_.footprint.Height; ++y)
            std::memcpy(tight.data() + y * rowBytes,
                poisonedHistory_.cpu + static_cast<std::size_t>(y) * poisonedHistory_.footprint.RowPitch, rowBytes);
        const HANDLE file = CreateFileW(poisonedHistoryPath_.c_str(), GENERIC_WRITE, 0, nullptr,
            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        poisonedHistoryPath_.clear();
        if (file == INVALID_HANDLE_VALUE)
            return E_FAIL;
        const HRESULT hr = writeFileContents(file, tight.data(), tight.size());
        CloseHandle(file);
        return hr;
    }
#endif

    HRESULT writeOutputs()
    {
        Slot& slot = slots_[recordingSlot_];
        std::vector<const level_view::View*> views;
        std::vector<std::wstring> paths;
        std::vector<std::string> receipts;
        std::vector<std::string> treeReceipts;
        std::vector<std::size_t> pathBases;
        // Rest-of-M1: per sampled main view, the .post.raw FP16 trace
        // path index (kNoPath when the post chain produced no image).
        std::vector<std::size_t> postFiles;
        std::vector<std::size_t> postPpBases;
        std::vector<std::size_t> gradeLensBases;
        std::vector<std::size_t> postBlurBases;
        std::vector<std::size_t> postBloomBases;
        std::vector<std::size_t> postBloomDownsampleBases;
        std::vector<std::size_t> postBloomUpsampleBases;
        std::vector<std::size_t> postBloomCombineBases;
        std::vector<std::size_t> postShaftsBases;
        std::vector<std::size_t> postDofBases;
        // Rest-of-M1: per sampled view, the .velocity.raw path index.
        std::vector<std::size_t> velocityFiles;
        // N8 M1 scope audit: per sampled PiP view, the .scope.raw
        // (scope target, distinct from the final lens image) index.
        std::vector<std::size_t> scopeFiles;
        std::vector<std::size_t> rigidFiles;
        std::vector<std::string> rigidReceipts;
        std::vector<std::size_t> skinFiles;
        std::vector<std::string> skinReceipts;
        std::vector<std::size_t> handsFiles;
        std::vector<std::string> handsReceipts;
        std::vector<std::size_t> equipmentFiles;
        std::vector<std::string> equipmentReceipts;
        // N7 M4 wallmarks (A): sampled active views only. The file is
        // mandatory and carries an exact 14-word LE receipt per issued draw.
        std::vector<std::size_t> wallmarkFiles;
        std::vector<std::string> wallmarkReceipts;
        // N7 M4 particles: sampled active views only, tight 8-word LE rows
        // for the Phase 1/2 draws actually issued; an empty stream writes
        // an empty file with the same all-or-none rollback.
        std::vector<std::size_t> particlesFiles;
        std::vector<std::string> particlesReceipts;
        // N7 M4 distortion: sampled active views only, tight RGBA8 mask raw
        // (clear-only included), same all-or-none rollback as other outputs.
        std::vector<std::size_t> distortionFiles;
        std::vector<std::vector<std::uint8_t>> distortionBytes;
        // N7 M4 forward: sampled FX views only, tight 14-word LE receipt per
        // issued Vertex or Water draw in original order; an active empty
        // stream writes an empty file.
        std::vector<std::size_t> forwardFiles;
        std::vector<std::string> forwardReceipts;
        // N7 M4 emissive: sampled emissive-active views only. .emit is
        // exactly 17 LE words per draw per pass (two passes on main, one
        // on PiP), published even when empty; .emissive.raw is the tight
        // post-emission Accum plane (8 B/px RGBA16F); the main view also
        // writes .emissive_bloom.raw (tight 4 B/px RGBA8). Same
        // all-or-none rollback as the other outputs.
        std::vector<std::size_t> emissiveBases;
        std::vector<std::size_t> emissiveDataBases;
        std::vector<std::vector<std::uint8_t>> emissiveBytes;
        // N7 M4 transparent: per sampled transparent-active view, the path
        // index for the single <view>.trans file. Words are reverified
        // against the packet before any file is created, so no byte
        // vectors are needed here.
        std::vector<std::size_t> transparentFiles;
        // N7 M4 meadow: per sampled meadow-active view, the path index
        // for the single <view>.meadow file. Words are reverified
        // against the packet before any file is created, so no byte
        // vectors are needed here.
        std::vector<std::size_t> meadowFiles;
        // N7 local (L): per sampled local-active view, the path index
        // for the single <view>.local file plus its built receipt, the
        // base path index for the N <view>.local<ordinal>.raw files (up
        // to 64 per view) and the optional <view>.cookie path plus
        // bytes, with the optional <view>.cookie2 (second distinct
        // spot cookie, same format) right after it when present.
        // Raw depth codes are read post-fence into one reused
        // scratch row at a time, both pre-create and at write time, so
        // peak RAM stays one raw. All verified pre-create and published
        // under the same all-or-none rollback as the other outputs.
        std::vector<std::size_t> localBases;
        std::vector<std::string> localReceipts;
        std::vector<std::size_t> localRawBases;
        std::vector<std::size_t> localCookieBases;
        std::vector<std::vector<std::uint8_t>> localCookieBytes;
        std::vector<std::size_t> localCookie2Bases;
        std::vector<std::vector<std::uint8_t>> localCookie2Bytes;
        std::vector<std::uint8_t> localRaw;
        // N7 M1 deferred (G): per sampled deferred view, path and byte
        // bases for the four tight G-buffer planes, in plane order.
        std::vector<std::size_t> gbufferBases;
        std::vector<std::size_t> gbufferDataBases;
        std::vector<std::vector<std::uint8_t>> gbufferBytes;
        std::vector<std::size_t> fxBases;
        std::vector<std::size_t> fxDataBases;
        std::vector<std::vector<std::uint8_t>> fxBytes;
        // N7 M2 sun shadows (L): per sampled active view, path and byte
        // bases for the six files (.sun<c>.raw then .sun<c>.issued).
        std::vector<std::size_t> shadowBases;
        std::vector<std::size_t> shadowDataBases;
        std::vector<std::vector<std::uint8_t>> shadowBytes;
        // N7 M2 models (L): per sampled active view, path base for the
        // three .sun<c>.models files. The words live in the retired
        // target receipts, so no byte vectors are needed.
        std::vector<std::size_t> modelBases;
        const std::size_t kNoPath = std::numeric_limits<std::size_t>::max();
        std::size_t uiPresentFile = kNoPath;
        std::size_t exposureFile = kNoPath;
        try
        {
            for (const level_view::View& view : active_)
            {
                if (view.directory.empty())
                    continue;
                const wchar_t* name = view.pip ? L"pip" : L"main";
                views.push_back(&view);
                pathBases.push_back(paths.size());
                paths.push_back(filePath(view.directory, name, L".id.raw"));
                paths.push_back(filePath(view.directory, name, L".color.raw"));
                paths.push_back(filePath(view.directory, name, L".depth.raw"));
                paths.push_back(filePath(view.directory, name, L".issued"));
                receipts.push_back(issuedReceipt(
                    slot.targets[view.pip ? 1 : 0].issued));
                if (view.foliage)
                {
                    paths.push_back(filePath(view.directory, name, L".trees"));
                    treeReceipts.push_back(treesReceipt(
                        slot.targets[view.pip ? 1 : 0].issuedTrees));
                }
                else
                {
                    treeReceipts.emplace_back();
                }
                // Rest-of-M1: trace paths are registered after the
                // foliage slot (the writer below addresses the trees
                // file as base+4), via absolute path indices.
                if (!view.pip && slot.targets[0].uiPresentSuffix)
                {
                    uiPresentFile = paths.size();
                    paths.push_back(filePath(view.directory, name,
                        slot.targets[0].uiPresentSuffix));
                }
                {
                    const Target& traceTarget =
                        slot.targets[view.pip ? 1 : 0];
                    const bool trace = !view.pip &&
                        traceTarget.postReadback.cpu != nullptr &&
                        (traceTarget.postSceneCaptured ||
                            (traceTarget.postFinalIndex >= 0 && traceTarget.postScratch[traceTarget.postFinalIndex]));
                    postFiles.push_back(trace ? paths.size() : kNoPath);
                    if (trace)
                        paths.push_back(filePath(view.directory, name,
                            L".post.raw"));
                }
                if (liveExposureInputs(view).enabled())
                {
                    exposureFile = paths.size();
                    paths.push_back(filePath(view.directory, name, L".exposure.txt"));
                }
                const bool ppTrace = !view.pip && view.postPp && gradePresentEnabled() && postBlurTraceEnabled();
                postPpBases.push_back(ppTrace ? paths.size() : kNoPath);
                if (ppTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".phase_pp.txt"));
                    if (slot.targets[0].prePpCaptured)
                        paths.push_back(filePath(view.directory, name, L".pre_pp.raw"));
                }
                const bool lensTrace = !view.pip && slot.targets[0].gradeLensCaptured;
                gradeLensBases.push_back(lensTrace ? paths.size() : kNoPath);
                if (lensTrace)
                    for (const auto* suffix : kGradeLensSuffixes)
                        paths.push_back(filePath(view.directory, name, suffix));
                const bool blurTrace = !view.pip && slot.targets[0].postBlurTraceReady;
                postBlurBases.push_back(blurTrace ? paths.size() : kNoPath);
                if (blurTrace)
                    for (const auto* suffix : kPostBlurSuffixes)
                        paths.push_back(filePath(view.directory, name, suffix));
                const bool bloomTrace = postBlurTraceEnabled();
                postBloomBases.push_back(bloomTrace ? paths.size() : kNoPath);
                if (bloomTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".ssfx_bloom.build.txt"));
                    if (!view.pip && !legacyN7Mode() && !slot.targets[0].postBloomSkip)
                    {
                        paths.push_back(filePath(view.directory, name, L".ssfx_bloom.build.raw"));
                        if (slot.targets[0].postBloomResponse.mode == level_post_bloom::ResponseMode::mapBeforeBlur)
                            paths.push_back(filePath(view.directory, name, L".ssfx_bloom.blur.2.raw"));
                    }
                }
                const bool bloomChainTrace = bloomTrace && !view.pip && !legacyN7Mode();
                postBloomDownsampleBases.push_back(bloomChainTrace ? paths.size() : kNoPath);
                if (bloomChainTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".ssfx_bloom.downsample.txt"));
                    if (!slot.targets[0].postBloomDownsampleSkip)
                        for (const auto* suffix : kPostBloomDownsampleSuffixes)
                            paths.push_back(filePath(view.directory, name, suffix));
                }
                postBloomUpsampleBases.push_back(bloomChainTrace ? paths.size() : kNoPath);
                if (bloomChainTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".ssfx_bloom.upsample.txt"));
                    if (!slot.targets[0].postBloomUpsampleSkip)
                        for (const auto* suffix : kPostBloomUpsampleSuffixes)
                            paths.push_back(filePath(view.directory, name, suffix));
                }
                postBloomCombineBases.push_back(bloomChainTrace ? paths.size() : kNoPath);
                if (bloomChainTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".ssfx_bloom.combine.txt"));
                    if (!slot.targets[0].postBloomCombineSkip)
                        paths.push_back(filePath(view.directory, name, L".ssfx_bloom.combine.raw"));
                }
                const bool shaftsTrace = !view.pip && gradePresentEnabled() &&
                    !legacyN7Mode() && postBlurTraceEnabled();
                postShaftsBases.push_back(shaftsTrace ? paths.size() : kNoPath);
                if (shaftsTrace)
                {
                    paths.push_back(filePath(view.directory, name, L".ssss.mask.txt"));
                    if (!slot.targets[0].postShaftsSkip)
                        paths.push_back(filePath(view.directory, name, L".ssss.mask.raw"));
                    paths.push_back(filePath(view.directory, name, L".ssss.blur.txt"));
                    if (!slot.targets[0].postShaftsSkip)
                        for (const auto* suffix : kPostShaftsBlurSuffixes)
                            paths.push_back(filePath(view.directory, name, suffix));
                    paths.push_back(filePath(view.directory, name, L".ssss.final.txt"));
                    if (!slot.targets[0].postShaftsFinalSkip)
                        for (const auto* suffix : kPostShaftsFinalSuffixes)
                            paths.push_back(filePath(view.directory, name, suffix));
                }
                const bool dofTrace = !view.pip && postBlurTraceEnabled();
                postDofBases.push_back(dofTrace ? paths.size() : kNoPath);
                if (dofTrace)
                {
                    const auto& main = slot.targets[0];
                    paths.push_back(filePath(view.directory, name, L".dof.txt"));
                    if (!main.postDofSkip)
                        for (const auto* suffix : kPostDofSuffixes)
                            paths.push_back(filePath(view.directory, name, suffix));
                    if (main.postDofFixtureReady)
                        paths.push_back(filePath(view.directory, name, L".dof.fixture.raw"));
                }
                {
                    const Target& velTarget =
                        slot.targets[view.pip ? 1 : 0];
                    const bool vel = velTarget.velocityReadback.cpu != nullptr;
                    velocityFiles.push_back(vel ? paths.size() : kNoPath);
                    if (vel)
                        paths.push_back(filePath(view.directory, name,
                            L".velocity.raw"));
                }
                {
                    const Target& scopeTarget =
                        slot.targets[view.pip ? 1 : 0];
                    const bool scoped = view.pip &&
                        scopeTarget.scopeReadback.cpu != nullptr &&
                        scopeTarget.scopeValid;
                    scopeFiles.push_back(scoped ? paths.size() : kNoPath);
                    if (scoped)
                        paths.push_back(filePath(view.directory, name,
                            L".scope.raw"));
                }
                // N6 M1: one raw LE .rigid body per sampled view whose
                // rigid stream is active, even when it issued nothing.
                // Inactive views get no file at all (matching R4); the
                // per-view path index keeps the mixed-view case correct.
                rigidFiles.push_back(view.rigid.active
                    ? paths.size() : kNoPath);
                if (view.rigid.active)
                {
                    paths.push_back(filePath(view.directory, name, L".rigid"));
                    rigidReceipts.push_back(RigidPass::receipt(
                        slot.targets[view.pip ? 1 : 0].issuedRigid,
                        slot.targets[view.pip ? 1 : 0].rigidGeneration));
                }
                else
                {
                    rigidReceipts.emplace_back();
                }
                // N6 M2: one raw LE .skin body per sampled view whose
                // skin stream is active, even when it issued nothing.
                // Inactive views get no file at all (matching R4); the
                // per-view path index keeps the mixed-view case correct.
                skinFiles.push_back(view.skin.active
                    ? paths.size() : kNoPath);
                if (view.skin.active)
                {
                    paths.push_back(filePath(view.directory, name, L".skin"));
                    skinReceipts.push_back(SkinPass::receipt(
                        slot.targets[view.pip ? 1 : 0].issuedSkin,
                        slot.targets[view.pip ? 1 : 0].skinGeneration));
                }
                else
                {
                    skinReceipts.emplace_back();
                }
                // N6 M3: one raw LE .hands body per sampled main view
                // whose hands stream is active, even when it issued
                // nothing (empty file). Same headerless grammar as .skin
                // via SkinPass::receipt. Inactive views and PiP never
                // write one; the per-view path index keeps the mixed
                // main+PiP case correct.
                handsFiles.push_back(view.hands.active && !view.pip
                    ? paths.size() : kNoPath);
                if (view.hands.active && !view.pip)
                {
                    paths.push_back(filePath(view.directory, name, L".hands"));
                    handsReceipts.push_back(SkinPass::receipt(
                        slot.targets[view.pip ? 1 : 0].issuedHands,
                        slot.targets[view.pip ? 1 : 0].handsGeneration));
                }
                else
                {
                    handsReceipts.emplace_back();
                }
                equipmentFiles.push_back(
                    view.equipment.active && !view.pip
                        ? paths.size() : kNoPath);
                if (view.equipment.active && !view.pip)
                {
                    const Target& equipmentTarget =
                        slot.targets[view.pip ? 1 : 0];
                    if (equipmentTarget.issuedEquipment.size() !=
                            view.equipment.draws.size() ||
                        equipmentTarget.equipmentGeneration !=
                            view.equipment.generation)
                    {
                        return R5_UNEXPECTED;
                    }
                    std::string equipmentReceipt = SkinPass::receipt(
                        equipmentTarget.issuedEquipment,
                        equipmentTarget.equipmentGeneration);
                    std::uint64_t equipmentWords = 0;
                    for (const SkinPass::IssuedDraw& draw :
                        equipmentTarget.issuedEquipment)
                    {
                        if (draw.boneCount == 0 ||
                            draw.boneCount > SkinPass::kMaxBones)
                        {
                            return R5_UNEXPECTED;
                        }
                        equipmentWords += SkinPass::kReceiptFixedWords +
                            24ull * draw.boneCount;
                    }
                    if (equipmentWords >
                            std::numeric_limits<std::size_t>::max() / 4u ||
                        equipmentReceipt.size() !=
                            static_cast<std::size_t>(equipmentWords) * 4u)
                    {
                        return R5_UNEXPECTED;
                    }
                    paths.push_back(filePath(
                        view.directory, name, L".equipment"));
                    equipmentReceipts.push_back(
                        std::move(equipmentReceipt));
                }
                else
                {
                    equipmentReceipts.emplace_back();
                }
                wallmarkFiles.push_back(view.wallmarks.active
                    ? paths.size() : kNoPath);
                if (view.wallmarks.active)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".wmarks"));
                    const WallmarkPass::Target& wallmarks =
                        slot.targets[view.pip ? 1 : 0].wallmarkTarget;
                    if (wallmarks.issued().size() !=
                        view.wallmarks.draws.size())
                    {
                        return R5_UNEXPECTED;
                    }
                    std::string receipt =
                        WallmarkPass::receipt(wallmarks);
                    if (receipt.size() !=
                        view.wallmarks.draws.size() * 56u)
                    {
                        return R5_UNEXPECTED;
                    }
                    wallmarkReceipts.push_back(std::move(receipt));
                }
                else
                {
                    wallmarkReceipts.emplace_back();
                }
                // N7 M1 deferred (G): four tight planes per sampled
                // deferred view, read post-retire only, never silently
                // omitted. Albedo is 4 B/px RGBA8; the rest 8 B/px RGBA16F.
                const bool gbuffer = view.deferred && !view.directory.empty();
                gbufferBases.push_back(gbuffer ? paths.size() : kNoPath);
                gbufferDataBases.push_back(gbuffer ? gbufferBytes.size() : kNoPath);
                if (gbuffer)
                {
                    paths.push_back(filePath(view.directory, name, L".albedo.raw"));
                    paths.push_back(filePath(view.directory, name, L".position.raw"));
                    paths.push_back(filePath(view.directory, name, L".accum.raw"));
                    paths.push_back(filePath(view.directory, name, L".scene.raw"));
                    static const LightTargets::Plane planes[4] = {
                        LightTargets::Plane::Albedo, LightTargets::Plane::Position,
                        LightTargets::Plane::Accum, LightTargets::Plane::Scene,
                    };
                    const Target& gtarget = slot.targets[view.pip ? 1 : 0];
                    // N7 M4 emissive: .accum.raw stays pure pre-emission
                    // direct (captured before the pass ran); the
                    // post-emission Accum ships as .emissive.raw below.
                    const bool emissiveAccum = view.emissive.active;
                    for (unsigned plane = 0; plane < 4; ++plane)
                    {
                        std::vector<std::uint8_t> bytes;
                        const HRESULT planeHr = (emissiveAccum && plane == 2)
                            ? gtarget.emissiveTarget.readDirect(bytes)
                            : gtarget.light.read(planes[plane], bytes);
                        if (FAILED(planeHr))
                            return planeHr;
                        const UINT64 expect = static_cast<UINT64>(view.width) *
                            static_cast<UINT64>(view.height) *
                            (plane == 0 ? 4ull : 8ull);
                        if (expect == 0 ||
                            static_cast<UINT64>(bytes.size()) != expect)
                        {
                            return R5_UNEXPECTED;
                        }
                        gbufferBytes.push_back(std::move(bytes));
                    }
                    // N7 M1 native weather (L): two tight RGBA16F planes per
                    // sampled deferred view after .scene.raw, post-sky then
                    // post-cloud, 8 B/px each, never silently omitted.
                    paths.push_back(filePath(view.directory, name, L".sky.raw"));
                    paths.push_back(filePath(view.directory, name, L".weather.raw"));
                    if (!gtarget.weatherPass)
                        return R5_UNEXPECTED;
                    for (unsigned weatherPlane = 0; weatherPlane < 2; ++weatherPlane)
                    {
                        std::vector<std::uint8_t> weatherBytes;
                        const HRESULT weatherHr = gtarget.weatherPass->read(
                            gtarget.weatherUpload, weatherPlane == 1, weatherBytes);
                        if (FAILED(weatherHr))
                            return weatherHr;
                        const UINT64 weatherExpect =
                            static_cast<UINT64>(view.width) *
                            static_cast<UINT64>(view.height) * 8ull;
                        if (weatherExpect == 0 ||
                            static_cast<UINT64>(weatherBytes.size()) != weatherExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        gbufferBytes.push_back(std::move(weatherBytes));
                    }
                    // N8 M1 fix F2: exposure folds per frame from
                    // the GPU reduction ring (foldExposure), never
                    // from sampled dumps, so sparse and dense sampling
                    // produce identical scales. PiP never folds.
                }
                const bool fx =
                    view.deferred && view.wallmarks.active &&
                    !view.directory.empty();
                fxBases.push_back(fx ? paths.size() : kNoPath);
                fxDataBases.push_back(fx ? fxBytes.size() : kNoPath);
                if (fx)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".lit.raw"));
                    paths.push_back(filePath(
                        view.directory, name, L".transparent.raw"));
                    paths.push_back(filePath(
                        view.directory, name, L".bloom_input.raw"));
                    static const FxCapture::Stage stages[
                        FxCapture::kStageCount] = {
                        FxCapture::Stage::Lit,
                        FxCapture::Stage::Transparent,
                        FxCapture::Stage::BloomInput,
                    };
                    const Target& ftarget =
                        slot.targets[view.pip ? 1 : 0];
                    for (const FxCapture::Stage stage : stages)
                    {
                        std::vector<std::uint8_t> bytes;
                        const HRESULT fxHr =
                            ftarget.fxCapture.read(stage, bytes);
                        if (FAILED(fxHr))
                            return fxHr;
                        const UINT64 expect =
                            static_cast<UINT64>(view.width) *
                            static_cast<UINT64>(view.height) * 8ull;
                        if (expect == 0 ||
                            static_cast<UINT64>(bytes.size()) != expect)
                        {
                            return R5_UNEXPECTED;
                        }
                        fxBytes.push_back(std::move(bytes));
                    }
                }
                // N7 M2 sun shadows (L): three files per cascade, read and
                // size-checked post-fence before any file is created, so a
                // bad read publishes nothing. Raw is tight extent*extent
                // LE uint32; issued is exactly 16 LE words per static;
                // trees is exactly 18 LE words per batch plus 16 LE words
                // per staged instance (empty when the cascade has no
                // batches). Sampled-only; earlier modes write nothing.
                // N7 M2 models (L): one .sun<c>.models file per cascade
                // after the nine, exactly 65 LE words plus 12 per palette
                // row per model draw. All .models files are mandatory in
                // the sampled active shadow profile.
                const bool shadow = view.shadows.active && !view.directory.empty();
                shadowBases.push_back(shadow ? paths.size() : kNoPath);
                shadowDataBases.push_back(shadow ? shadowBytes.size() : kNoPath);
                modelBases.push_back(kNoPath);
                if (shadow)
                {
                    static const wchar_t* shadowSuffix[9] = {
                        L".sun0.raw", L".sun0.issued", L".sun0.trees",
                        L".sun1.raw", L".sun1.issued", L".sun1.trees",
                        L".sun2.raw", L".sun2.issued", L".sun2.trees",
                    };
                    for (unsigned suffix = 0; suffix < 9; ++suffix)
                        paths.push_back(filePath(view.directory, name,
                            shadowSuffix[suffix]));
                    modelBases.back() = paths.size();
                    static const wchar_t* modelSuffix[3] = {
                        L".sun0.models", L".sun1.models", L".sun2.models",
                    };
                    for (unsigned suffix = 0; suffix < 3; ++suffix)
                        paths.push_back(filePath(view.directory, name,
                            modelSuffix[suffix]));
                    const Target& starget = slot.targets[view.pip ? 1 : 0];
                    for (unsigned cascade = 0; cascade < 3; ++cascade)
                    {
                        std::vector<std::uint8_t> sunBytes;
                        const HRESULT sunHr = starget.shadowTargets.read(
                            cascade, sunBytes);
                        if (FAILED(sunHr))
                            return sunHr;
                        const UINT64 edge =
                            static_cast<UINT64>(starget.shadowTargets.mapEdge(cascade));
                        const UINT64 sunExpect = edge * edge * 4ull;
                        if (edge == 0 || sunExpect == 0 ||
                            static_cast<UINT64>(sunBytes.size()) != sunExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        if (starget.shadowIssued[cascade].size()
#if defined(OGSR_N7_SHADOW_CONTROLS)
                            + starget.shadowControl.missingWords(ShadowControl::Kind::Static, cascade)
#endif
                            !=
                            view.shadows.cascades[cascade].statics.size() * 16)
                        {
                            return R5_UNEXPECTED;
                        }
                        const level_shadow::Cascade& treeCascade =
                            view.shadows.cascades[cascade];
                        const UINT64 treeExpect =
                            static_cast<UINT64>(treeCascade.treeBatches) * 18ull +
                            static_cast<UINT64>(treeCascade.treeInstances) * 16ull;
                        if (static_cast<UINT64>(
                                starget.treeIssued[cascade].size())
#if defined(OGSR_N7_SHADOW_CONTROLS)
                            + starget.shadowControl.missingWords(ShadowControl::Kind::Tree, cascade)
#endif
                            != treeExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        UINT64 modelExpect = 0;
                        for (const level_shadow_model::Draw& model :
                            treeCascade.models)
                        {
                            modelExpect += 65ull + 12ull *
                                static_cast<UINT64>(model.palette.size());
                        }
                        if (static_cast<UINT64>(
                                starget.modelIssued[cascade].size())
#if defined(OGSR_N7_SHADOW_CONTROLS)
                            + starget.shadowControl.missingWords(ShadowControl::Kind::Model, cascade)
#endif
                            != modelExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        shadowBytes.push_back(std::move(sunBytes));
                    }
                }
                particlesFiles.push_back(view.particles.active
                    ? paths.size() : kNoPath);
                if (view.particles.active)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".particles"));
                    const Target& ptarget =
                        slot.targets[view.pip ? 1 : 0];
                    const std::size_t expectedRows =
                        view.particles.draws.size();
                    if (ptarget.particleTarget.issued().size() !=
                            expectedRows ||
                        !ParticlePass::verifyReceipt(
                            ptarget.particleTarget, view.particles))
                    {
                        return R5_UNEXPECTED;
                    }
                    std::string receipt =
                        ParticlePass::receipt(ptarget.particleTarget);
                    if (receipt.size() !=
                        expectedRows * ParticlePass::kReceiptRowBytes)
                    {
                        return R5_UNEXPECTED;
                    }
                    particlesReceipts.push_back(std::move(receipt));
                }
                else
                {
                    particlesReceipts.emplace_back();
                }
                const bool distortion = view.deferred &&
                    view.particles.active && !view.directory.empty();
                distortionFiles.push_back(distortion
                    ? paths.size() : kNoPath);
                if (distortion)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".distort.raw"));
                    const Target& dtarget =
                        slot.targets[view.pip ? 1 : 0];
                    std::vector<std::uint8_t> bytes;
                    const HRESULT distortionHr =
                        dtarget.distortionTarget.readMask(bytes);
                    if (FAILED(distortionHr))
                        return distortionHr;
                    const UINT64 expect =
                        static_cast<UINT64>(view.width) *
                        static_cast<UINT64>(view.height) * 4ull;
                    if (expect == 0 ||
                        static_cast<UINT64>(bytes.size()) != expect)
                    {
                        return R5_UNEXPECTED;
                    }
                    distortionBytes.push_back(std::move(bytes));
                }
                else
                {
                    distortionBytes.emplace_back();
                }
                forwardFiles.push_back(view.forward.active
                    ? paths.size() : kNoPath);
                if (view.forward.active)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".forward"));
                    const Target& ftarget =
                        slot.targets[view.pip ? 1 : 0];
                    if (!forwardGate(view))
                        return R5_UNEXPECTED;
                    const std::size_t expectedRows =
                        view.forward.draws.size();
                    if (ftarget.forwardTarget.issued().size() !=
                            expectedRows ||
                        !ForwardPass::verifyReceipt(
                            ftarget.forwardTarget, view.forward))
                    {
                        return R5_UNEXPECTED;
                    }
                    std::string receipt = ForwardPass::receipt(
                        ftarget.forwardTarget);
                    if (receipt.size() != expectedRows *
                            ForwardPass::kReceiptRowBytes)
                    {
                        return R5_UNEXPECTED;
                    }
                    forwardReceipts.push_back(std::move(receipt));
                }
                else
                {
                    forwardReceipts.emplace_back();
                }
                // N7 M4 emissive: sampled emissive-active views only, read
                // post-fence before any file is created so a bad read
                // publishes nothing. .emit is validated here (exactly 17
                // words per draw per pass) and written from the retired
                // receipts; the byte planes are prevalidated by size.
                const bool emissive =
                    gbuffer && view.emissive.active;
                emissiveBases.push_back(emissive ? paths.size() : kNoPath);
                emissiveDataBases.push_back(
                    emissive ? emissiveBytes.size() : kNoPath);
                if (emissive)
                {
                    const Target& etarget =
                        slot.targets[view.pip ? 1 : 0];
                    const UINT64 emissivePasses = view.pip ? 1ull : 2ull;
                    const UINT64 emissiveWords =
                        static_cast<UINT64>(
                            view.emissive.draws.size()) *
                        static_cast<UINT64>(
                            EmissivePass::kReceiptWords) * emissivePasses;
                    if (emissiveWords !=
                        static_cast<UINT64>(
                            etarget.emissiveIssued.size()))
                    {
                        return R5_UNEXPECTED;
                    }
                    paths.push_back(filePath(
                        view.directory, name, L".emit"));
                    paths.push_back(filePath(
                        view.directory, name, L".emissive.raw"));
                    std::vector<std::uint8_t> emissiveAccum;
                    const HRESULT emissiveHr = etarget.light.read(
                        LightTargets::Plane::Accum, emissiveAccum);
                    if (FAILED(emissiveHr))
                        return emissiveHr;
                    const UINT64 emissiveExpect =
                        static_cast<UINT64>(view.width) *
                        static_cast<UINT64>(view.height) * 8ull;
                    if (emissiveExpect == 0 ||
                        static_cast<UINT64>(emissiveAccum.size()) !=
                            emissiveExpect)
                    {
                        return R5_UNEXPECTED;
                    }
                    emissiveBytes.push_back(std::move(emissiveAccum));
                    if (!view.pip)
                    {
                        paths.push_back(filePath(view.directory, name,
                            L".emissive_bloom.raw"));
                        std::vector<std::uint8_t> bloom;
                        const HRESULT bloomHr =
                            etarget.emissiveTarget.readBloom(bloom);
                        if (FAILED(bloomHr))
                            return bloomHr;
                        const UINT64 bloomExpect =
                            static_cast<UINT64>(view.width) *
                            static_cast<UINT64>(view.height) * 4ull;
                        if (bloomExpect == 0 ||
                            static_cast<UINT64>(bloom.size()) != bloomExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        emissiveBytes.push_back(std::move(bloom));
                    }
                }
                // N7 M4 transparent: sampled transparent-active views only.
                // <view>.trans is exactly 10 LE words per draw — the phase
                // (2 sorted, 3 glass) plus the 9 evidence inputs — sorted
                // draws then distort draws. Reverified word-for-word
                // against the published packet (an active empty stream
                // writes an empty file); any mismatch fails the whole
                // bundle before any file is created.
                const bool transparent = view.transparent.active;
                transparentFiles.push_back(
                    transparent ? paths.size() : kNoPath);
                if (transparent)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".trans"));
                    const Target& ttarget =
                        slot.targets[view.pip ? 1 : 0];
                    std::vector<std::uint32_t> expect;
                    if (!transparentExpect(view, expect) ||
                        expect != ttarget.transparentTarget.issued())
                    {
                        return R5_UNEXPECTED;
                    }
                }
                // N7 M4 meadow: sampled meadow-active views only.
                // <view>.meadow is exactly 12 LE words per draw — LOD
                // groups then grass batches — reverified word-for-word
                // against the published packet (an active empty stream
                // writes an empty file); any mismatch fails the whole
                // bundle before any file is created.
                const bool meadowActive = view.meadow.active;
                meadowFiles.push_back(
                    meadowActive ? paths.size() : kNoPath);
                if (meadowActive)
                {
                    paths.push_back(filePath(
                        view.directory, name, L".meadow"));
                    const Target& mtarget =
                        slot.targets[view.pip ? 1 : 0];
                    std::vector<std::uint32_t> expect;
                    if (!meadowExpect(view, expect) ||
                        expect != mtarget.meadowTarget.issued())
                    {
                        return R5_UNEXPECTED;
                    }
                }
                // N7 local (L): sampled local-active views only.
                // <view>.local is the binary LE concatenation per volume
                // of ordinal, nStaticWords, nTreeWords, nModelWords then
                // the static/tree/model words exactly as the sun files
                // (16 per static, 18 per batch plus 16 per staged
                // instance, 65 per model plus 12 per palette row).
                // Lengths are reverified against the packet before any
                // file is created (a header is still written for an
                // empty graph; an active empty stream writes an empty
                // file); any mismatch fails the whole bundle.
                // <view>.local<ordinal>.raw carries the tight D24 codes
                // (edge*edge*4) of every volume including empty graphs,
                // read post-fence into the reused scratch. <view>.cookie
                // carries the spot cookie as <4IQ (width, height, levels,
                // format enum, image hash) plus the image bytes payload;
                // <view>.cookie2 carries the second distinct spot cookie
                // in the same format, only when cookie2 is present.
                const bool local =
                    view.local.active && !view.directory.empty();
                localBases.push_back(local ? paths.size() : kNoPath);
                localRawBases.push_back(kNoPath);
                localCookieBases.push_back(kNoPath);
                localCookie2Bases.push_back(kNoPath);
                if (local)
                {
                    const Target& ltarget =
                        slot.targets[view.pip ? 1 : 0];
                    if (ltarget.localIssued.size() !=
                        view.local.volumes.size())
                    {
                        return R5_UNEXPECTED;
                    }
                    std::string receipt;
                    for (std::size_t volume = 0;
                        volume < view.local.volumes.size(); ++volume)
                    {
                        const level_local::Volume& entry =
                            view.local.volumes[volume];
                        if (entry.ordinal !=
                            static_cast<std::uint32_t>(volume))
                        {
                            return R5_UNEXPECTED;
                        }
                        const LocalIssuedVolume& issued =
                            ltarget.localIssued[volume];
                        const std::uint64_t staticExpect =
                            static_cast<std::uint64_t>(
                                entry.graph.statics.size()) * 16ull;
                        const std::uint64_t treeExpect =
                            static_cast<std::uint64_t>(
                                entry.graph.treeBatches) * 18ull +
                            static_cast<std::uint64_t>(
                                entry.graph.treeInstances) * 16ull;
                        std::uint64_t modelExpect = 0;
                        for (const level_shadow_model::Draw& model :
                            entry.graph.models)
                        {
                            modelExpect += 65ull + 12ull *
                                static_cast<std::uint64_t>(
                                    model.palette.size());
                        }
                        if (static_cast<std::uint64_t>(
                                issued.statics.size()) != staticExpect ||
                            static_cast<std::uint64_t>(
                                issued.trees.size()) != treeExpect ||
                            static_cast<std::uint64_t>(
                                issued.models.size()) != modelExpect)
                        {
                            return R5_UNEXPECTED;
                        }
                        appendLe32(receipt, entry.ordinal);
                        appendLe32(receipt,
                            static_cast<std::uint32_t>(
                                issued.statics.size()));
                        appendLe32(receipt,
                            static_cast<std::uint32_t>(
                                issued.trees.size()));
                        appendLe32(receipt,
                            static_cast<std::uint32_t>(
                                issued.models.size()));
                        appendWords(receipt, issued.statics);
                        appendWords(receipt, issued.trees);
                        appendWords(receipt, issued.models);
                    }
                    paths.push_back(filePath(
                        view.directory, name, L".local"));
                    localReceipts.push_back(std::move(receipt));
                    if (!view.local.volumes.empty() &&
                        view.local.volumes.size() <= level_local::kMaxVolumes)
                    {
                        localRawBases.back() = paths.size();
                        for (std::size_t volume = 0;
                            volume < view.local.volumes.size(); ++volume)
                        {
                            std::wstring suffix = L".local" +
                                std::to_wstring(volume) + L".raw";
                            paths.push_back(filePath(view.directory, name,
                                suffix.c_str()));
                        }
                        for (std::size_t volume = 0;
                            volume < view.local.volumes.size(); ++volume)
                        {
                            const UINT edge =
                                view.local.volumes[volume].edge;
                            const UINT64 expect =
                                static_cast<UINT64>(edge) *
                                static_cast<UINT64>(edge) * 4ull;
                            const HRESULT rawHr =
                                ltarget.localCapture.read(
                                    static_cast<UINT>(volume), localRaw);
                            if (FAILED(rawHr) || expect == 0 ||
                                static_cast<UINT64>(localRaw.size()) !=
                                    expect)
                            {
                                return R5_UNEXPECTED;
                            }
                        }
                    }
                    if (view.local.cookie)
                    {
                        localCookieBases.back() = paths.size();
                        paths.push_back(filePath(
                            view.directory, name, L".cookie"));
                        std::vector<std::uint8_t> bytes;
                        if (!appendCookieBytes(bytes, *view.local.cookie))
                        {
                            return R5_UNEXPECTED;
                        }
                        localCookieBytes.push_back(std::move(bytes));
                    }
                    else
                    {
                        localCookieBytes.emplace_back();
                    }
                    if (view.local.cookie2)
                    {
                        if (!view.local.cookie ||
                            view.local.cookie2Mask == 0u ||
                            view.local.cookie2 == view.local.cookie ||
                            view.local.cookie2->hash ==
                                view.local.cookie->hash)
                        {
                            return R5_UNEXPECTED;
                        }
                        localCookie2Bases.back() = paths.size();
                        paths.push_back(filePath(
                            view.directory, name, L".cookie2"));
                        std::vector<std::uint8_t> bytes;
                        if (!appendCookieBytes(bytes, *view.local.cookie2))
                        {
                            return R5_UNEXPECTED;
                        }
                        localCookie2Bytes.push_back(std::move(bytes));
                    }
                    else
                    {
                        if (view.local.cookie2Mask != 0u)
                        {
                            return R5_UNEXPECTED;
                        }
                        localCookie2Bytes.emplace_back();
                    }
                }
                else
                {
                    localReceipts.emplace_back();
                    localCookieBytes.emplace_back();
                    localCookie2Bytes.emplace_back();
                }
            }
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        if (views.empty())
            return R5_UNEXPECTED;
        std::vector<HANDLE> files;
        std::size_t created = 0;
        HRESULT hr = S_OK;
        try
        {
            files.resize(paths.size(), INVALID_HANDLE_VALUE);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            files[i] = CreateFileW(paths[i].c_str(), GENERIC_WRITE, 0, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (files[i] == INVALID_HANDLE_VALUE)
            {
                hr = HRESULT_FROM_WIN32(GetLastError());
                break;
            }
            ++created;
        }
        if (SUCCEEDED(hr))
        {
            for (std::size_t i = 0; i < views.size(); ++i)
            {
                const level_view::View& view = *views[i];
                const Target& target = slot.targets[view.pip ? 1 : 0];
                const std::size_t base = pathBases[i];
                hr = writeTexture(files[base], target.idReadback.cpu,
                    target.idReadback.footprint, view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = view.pip && gradePresentEnabled()
                    ? writeTextureBpp(files[base + 1],
                        target.colorReadback.cpu,
                        target.colorReadback.footprint,
                        view.width, view.height, 8)
                    : writeTexture(files[base + 1],
                        view.pip ? target.colorReadback.cpu : slot.outputCpu,
                        view.pip ? target.colorReadback.footprint : target.outputFootprint,
                        view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = writeTexture(files[base + 2], target.depthReadback.cpu,
                    target.depthReadback.footprint, view.width, view.height);
                if (FAILED(hr))
                    break;
                if (!view.pip && uiPresentFile != kNoPath)
                {
                    hr = writeTexture(files[uiPresentFile], target.uiPresentReadback.cpu,
                        target.uiPresentReadback.footprint, view.width, view.height);
                    if (FAILED(hr))
                        break;
                }
                if (postFiles[i] != kNoPath)
                {
                    hr = writeTextureBpp(files[postFiles[i]],
                        target.postReadback.cpu, target.postReadback.footprint,
                        view.width, view.height, 8);
                    if (FAILED(hr))
                        break;
                }
                if (!view.pip && exposureFile != kNoPath)
                {
                    hr = writeExposureTrace(files[exposureFile], view);
                    if (FAILED(hr))
                        break;
                }
                if (postPpBases[i] != kNoPath)
                {
                    const auto ppBase = postPpBases[i];
                    hr = writePostPpTrace(files[ppBase], view, target);
                    if (FAILED(hr))
                        break;
                    if (target.prePpCaptured)
                    {
                        const auto& capture = target.prePpReadback;
                        hr = writeTextureBpp(files[ppBase + 1], capture.cpu, capture.footprint,
                            view.width, view.height, 8);
                        if (FAILED(hr))
                            break;
                    }
                }
                if (gradeLensBases[i] != kNoPath)
                {
                    for (std::size_t j = 0; j < target.gradeLensReadbacks.size(); ++j)
                    {
                        const auto& capture = target.gradeLensReadbacks[j];
                        hr = writeTextureBpp(files[gradeLensBases[i] + j], capture.cpu,
                            capture.footprint, view.width, view.height, 8);
                        if (FAILED(hr))
                            break;
                    }
                    if (FAILED(hr))
                        break;
                }
                if (postBlurBases[i] != kNoPath)
                {
                    for (std::size_t j = 0; j < target.postBlurReadbacks.size(); ++j)
                    {
                        const auto& capture = target.postBlurReadbacks[j];
                        const auto& layout = capture.footprint;
                        hr = writeTextureBpp(files[postBlurBases[i] + j], capture.cpu, layout,
                            layout.Width, layout.Height, 8);
                        if (FAILED(hr))
                            break;
                    }
                    if (FAILED(hr))
                        break;
                }
                if (postBloomBases[i] != kNoPath)
                {
                    const char* skip = view.pip ? "pip" : legacyN7Mode() ? "legacy_n7" : target.postBloomSkip;
                    hr = writePostBloomTrace(files[postBloomBases[i]], view, skip, target.postBloomResponse);
                    if (FAILED(hr))
                        break;
                    if (!skip)
                    {
                        const auto& capture = target.postBloomReadback;
                        const auto& layout = capture.footprint;
                        hr = writeTextureBpp(files[postBloomBases[i] + 1], capture.cpu, layout,
                            layout.Width, layout.Height, 8);
                        if (FAILED(hr))
                            break;
                        if (target.postBloomResponse.mode == level_post_bloom::ResponseMode::mapBeforeBlur)
                        {
                            const auto& blur2 = target.postBloomBlur2Readback;
                            const auto& blurLayout = blur2.footprint;
                            hr = writeTextureBpp(files[postBloomBases[i] + 2], blur2.cpu, blurLayout,
                                blurLayout.Width, blurLayout.Height, 8);
                            if (FAILED(hr))
                                break;
                        }
                    }
                }
                if (postBloomDownsampleBases[i] != kNoPath)
                {
                    const auto base = postBloomDownsampleBases[i];
                    const char* skip = target.postBloomDownsampleSkip;
                    hr = writePostBloomDownsampleTrace(files[base], view, skip);
                    if (FAILED(hr))
                        break;
                    if (!skip)
                    {
                        for (std::size_t j = 0; j < target.postBloomDownsampleReadbacks.size(); ++j)
                        {
                            const auto& capture = target.postBloomDownsampleReadbacks[j];
                            const auto& layout = capture.footprint;
                            hr = writeTextureBpp(files[base + 1 + j], capture.cpu, layout,
                                layout.Width, layout.Height, 8);
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                }
                if (postBloomUpsampleBases[i] != kNoPath)
                {
                    const auto base = postBloomUpsampleBases[i];
                    const char* skip = target.postBloomUpsampleSkip;
                    hr = writePostBloomUpsampleTrace(files[base], view, skip);
                    if (FAILED(hr))
                        break;
                    if (!skip)
                    {
                        for (std::size_t j = 0; j < target.postBloomUpsampleReadbacks.size(); ++j)
                        {
                            const auto& capture = target.postBloomUpsampleReadbacks[j];
                            const auto& layout = capture.footprint;
                            hr = writeTextureBpp(files[base + 1 + j], capture.cpu, layout,
                                layout.Width, layout.Height, 8);
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                }
                if (postBloomCombineBases[i] != kNoPath)
                {
                    const auto base = postBloomCombineBases[i];
                    const char* skip = target.postBloomCombineSkip;
                    hr = writePostBloomCombineTrace(files[base], view, target);
                    if (FAILED(hr))
                        break;
                    if (!skip)
                    {
                        const auto& capture = target.postBloomCombineReadback;
                        const auto& layout = capture.footprint;
                        hr = writeTextureBpp(files[base + 1], capture.cpu, layout,
                            layout.Width, layout.Height, 8);
                        if (FAILED(hr))
                            break;
                    }
                }
                if (postShaftsBases[i] != kNoPath)
                {
                    auto fileIndex = postShaftsBases[i];
                    hr = writePostShaftsTrace(files[fileIndex++], view, target);
                    if (FAILED(hr))
                        break;
                    if (!target.postShaftsSkip)
                    {
                        const auto& capture = target.postShaftsReadback;
                        const auto& layout = capture.footprint;
                        hr = writeTextureBpp(files[fileIndex++], capture.cpu, layout,
                            layout.Width, layout.Height, 8);
                        if (FAILED(hr))
                            break;
                    }
                    hr = writePostShaftsBlurTrace(files[fileIndex++], view, target);
                    if (FAILED(hr))
                        break;
                    if (!target.postShaftsSkip)
                    {
                        for (const auto& capture : target.postShaftsBlurReadbacks)
                        {
                            const auto& layout = capture.footprint;
                            hr = writeTextureBpp(files[fileIndex++], capture.cpu, layout,
                                layout.Width, layout.Height, 8);
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                    hr = writePostShaftsFinalTrace(files[fileIndex++], view, target);
                    if (FAILED(hr))
                        break;
                    if (!target.postShaftsFinalSkip)
                    {
                        for (const auto& capture : target.postShaftsFinalReadbacks)
                        {
                            const auto& layout = capture.footprint;
                            hr = writeTextureBpp(files[fileIndex++], capture.cpu, layout,
                                layout.Width, layout.Height, 8);
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                }
                if (postDofBases[i] != kNoPath)
                {
                    auto fileIndex = postDofBases[i];
                    hr = writePostDofTrace(files[fileIndex++], view, target);
                    if (FAILED(hr))
                        break;
                    if (!target.postDofSkip)
                    {
                        for (std::size_t j = 0; j < target.postDofReadbacks.size(); ++j)
                        {
                            const auto& capture = target.postDofReadbacks[j];
                            const auto& layout = capture.footprint;
                            hr = writeTextureBpp(files[fileIndex++], capture.cpu, layout,
                                layout.Width, layout.Height, j == 1 ? 4 : 8);
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                    if (target.postDofFixtureReady)
                    {
                        const auto& capture = target.postDofFixtureReadback;
                        const auto& layout = capture.footprint;
                        hr = writeTextureBpp(files[fileIndex], capture.cpu, layout, layout.Width, layout.Height, 8);
                        if (FAILED(hr))
                            break;
                    }
                }
                if (velocityFiles[i] != kNoPath)
                {
                    hr = writeTexture(files[velocityFiles[i]],
                        target.velocityReadback.cpu,
                        target.velocityReadback.footprint,
                        view.width, view.height);
                    if (FAILED(hr))
                        break;
                }
                if (scopeFiles[i] != kNoPath)
                {
                    // Scope target is main-sized, not PiP-sized.
                    hr = writeTextureBpp(files[scopeFiles[i]],
                        target.scopeReadback.cpu,
                        target.scopeReadback.footprint,
                        target.scopeWidth, target.scopeHeight,
                        gradePresentEnabled() ? 8 : 4);
                    if (FAILED(hr))
                        break;
                }
                hr = writeFileContents(
                    files[base + 3], receipts[i].data(), receipts[i].size());
                if (FAILED(hr))
                    break;
                if (view.foliage)
                {
                    hr = writeFileContents(files[base + 4],
                        treeReceipts[i].data(), treeReceipts[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (view.rigid.active)
                {
                    hr = writeFileContents(files[rigidFiles[i]],
                        rigidReceipts[i].data(), rigidReceipts[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (view.skin.active)
                {
                    hr = writeFileContents(files[skinFiles[i]],
                        skinReceipts[i].data(), skinReceipts[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (view.hands.active && !view.pip)
                {
                    hr = writeFileContents(files[handsFiles[i]],
                        handsReceipts[i].data(), handsReceipts[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (view.equipment.active && !view.pip)
                {
                    hr = writeFileContents(files[equipmentFiles[i]],
                        equipmentReceipts[i].data(),
                        equipmentReceipts[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (view.wallmarks.active)
                {
                    const std::string& bytes =
                        wallmarkReceipts[i];
                    if (bytes.size() !=
                        view.wallmarks.draws.size() * 56u)
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[wallmarkFiles[i]],
                        bytes.data(), bytes.size());
                    if (FAILED(hr))
                        break;
                }
                // N7 M1 deferred (G): the four planes follow every legacy
                // file of the same view, so rollback still deletes in
                // creation order.
                if (gbufferBases[i] != kNoPath && gbufferDataBases[i] != kNoPath)
                {
                    const std::size_t gbase = gbufferBases[i];
                    const std::size_t dbase = gbufferDataBases[i];
                    hr = writeFileContents(files[gbase],
                        gbufferBytes[dbase].data(), gbufferBytes[dbase].size());
                    if (FAILED(hr))
                        break;
                    hr = writeFileContents(files[gbase + 1],
                        gbufferBytes[dbase + 1].data(),
                        gbufferBytes[dbase + 1].size());
                    if (FAILED(hr))
                        break;
                    hr = writeFileContents(files[gbase + 2],
                        gbufferBytes[dbase + 2].data(),
                        gbufferBytes[dbase + 2].size());
                    if (FAILED(hr))
                        break;
                    hr = writeFileContents(files[gbase + 3],
                        gbufferBytes[dbase + 3].data(),
                        gbufferBytes[dbase + 3].size());
                    if (FAILED(hr))
                        break;
                    // N7 M1 native weather (L): .sky.raw then .weather.raw
                    // after .scene.raw, same view, same rollback.
                    hr = writeFileContents(files[gbase + 4],
                        gbufferBytes[dbase + 4].data(),
                        gbufferBytes[dbase + 4].size());
                    if (FAILED(hr))
                        break;
                    hr = writeFileContents(files[gbase + 5],
                        gbufferBytes[dbase + 5].data(),
                        gbufferBytes[dbase + 5].size());
                    if (FAILED(hr))
                        break;
                }
                if (fxBases[i] != kNoPath && fxDataBases[i] != kNoPath)
                {
                    const std::size_t fbase = fxBases[i];
                    const std::size_t dbase = fxDataBases[i];
                    for (unsigned stage = 0;
                        stage < FxCapture::kStageCount; ++stage)
                    {
                        hr = writeFileContents(files[fbase + stage],
                            fxBytes[dbase + stage].data(),
                            fxBytes[dbase + stage].size());
                        if (FAILED(hr))
                            break;
                    }
                    if (FAILED(hr))
                        break;
                }
                // N7 M2 sun shadows (L): nine files per sampled active view
                // in creation order, same all-or-none rollback as above.
                // N7 M2 models (L): three .sun<c>.models files after the
                // nine, same rollback; earlier receipts keep their exact
                // previous bytes and positions.
                if (shadowBases[i] != kNoPath && shadowDataBases[i] != kNoPath)
                {
                    const std::size_t sbase = shadowBases[i];
                    const std::size_t sdata = shadowDataBases[i];
                    for (unsigned cascade = 0; cascade < 3; ++cascade)
                    {
                        hr = writeFileContents(files[sbase + cascade * 3],
                            shadowBytes[sdata + cascade].data(),
                            shadowBytes[sdata + cascade].size());
                        if (FAILED(hr))
                            break;
                        const std::vector<std::uint32_t>& words =
                            target.shadowIssued[cascade];
                        hr = writeFileContents(files[sbase + cascade * 3 + 1],
                            words.data(),
                            words.size() * sizeof(std::uint32_t));
                        if (FAILED(hr))
                            break;
                        const std::vector<std::uint32_t>& treeWords =
                            target.treeIssued[cascade];
                        hr = writeFileContents(files[sbase + cascade * 3 + 2],
                            treeWords.data(),
                            treeWords.size() * sizeof(std::uint32_t));
                        if (FAILED(hr))
                            break;
                    }
                    if (FAILED(hr))
                        break;
                }
                if (modelBases[i] != kNoPath)
                {
                    const std::size_t mbase = modelBases[i];
                    for (unsigned cascade = 0; cascade < 3; ++cascade)
                    {
                        const std::vector<std::uint32_t>& modelWords =
                            target.modelIssued[cascade];
                        hr = writeFileContents(files[mbase + cascade],
                            modelWords.data(),
                            modelWords.size() * sizeof(std::uint32_t));
                        if (FAILED(hr))
                            break;
                    }
                    if (FAILED(hr))
                        break;
                }
                if (particlesFiles[i] != kNoPath)
                {
                    const std::string& bytes = particlesReceipts[i];
                    if (bytes.size() %
                            ParticlePass::kReceiptRowBytes != 0)
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[particlesFiles[i]],
                        bytes.data(), bytes.size());
                    if (FAILED(hr))
                        break;
                }
                if (distortionFiles[i] != kNoPath)
                {
                    hr = writeFileContents(files[distortionFiles[i]],
                        distortionBytes[i].data(),
                        distortionBytes[i].size());
                    if (FAILED(hr))
                        break;
                }
                if (forwardFiles[i] != kNoPath)
                {
                    const std::string& bytes = forwardReceipts[i];
                    if (bytes.size() %
                            ForwardPass::kReceiptRowBytes != 0)
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[forwardFiles[i]],
                        bytes.data(), bytes.size());
                    if (FAILED(hr))
                        break;
                }
                // N7 M4 emissive: .emit, .emissive.raw, then the main-view
                // .emissive_bloom.raw, in creation order under the same
                // rollback as above.
                // N7 M4 transparent: the reverified issued words, in the
                // same all-or-none rollback as above.
                if (transparentFiles[i] != kNoPath)
                {
                    const std::vector<std::uint32_t>& words =
                        target.transparentTarget.issued();
                    if (words.size() !=
                        (view.transparent.priority.size() +
                            view.transparent.sorted.size() +
                            view.transparent.hud.size() +
                            view.transparent.distort.size()) * 10u)
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[transparentFiles[i]],
                        words.data(),
                        words.size() * sizeof(std::uint32_t));
                    if (FAILED(hr))
                        break;
                }
                // N7 M4 meadow: the reverified issued words (empty for an
                // active empty stream), in the same all-or-none rollback
                // as above.
                if (meadowFiles[i] != kNoPath)
                {
                    const std::vector<std::uint32_t>& words =
                        target.meadowTarget.issued();
                    if (words.size() !=
                        (view.meadow.lods.size() +
                            view.meadow.batches.size()) *
                        static_cast<std::size_t>(
                            MeadowPass::kReceiptWords))
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[meadowFiles[i]],
                        words.data(),
                        words.size() * sizeof(std::uint32_t));
                    if (FAILED(hr))
                        break;
                }
                // N7 local (L): the verified .local receipt, then every
                // volume raw re-read post-fence into the reused scratch,
                // then the optional cookie and cookie2, in creation
                // order under the same all-or-none rollback as above.
                if (localBases[i] != kNoPath)
                {
                    hr = writeFileContents(files[localBases[i]],
                        localReceipts[i].data(),
                        localReceipts[i].size());
                    if (FAILED(hr))
                        break;
                    if (localRawBases[i] != kNoPath)
                    {
                        const std::size_t volumes =
                            view.local.volumes.size();
                        for (std::size_t volume = 0; volume < volumes;
                            ++volume)
                        {
                            const UINT edge =
                                view.local.volumes[volume].edge;
                            const UINT64 expect =
                                static_cast<UINT64>(edge) *
                                static_cast<UINT64>(edge) * 4ull;
                            hr = target.localCapture.read(
                                static_cast<UINT>(volume), localRaw);
                            if (FAILED(hr) || expect == 0 ||
                                static_cast<UINT64>(localRaw.size()) !=
                                    expect)
                            {
                                hr = R5_UNEXPECTED;
                                break;
                            }
                            hr = writeFileContents(
                                files[localRawBases[i] + volume],
                                localRaw.data(), localRaw.size());
                            if (FAILED(hr))
                                break;
                        }
                        if (FAILED(hr))
                            break;
                    }
                    if (localCookieBases[i] != kNoPath)
                    {
                        hr = writeFileContents(
                            files[localCookieBases[i]],
                            localCookieBytes[i].data(),
                            localCookieBytes[i].size());
                        if (FAILED(hr))
                            break;
                    }
                    if (localCookie2Bases[i] != kNoPath)
                    {
                        hr = writeFileContents(
                            files[localCookie2Bases[i]],
                            localCookie2Bytes[i].data(),
                            localCookie2Bytes[i].size());
                        if (FAILED(hr))
                            break;
                    }
                }
                if (emissiveBases[i] != kNoPath &&
                    emissiveDataBases[i] != kNoPath)
                {
                    const std::size_t ebase = emissiveBases[i];
                    const std::size_t edata = emissiveDataBases[i];
                    const std::vector<std::uint32_t>& words =
                        target.emissiveIssued;
                    const UINT64 emissivePasses =
                        view.pip ? 1ull : 2ull;
                    const UINT64 emissiveWords =
                        static_cast<UINT64>(
                            view.emissive.draws.size()) *
                        static_cast<UINT64>(
                            EmissivePass::kReceiptWords) * emissivePasses;
                    if (emissiveWords !=
                        static_cast<UINT64>(words.size()))
                    {
                        hr = R5_UNEXPECTED;
                        break;
                    }
                    hr = writeFileContents(files[ebase], words.data(),
                        words.size() * sizeof(std::uint32_t));
                    if (FAILED(hr))
                        break;
                    hr = writeFileContents(files[ebase + 1],
                        emissiveBytes[edata].data(),
                        emissiveBytes[edata].size());
                    if (FAILED(hr))
                        break;
                    if (!view.pip)
                    {
                        hr = writeFileContents(files[ebase + 2],
                            emissiveBytes[edata + 1].data(),
                            emissiveBytes[edata + 1].size());
                        if (FAILED(hr))
                            break;
                    }
                }
            }
        }
        for (HANDLE file : files)
            if (file != INVALID_HANDLE_VALUE && !CloseHandle(file) && SUCCEEDED(hr))
                hr = HRESULT_FROM_WIN32(GetLastError());
        if (FAILED(hr))
            for (std::size_t i = 0; i < created; ++i)
                DeleteFileW(paths[i].c_str());
        return hr;
    }

    static HRESULT writePostBloomTrace(HANDLE file, const level_view::View& view, const char* skip,
        const level_post_bloom::BuildResponse& recordedResponse)
    {
        using level_post_bloom::SettingsSource;
        const auto& settings = view.postBloom;
        const char* source = "disabled";
        switch (settings.source)
        {
        case SettingsSource::disabled: break;
        case SettingsSource::console: source = "console"; break;
        case SettingsSource::environment: source = "environment"; break;
        case SettingsSource::missingEnvironment: source = "missing_environment"; break;
        }
        const auto half = level_post_bloom::buildExtent({view.width, view.height});
        const auto response = skip ? level_post_bloom::BuildResponse{} : recordedResponse;
        const bool mapBeforeBlur = response.mode == level_post_bloom::ResponseMode::mapBeforeBlur;
        char line[512];
        const int length = std::snprintf(line, sizeof(line),
            "SSFX_BLOOM_BUILD view=%s frame=%u play=%u status=%s reason=%s enabled=%u source=%s "
            "threshold=%a exposure=%a sky_intensity=%a sky_epsilon=%a "
            "input_domain=%s render=%ux%u build=%ux%u "
            "response_active=%u response_exposure_scale=%a%s\n",
            view.pip ? "pip" : "main", view.frame, view.play, skip ? "skip" : "run",
            skip ? skip : "none", settings.source == SettingsSource::disabled ? 0u : 1u, source,
            static_cast<double>(settings.threshold), static_cast<double>(settings.exposure),
            static_cast<double>(settings.skyIntensity), static_cast<double>(level_post_bloom::skyEpsilon),
            mapBeforeBlur ? "aces_display_unorm8_in_fp16" : "native_linear_fp16",
            view.width, view.height, half.width, half.height,
            unsigned(response.mapsInBuild()), static_cast<double>(response.exposureScale),
            mapBeforeBlur ? " response_mode=2 blur2_suffix=.ssfx_bloom.blur.2.raw" : "");
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(line))
            return R5_UNEXPECTED;
        return writeFileContents(file, line, static_cast<std::size_t>(length));
    }

    static HRESULT writePostBloomDownsampleTrace(HANDLE file, const level_view::View& view, const char* skip)
    {
        char receipt[2048];
        int length = std::snprintf(receipt, sizeof(receipt),
            "SSFX_BLOOM_DOWNSAMPLE view=main frame=%u play=%u status=%s reason=%s "
            "radius=%a display=%ux%u format=rgba16_float sampler=linear_clamp\n",
            view.frame, view.play, skip ? "skip" : "run", skip ? skip : "none",
            static_cast<double>(view.postBloom.downsampleRadius), view.width, view.height);
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        auto used = static_cast<std::size_t>(length);
        if (skip)
            return writeFileContents(file, receipt, used);

        const auto passes = level_post_bloom::makeDownsamplePasses(
            {view.width, view.height}, view.postBloom.downsampleRadius);
        if (!passes)
            return R5_UNEXPECTED;
        for (std::size_t i = 0; i < passes->size(); ++i)
        {
            const auto& pass = (*passes)[i];
            length = std::snprintf(receipt + used, sizeof(receipt) - used,
                "scale=%u source=%ux%u viewport=%ux%u blur_setup=%a,%a,%a,%a\n",
                level_post_bloom::downsampleDivisors[i], pass.sourceExtent.width, pass.sourceExtent.height,
                pass.destinationExtent.width, pass.destinationExtent.height, static_cast<double>(pass.blurSetup[0]),
                static_cast<double>(pass.blurSetup[1]), static_cast<double>(pass.blurSetup[2]),
                static_cast<double>(pass.blurSetup[3]));
            if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt) - used)
                return R5_UNEXPECTED;
            used += static_cast<std::size_t>(length);
        }
        return writeFileContents(file, receipt, used);
    }

    static HRESULT writePostBloomUpsampleTrace(HANDLE file, const level_view::View& view, const char* skip)
    {
        char receipt[2048];
        int length = std::snprintf(receipt, sizeof(receipt),
            "SSFX_BLOOM_UPSAMPLE view=main frame=%u play=%u status=%s reason=%s "
            "radius=%a display=%ux%u format=rgba16_float sampler=linear_clamp\n",
            view.frame, view.play, skip ? "skip" : "run", skip ? skip : "none",
            static_cast<double>(view.postBloom.downsampleRadius), view.width, view.height);
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        auto used = static_cast<std::size_t>(length);
        if (skip)
            return writeFileContents(file, receipt, used);

        const auto passes = level_post_bloom::makeUpsamplePasses(
            {view.width, view.height}, view.postBloom.downsampleRadius);
        if (!passes)
            return R5_UNEXPECTED;
        for (std::size_t i = 0; i < passes->size(); ++i)
        {
            const auto& pass = (*passes)[i];
            const auto downScale = level_post_bloom::downsampleDivisors[pass.downsampleIndex];
            const auto bloomScale = i == 0 ? downScale : level_post_bloom::upsampleDivisors[i - 1];
            length = std::snprintf(receipt + used, sizeof(receipt) - used,
                "scale=%u s_bloom=%s%u bloom_extent=%ux%u s_downsample=down%u downsample_extent=%ux%u "
                "viewport=%ux%u blur_setup=%a,%a,%a,%a\n",
                level_post_bloom::upsampleDivisors[i], i == 0 ? "down" : "up", bloomScale,
                pass.bloomExtent.width, pass.bloomExtent.height,
                downScale, pass.downsampleExtent.width, pass.downsampleExtent.height,
                pass.destinationExtent.width, pass.destinationExtent.height, static_cast<double>(pass.blurSetup[0]),
                static_cast<double>(pass.blurSetup[1]), static_cast<double>(pass.blurSetup[2]),
                static_cast<double>(pass.blurSetup[3]));
            if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt) - used)
                return R5_UNEXPECTED;
            used += static_cast<std::size_t>(length);
        }
        return writeFileContents(file, receipt, used);
    }

    static HRESULT writePostBloomCombineTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        using level_post_bloom::SettingsSource;
        const char* skip = target.postBloomCombineSkip;
        const auto& settings = view.postBloom;
        const auto source = level_post_bloom::buildExtent({view.width, view.height});
        const auto dest = level_post_bloom::buildExtent(settings.screenRes);
        const char* exposureSource = "disabled";
        switch (settings.source)
        {
        case SettingsSource::disabled: break;
        case SettingsSource::console: exposureSource = "console"; break;
        case SettingsSource::environment: exposureSource = "environment"; break;
        case SettingsSource::missingEnvironment: exposureSource = "missing_environment"; break;
        }
        const auto& grade = settings.grade;
        const auto& gates = view.postBloomGates;
        const char* consumeSkip = target.gradeBloomSkip;
        const char* lensSkip = target.gradeLensLayersSkip;
        char receipt[1536];
        int length = std::snprintf(receipt, sizeof(receipt),
            "SSFX_BLOOM_COMBINE view=main frame=%u play=%u status=%s reason=%s "
            "s_ssfx_bloom=up2 input=%ux%u screen_res=%ux%u output=%ux%u format=rgba16_float sampler=linear_clamp "
            "exposure_source=%s exposure=%a vibrance=%a mask=%u mask_control=%u mask_active=%u "
            "grade_exposure=%a grade_saturation=%a grade_color=%a,%a,%a use_aces=%u\n"
            "SSFX_BLOOM_CONSUME status=%s reason=%s hud_x=%a fakescope_y=%a pnv_mode=%d "
            "scene=%s scene_extent=%ux%u scene_format=rgba16_float dof=%s exposure_scale=%a "
            "combine=%s output=.color.raw map=%s encode=%s main_aces=%u\n"
            "LENS_LAYERS_GRADE status=%s reason=%s\n",
            view.frame, view.play, skip ? "skip" : "run", skip ? skip : "none",
            source.width, source.height, settings.screenRes.width, settings.screenRes.height,
            dest.width, dest.height, exposureSource, static_cast<double>(settings.exposure),
            static_cast<double>(settings.vibrance), unsigned(settings.maskEnabled),
            unsigned(settings.maskControl), unsigned(level_post_bloom::maskActive(settings)),
            static_cast<double>(grade.exposure), static_cast<double>(grade.saturation),
            static_cast<double>(grade.color[0]), static_cast<double>(grade.color[1]),
            static_cast<double>(grade.color[2]), unsigned(grade.useAces),
            consumeSkip ? "skip" : "run", consumeSkip ? consumeSkip : "none",
            static_cast<double>(gates.hudX), static_cast<double>(gates.fakeScopeRadius), gates.pnvMode,
            target.postSceneCaptured ? ".post.raw" : "none", view.width, view.height,
            target.postDofSkip ? target.postDofSkip : "run", static_cast<double>(target.gradeExposureScale),
            skip ? "none" : ".ssfx_bloom.combine.raw",
            !target.gradeMainAces ? "reinhard"
                : grade.useAces ? (consumeSkip ? "aces_odt" : "aces_odt_blend_soft")
                                : (consumeSkip ? "r4_plain" : "r4_plain_blend_soft"),
            target.gradeMainAces ? "pow_1_over_2_2" : "srgb", unsigned(target.gradeMainAces),
            lensSkip ? "skip" : "applied", lensSkip ? lensSkip : "none");
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        if (target.lensExposure > 0.f)
        {
            const int added = std::snprintf(receipt + length, sizeof(receipt) - length,
                "LENS_EXPOSURE lens=%a grade=%a match=%u mismatch_frames=%llu\n",
                static_cast<double>(target.lensExposure), static_cast<double>(target.lensGradeExposure),
                unsigned(target.lensExposure == target.lensGradeExposure),
                static_cast<unsigned long long>(target.lensExposureMismatches));
            if (added <= 0 || static_cast<std::size_t>(added) >= sizeof(receipt) - length)
                return R5_UNEXPECTED;
            length += added;
        }
        if (postTraceTestEnabled())
            return writeFileContents(file, receipt, static_cast<std::size_t>(length));

        const auto remaining = sizeof(receipt) - static_cast<std::size_t>(length);
        const auto* correctionSkip = target.imageCorrectionsSkip;
        int correctionLength;
        if (correctionSkip)
            correctionLength = std::snprintf(receipt + length, remaining,
                "IMG_CORRECTIONS status=skip reason=%s\n", correctionSkip);
        else
        {
            const auto& corrections = *view.imageCorrections;
            correctionLength = std::snprintf(receipt + length, remaining,
                "IMG_CORRECTIONS status=run reason=none domain=display_rgb "
                "pp_img_corrections=%a,%a,%a,0x1p+0 pp_img_cg=%a,%a,%a,0x1p+0\n",
                static_cast<double>(corrections.exposure), static_cast<double>(corrections.gamma),
                static_cast<double>(corrections.saturation), static_cast<double>(corrections.color[0]),
                static_cast<double>(corrections.color[1]), static_cast<double>(corrections.color[2]));
        }
        if (correctionLength <= 0 || static_cast<std::size_t>(correctionLength) >= remaining)
            return R5_UNEXPECTED;
        return writeFileContents(file, receipt, static_cast<std::size_t>(length + correctionLength));
    }

    HRESULT writeExposureTrace(HANDLE file, const level_view::View& view) const
    {
        std::uint32_t sourceFrame = 0, generation = 0;
        float scale = 1.f, measured = 0.f, adapted = 0.f;
        level_exposure::FoldTiming timing{};
        const bool applied = appliedExposure(view, scale, sourceFrame, generation, measured, adapted, &timing);
        char receipt[320];
        const int length = std::snprintf(receipt, sizeof(receipt),
            "EXPOSURE frame=%u play=%u applied=%u source_frame=%u generation=%u "
            "dt=%a device_dt=%u startup_reset=%u measured=%a adapted=%a scale=%a\n",
            view.frame, view.play, unsigned(applied), sourceFrame, generation,
            double(timing.dt), unsigned(timing.usedDeviceDt), unsigned(timing.startupReset),
            double(measured), double(adapted), double(scale));
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        if (exposureFoldTrace_.empty())
            return writeFileContents(file, receipt, static_cast<std::size_t>(length));
        const std::string traced = std::string(receipt, static_cast<std::size_t>(length)) + exposureFoldTrace_;
        return writeFileContents(file, traced.data(), traced.size());
    }

    static HRESULT writePostPpTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        const auto& pp = *view.postPp;
        const auto* skip = target.postPpSkip;
        const auto* noise = pp.noiseImage.get();
        const auto* ui = !target.uiPresentSuffix ? "none" :
            std::wcscmp(target.uiPresentSuffix, L".ui-early.present.raw") == 0 ? "early_overwritten" : "after_scene_copy";
        const bool bgra = target.outputFootprint.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
        char receipt[2048];
        const int length = std::snprintf(receipt, sizeof(receipt),
            "PHASE_PP view=main frame=%u play=%u status=%s reason=%s extent=%ux%u\n"
            "grade_input=%s pre_pp=%s pre_pp_format=rgba16_float domain=display_rgb "
            "delivered=.color.raw rtv=%s archive=rgba8 ui_order_sample=%s "
            "sequence=%s correction_status=%s\n"
            "color=0x%08x gray_color=0x%08x brightness=%a,%a,%a "
            "gray=%a gray_alpha=%u noise=%a noise_alpha=%u "
            "cmap_element=%u cmap_influence=%a cmap_interpolate=%a duality=%a,%a blur=%a\n"
            "right_uv=%a,%a,%a,%a left_uv=%a,%a,%a,%a noise_uv=%a,%a,%a,%a\n"
            "noise_asset=%s extent=%ux%u dxgi_format=%u mips=%zu sampler=trilinear_wrap mip_bias=%a "
            "noise_scale=%a noise_fps=%a scene_sampler=linear_clamp\n",
            view.frame, view.play, skip ? "skip" : "run", skip ? skip : "none", view.width, view.height,
            target.postSceneCaptured ? ".post.raw" : "none", target.prePpCaptured ? ".pre_pp.raw" : "none",
            bgra ? "bgra8_unorm" : "rgba8_unorm", ui,
            skip ? "map,encode,img_corrections,sdr_store,scene_copy" :
                "map,encode,img_corrections,phase_pp,sdr_store,scene_copy",
            target.imageCorrectionsSkip ? target.imageCorrectionsSkip : "run",
            pp.color, pp.grayColor, double(pp.brightness[0]), double(pp.brightness[1]), double(pp.brightness[2]),
            double(pp.grayAmount), pp.grayColor >> 24, double(pp.noiseAmount), pp.color >> 24,
            pp.cmap ? 4u : 0u, double(pp.cmapInfluence), double(pp.cmapInterpolate),
            double(pp.duality[0]), double(pp.duality[1]), double(pp.blur),
            double(pp.scene.right[0]), double(pp.scene.right[1]), double(pp.scene.right[2]), double(pp.scene.right[3]),
            double(pp.scene.left[0]), double(pp.scene.left[1]), double(pp.scene.left[2]), double(pp.scene.left[3]),
            double(pp.noise[0]), double(pp.noise[1]), double(pp.noise[2]), double(pp.noise[3]),
            level_post_pp::noiseName, noise ? noise->width : 0u, noise ? noise->height : 0u,
            noise ? noise->dxgiFormat : 0u, noise ? noise->mips.size() : std::size_t(0), double(pp.noiseMipBias),
            double(pp.noiseScale), double(pp.noiseFps));
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        return writeFileContents(file, receipt, static_cast<std::size_t>(length));
    }

    static HRESULT writePostShaftsTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        const auto& inputs = view.postShafts;
        const bool ran = !target.postShaftsSkip;
        char receipt[512];
        const int length = std::snprintf(receipt, sizeof(receipt),
            "SSSS_MASK view=main frame=%u play=%u eligibility=%s status=%s reason=%s draws=%u "
            "position=%s render_extent=%ux%u display_extent=%ux%u "
            "mask=%s mask_format=rgba16_float r4_store=rgba8_unorm\n",
            view.frame, view.play, level_post_shafts::decisionName(inputs.decision), ran ? "run" : "skip",
            ran ? "none" : target.postShaftsSkip, unsigned(ran),
            view.deferred ? ".position.raw" : "none", view.width, view.height, inputs.display.width, inputs.display.height,
            ran ? ".ssss.mask.raw" : "none");
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        return writeFileContents(file, receipt, static_cast<std::size_t>(length));
    }

    static HRESULT writePostShaftsBlurTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        using namespace level_post_shafts;
        const auto& inputs = view.postShafts;
        char receipt[1536];
        if (target.postShaftsSkip)
        {
            const int length = std::snprintf(receipt, sizeof(receipt),
                "SSSS_BLUR view=main frame=%u play=%u eligibility=%s status=skip reason=%s draws=0\n",
                view.frame, view.play, decisionName(inputs.decision), target.postShaftsSkip);
            if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
                return R5_UNEXPECTED;
            return writeFileContents(file, receipt, static_cast<std::size_t>(length));
        }

        const auto& blur = inputs.blur;
        const auto [u, v, angle] = projectSun(blur);
        const auto [w, h, iw, ih] = renderRes(inputs.display);
        const auto& e = blur.eyePosition;
        const auto& d = blur.eyeDirection;
        const auto& s = blur.sunDirection;
        const auto& m = blur.viewProjection;
        const int length = std::snprintf(receipt, sizeof(receipt),
            "SSSS_BLUR view=main frame=%u play=%u eligibility=%s status=run reason=none draws=%zu "
            "screen_res=%a,%a,%a,%a samples=%d len=%a format=rgba16_float r4_store=rgba8_unorm "
            "mask=.ssss.mask.raw blur1=%ls blur2=%ls blur3=%ls\n"
            "eye_position=%a,%a,%a,%a eye_direction=%a,%a,%a,%a L_sun_dir_w=%a,%a,%a,%a "
            "projected_sun_uv=%a,%a angle_cos=%a\n"
            "m_VP_row_major=%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a,%a\n"
            "ssss_params_intensity=%a ssss_params_length=%a ssss_params_steps=%a,%a,%a ssss_params_radius=%a\n",
            view.frame, view.play, decisionName(inputs.decision), blurSteps.size(),
            w, h, iw, ih, blurSamples, blurLength,
            kPostShaftsBlurSuffixes[0], kPostShaftsBlurSuffixes[1], kPostShaftsBlurSuffixes[2],
            e[0], e[1], e[2], e[3], d[0], d[1], d[2], d[3], s[0], s[1], s[2], s[3],
            u, v, angle,
            m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7],
            m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15],
            blur.intensity, blur.length, blurSteps[0], blurSteps[1], blurSteps[2], blur.radius);
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        return writeFileContents(file, receipt, static_cast<std::size_t>(length));
    }

    static HRESULT writePostShaftsFinalTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        using namespace level_post_shafts;
        const auto& inputs = view.postShafts;
        const auto& final = inputs.final;
        const auto& sun = final.sunColor;
        const bool ran = !target.postShaftsFinalSkip;
        const bool unsupported = !target.postShaftsSkip && final.jitterHq == JitterHq::bound;
        const char* status = ran ? "run" : unsupported ? "unsupported" : "skip";
        char receipt[1024];
        const int length = std::snprintf(receipt, sizeof(receipt),
            "SSSS_FINAL view=main frame=%u play=%u eligibility=%s status=%s reason=%s draws=%u "
            "scene_extent=%ux%u shafts_extent=%ux%u format=rgba16_float "
            "scene_domain=%s r4_scene_domain=display_pre_ssss "
            "jitter_hq_srv=%s dust_factor=%s L_sun_color=%a,%a,%a,%a "
            "ssss_params=%a,%a,%a,%a taps=0.5,0.25,0.25 sampler=linear_clamp "
            "pre=%ls post=%ls\n",
            view.frame, view.play, decisionName(inputs.decision), status,
            ran ? "none" : target.postShaftsFinalSkip, unsigned(ran),
            view.width, view.height, inputs.display.width, inputs.display.height,
            r5_audit::nativeOnlyRequested() ? "native_display_post_aa_post_is_term" : "native_linear_pre_grade",
            jitterHqName(final.jitterHq), ran ? "1" : "none", sun[0], sun[1], sun[2], sun[3],
            inputs.blur.intensity, inputs.blur.length, 0.0, inputs.blur.radius,
            ran ? kPostShaftsFinalSuffixes[0] : L"none", ran ? kPostShaftsFinalSuffixes[1] : L"none");
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        return writeFileContents(file, receipt, static_cast<std::size_t>(length));
    }

    static HRESULT writePostDofTrace(HANDLE file, const level_view::View& view, const Target& target)
    {
        using namespace level_post_dof;
        const auto& inputs = view.postDof;
        const unsigned ran = !target.postDofSkip;
        const char* fixtureStatus = target.postDofFixtureReady ? "run" :
            postDofFixtureEnabled() ? "no_fixture_inputs" : "disabled";
        char receipt[1536];
        int length = std::snprintf(receipt, sizeof(receipt),
            "DOF view=main frame=%u play=%u eligibility=%s status=%s reason=%s draws=%u "
            "depth_snapshots=%u scene_copies=%u pnv=%d zero=%u,%u,%u,%u dof1=%a,%a,%a,%a dof2=%a,0 "
            "dev_mProject=%a,%a,%a,%a screen_res=%ux%u raster=%ux%u hud_depth=%ux%u "
            "depth_format=d32_float color_format=rgba16_float blur2=%ux%u fixture=%s\n",
            view.frame, view.play, reasonName(inputs.reason), ran ? "run" : "skip",
            ran ? "none" : target.postDofSkip, ran, unsigned(target.postDofDepthReady), ran, inputs.pnvMode,
            unsigned(inputs.zero[0]), unsigned(inputs.zero[1]), unsigned(inputs.zero[2]), unsigned(inputs.zero[3]),
            double(inputs.params[0]), double(inputs.params[1]), double(inputs.params[2]), double(inputs.params[3]),
            double(inputs.peripheral), double(inputs.projection[0]), double(inputs.projection[1]),
            double(inputs.projection[2]), double(inputs.projection[3]), inputs.screenWidth, inputs.screenHeight,
            view.width, view.height, inputs.depthWidth, inputs.depthHeight, ran ? view.width / 2 : 0,
            ran ? view.height / 2 : 0, fixtureStatus);
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt))
            return R5_UNEXPECTED;
        auto used = static_cast<std::size_t>(length);
        if (target.postDofFixtureReady)
        {
            using namespace level_post_blur;
            constexpr auto fixture = fixtureInputs(traceExtent.width, traceExtent.height);
            static const bool dim = exactToken(L"-pbd");
            static const bool clamp = exactToken(L"-pbc");
            // The 16 taps at the impulse center are 0.384 or 0.768 texels
            // away on each active axis. Their mean bilinear weight is 0.32032.
            const double expectedRed = 0.32032 * (dim ? traceDim : traceBright);
            length = std::snprintf(receipt + used, sizeof(receipt) - used,
                "DOF_FIXTURE draws=1 scene_copies=0 raster=%ux%u blur2=%ux%u impulse=%u,%u "
                "impulse_red=%a blur_h2_clamp=%u dof1=%a,%a,%a,%a dof2=%a,0 "
                "projection_zw=%a,%a left_depth=%a right_depth=%a split_x=%u ca_xy=%a "
                "inputs=.blur.test.src.raw,.blur.test.2.raw output=.dof.fixture.raw "
                "expect_left=near_taps expect_impulse_red_approx=%.6f expect_right=ca_blur2\n",
                traceExtent.width, traceExtent.height, traceExtent.width / 2, traceExtent.height / 2,
                traceX, traceY, double(dim ? traceDim : traceBright), unsigned(clamp),
                double(fixture.params[0]), double(fixture.params[1]), double(fixture.params[2]), double(fixture.params[3]),
                double(fixture.peripheral), double(fixture.projection[2]), double(fixture.projection[3]),
                double(fixtureNearDepth), double(fixtureFarDepth), traceExtent.width / 2,
                double(chromaticOffset(fixture.screenWidth)), expectedRed);
            if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(receipt) - used)
                return R5_UNEXPECTED;
            used += static_cast<std::size_t>(length);
        }
        return writeFileContents(file, receipt, used);
    }

    static std::wstring filePath(
        const std::wstring& directory, const wchar_t* view, const wchar_t* suffix)
    {
        std::wstring path = directory;
        if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
            path.push_back(L'\\');
        path.append(view);
        path.append(suffix);
        return path;
    }

    static std::string issuedReceipt(const std::vector<level_view::Draw>& draws)
    {
        std::string text;
        for (const level_view::Draw& draw : draws)
        {
            text.append(std::to_string(draw.ordinal)).push_back(' ');
            text.append(std::to_string(draw.visual)).push_back(' ');
            text.append(std::to_string(draw.material)).push_back(' ');
            text.append(std::to_string(draw.vb)).push_back(' ');
            text.append(std::to_string(draw.ib)).push_back(' ');
            text.append(std::to_string(draw.stride)).push_back(' ');
            text.append(std::to_string(draw.baseVertex)).push_back(' ');
            text.append(std::to_string(draw.vertexCount)).push_back(' ');
            text.append(std::to_string(draw.firstIndex)).push_back(' ');
            text.append(std::to_string(draw.indexCount)).push_back('\n');
        }
        return text;
    }

    static std::string treesReceipt(
        const std::vector<level_view::TreeBatch>& trees)
    {
        static_assert(sizeof(level_view::TreeInstance) == 64,
            "tree instance upload must contain four float4 rows");
        std::size_t words = 0;
        for (const level_view::TreeBatch& tree : trees)
        {
            if (words > std::numeric_limits<std::size_t>::max() - 3)
                throw std::length_error("invalid tree receipt");
            if (tree.instances.empty() ||
                tree.instances.size() > (std::numeric_limits<std::size_t>::max() -
                    words - 3) / 16)
            {
                throw std::length_error("invalid tree receipt");
            }
            words += 3 + tree.instances.size() * 16;
        }
        if (words > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t))
            throw std::length_error("invalid tree receipt");
        if (words > kMaxTreeReceiptBytes / sizeof(std::uint32_t))
            throw std::length_error("tree receipt too large");
        std::string receipt;
        receipt.reserve(words * sizeof(std::uint32_t));
        for (const level_view::TreeBatch& tree : trees)
        {
            appendLe32(receipt, tree.ordinal);
            appendLe32(receipt, static_cast<std::uint32_t>(tree.lod));
            appendLe32(receipt, static_cast<std::uint32_t>(tree.instances.size()));
            for (const level_view::TreeInstance& instance : tree.instances)
            {
                for (float value : instance.data)
                {
                    std::uint32_t bits = 0;
                    std::memcpy(&bits, &value, sizeof bits);
                    appendLe32(receipt, bits);
                }
            }
        }
        return receipt;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((value >> shift) & 0xffu));
    }

    // N7 local (L): appends one word vector as raw LE bytes.
    static void appendWords(std::string& bytes,
        const std::vector<std::uint32_t>& words)
    {
        for (std::uint32_t word : words)
            appendLe32(bytes, word);
    }

    // N7 local (L): <4IQ cookie header words into a byte vector.
    static void appendLe32Bytes(std::vector<std::uint8_t>& bytes,
        std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<std::uint8_t>(
                (value >> shift) & 0xffu));
    }

    static void appendLe64Bytes(std::vector<std::uint8_t>& bytes,
        std::uint64_t value)
    {
        for (unsigned shift = 0; shift < 64; shift += 8)
            bytes.push_back(static_cast<std::uint8_t>(
                (value >> shift) & 0xffu));
    }

    // N7 local (L): one spot cookie image as <4IQ plus payload bytes
    // (<view>.cookie and <view>.cookie2 share this). False on an
    // empty dimension or payload, failing the whole bundle.
    static bool appendCookieBytes(std::vector<std::uint8_t>& bytes,
        const level_model_surface::Image& cookie)
    {
        if (cookie.width == 0 || cookie.height == 0 ||
            cookie.levels == 0 || cookie.bytes.empty())
        {
            return false;
        }
        bytes.reserve(24 + cookie.bytes.size());
        appendLe32Bytes(bytes, cookie.width);
        appendLe32Bytes(bytes, cookie.height);
        appendLe32Bytes(bytes, cookie.levels);
        appendLe32Bytes(bytes,
            static_cast<std::uint32_t>(cookie.format));
        appendLe64Bytes(bytes, cookie.hash);
        bytes.insert(bytes.end(), cookie.bytes.begin(),
            cookie.bytes.end());
        return true;
    }

    // N7 M4 transparent: one 9-word evidence row per draw (no phase word):
    // ordinal, family, type, influences, child-or-visual, firstIndex,
    // indexCount, vertices, lod bits. Model draws take the mesh-relative
    // words from the level_shadow_model packet; Lightmap draws take the
    // absolute level words with the catalog visual type (full 0 or
    // progressive 2 after a null guard — never the shader id in material)
    // and the outer lod bits (never the wallmark window lod). Returns
    // false when a draw cannot be receipted (fail closed).
    static bool appendTransparentWords(std::vector<std::uint32_t>& out,
        const level_transparent::Draw& draw)
    {
        std::uint32_t type = 0;
        std::uint32_t influences = 0;
        std::uint32_t childOrVisual = 0;
        std::uint32_t firstIndex = 0;
        std::uint32_t indexCount = 0;
        std::uint32_t vertices = 0;
        if (draw.family == level_transparent::Family::Lightmap)
        {
            if (draw.base || draw.normals || draw.cube)
                return false;
            const level_catalog::VisualEntry* visual =
                level_catalog::instance().findVisual(draw.level.visual);
            if (visual == nullptr)
                return false;
            type = visual->type;
            childOrVisual = draw.level.visual;
            firstIndex = draw.level.firstIndex;
            indexCount = draw.level.indexCount;
            vertices = draw.level.vertexCount;
        }
        else
        {
            if (!draw.model.mesh)
                return false;
            type = draw.model.type;
            influences = draw.model.mesh->influences;
            childOrVisual = draw.model.child;
            firstIndex = draw.model.first;
            indexCount = draw.model.count;
            vertices = draw.model.vertices;
        }
        std::uint32_t lodBits = 0;
        static_assert(sizeof(lodBits) == sizeof(draw.lod));
        std::memcpy(&lodBits, &draw.lod, sizeof(lodBits));
        out.push_back(draw.ordinal);
        out.push_back(static_cast<std::uint32_t>(draw.family));
        out.push_back(type);
        out.push_back(influences);
        out.push_back(childOrVisual);
        out.push_back(firstIndex);
        out.push_back(indexCount);
        out.push_back(vertices);
        out.push_back(lodBits);
        return true;
    }

    // N7 M4 meadow: FNV-1a 64 over tight little-endian bytes, matching
    // the pass receipt hashes word for word.
    static void meadowFnvFloat(float value, std::uint64_t& state) noexcept
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        for (int b = 0; b < 4; ++b)
        {
            state ^= static_cast<std::uint64_t>((bits >> (8 * b)) & 0xFFu);
            state *= 1099511628211ull;
        }
    }

    static void meadowFnvU32(std::uint32_t value,
        std::uint64_t& state) noexcept
    {
        for (int b = 0; b < 4; ++b)
        {
            state ^= static_cast<std::uint64_t>((value >> (8 * b)) & 0xFFu);
            state *= 1099511628211ull;
        }
    }

    static std::uint64_t meadowHashLod(
        const level_meadow::LodVertex* vertices,
        std::size_t count) noexcept
    {
        std::uint64_t state = 14695981039346656037ull;
        for (std::size_t i = 0; i < count; ++i)
        {
            const level_meadow::LodVertex& v = vertices[i];
            for (float f : v.p0)
                meadowFnvFloat(f, state);
            for (float f : v.p1)
                meadowFnvFloat(f, state);
            for (float f : v.n0)
                meadowFnvFloat(f, state);
            for (float f : v.n1)
                meadowFnvFloat(f, state);
            meadowFnvU32(v.sunAf, state);
            for (float f : v.t0)
                meadowFnvFloat(f, state);
            for (float f : v.t1)
                meadowFnvFloat(f, state);
            meadowFnvU32(v.rgbh0, state);
            meadowFnvU32(v.rgbh1, state);
        }
        return state;
    }

    static std::uint64_t meadowHashInstances(
        const level_meadow::Instance* instances,
        std::size_t count) noexcept
    {
        std::uint64_t state = 14695981039346656037ull;
        for (std::size_t i = 0; i < count; ++i)
        {
            for (float f : instances[i].data)
                meadowFnvFloat(f, state);
        }
        return state;
    }

    static void meadowPushU64(std::vector<std::uint32_t>& out,
        std::uint64_t value)
    {
        out.push_back(static_cast<std::uint32_t>(value & 0xFFFFFFFFull));
        out.push_back(static_cast<std::uint32_t>((value >> 32) & 0xFFFFFFFFull));
    }

    // N7 M4 meadow: the exact <view>.meadow words — 12 LE words per draw,
    // LOD groups then grass batches, matching the pass receipt layout.
    // Allocation failures propagate to the caller.
    static bool meadowExpect(const level_view::View& view,
        std::vector<std::uint32_t>& out)
    {
        out.clear();
        const std::size_t draws = view.meadow.lods.size() +
            view.meadow.batches.size();
        if (draws > static_cast<std::size_t>(level_meadow::kMaxLods) +
            static_cast<std::size_t>(level_meadow::kMaxBatches))
        {
            return false;
        }
        out.reserve(draws *
            static_cast<std::size_t>(MeadowPass::kReceiptWords));
        for (std::size_t i = 0; i < view.meadow.lods.size(); ++i)
        {
            const level_meadow::Lod& lod = view.meadow.lods[i];
            if (!lod.base || (lod.vertices.size() % 4u) != 0u)
                return false;
            const std::uint64_t quads =
                static_cast<std::uint64_t>(lod.vertices.size()) / 4u;
            if (quads < 1u || quads > level_meadow::kMaxLodQuads)
                return false;
            out.push_back(MeadowPass::kLodDrawId |
                static_cast<std::uint32_t>(i));
            out.push_back(
                (std::numeric_limits<std::uint32_t>::max)());
            out.push_back(static_cast<std::uint32_t>(lod.vertices.size()));
            out.push_back(static_cast<std::uint32_t>(quads * 6u));
            out.push_back(1u);
            out.push_back(0u);
            meadowPushU64(out, meadowHashLod(lod.vertices.data(),
                lod.vertices.size()));
            meadowPushU64(out, 0u);
            meadowPushU64(out, lod.base->hash);
        }
        for (std::size_t i = 0; i < view.meadow.batches.size(); ++i)
        {
            const level_meadow::Grass& batch = view.meadow.batches[i];
            if (!batch.mesh || !batch.base)
                return false;
            if (batch.instances.empty() || batch.instances.size() >
                level_meadow::kMaxBatchInstances)
            {
                return false;
            }
            out.push_back(MeadowPass::kGrassDrawId |
                static_cast<std::uint32_t>(i));
            out.push_back(batch.object);
            out.push_back(
                static_cast<std::uint32_t>(batch.mesh->vertices.size()));
            out.push_back(
                static_cast<std::uint32_t>(batch.mesh->indices.size()));
            out.push_back(
                static_cast<std::uint32_t>(batch.instances.size()));
            out.push_back(0u);
            meadowPushU64(out, meadowHashInstances(batch.instances.data(),
                batch.instances.size()));
            meadowPushU64(out, batch.mesh->hash);
            meadowPushU64(out, batch.base->hash);
        }
        return true;
    }

    // N7 M4 transparent: the exact <view>.trans words — phase 2 for every
    // sorted draw then phase 3 for every distort draw, each followed by
    // its 9 evidence words. Allocation failures propagate to the caller.
    static bool transparentExpect(const level_view::View& view,
        std::vector<std::uint32_t>& out)
    {
        out.clear();
        const std::size_t draws = view.transparent.priority.size() +
            view.transparent.sorted.size() + view.transparent.hud.size() +
            view.transparent.distort.size();
        if (draws > 2u * level_transparent::kMaxDraws)
            return false;
        out.reserve(draws * 10u);
        for (const level_transparent::Draw& draw : view.transparent.priority)
        {
            out.push_back(1u);
            if (!appendTransparentWords(out, draw))
                return false;
        }
        for (const level_transparent::Draw& draw : view.transparent.sorted)
        {
            out.push_back(2u);
            if (!appendTransparentWords(out, draw))
                return false;
        }
        for (const level_transparent::Draw& draw : view.transparent.hud)
        {
            out.push_back(4u);
            if (!appendTransparentWords(out, draw))
                return false;
        }
        for (const level_transparent::Draw& draw : view.transparent.distort)
        {
            out.push_back(3u);
            if (!appendTransparentWords(out, draw))
                return false;
        }
        return true;
    }

    static HRESULT writeTexture(HANDLE file, const BYTE* cpu,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, UINT width, UINT height)
    {
        return writeTextureBpp(file, cpu, footprint, width, height, 4);
    }

    static HRESULT writeTextureBpp(HANDLE file, const BYTE* cpu,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, UINT width, UINT height,
        UINT bytesPerPixel)
    {
        if (file == INVALID_HANDLE_VALUE || cpu == nullptr || width == 0 || height == 0)
            return E_INVALIDARG;
        const UINT64 tightRow = static_cast<UINT64>(width) * bytesPerPixel;
        const bool bgra = footprint.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
        if (footprint.RowPitch < tightRow || (bgra && bytesPerPixel != 4))
            return E_INVALIDARG;
        std::vector<BYTE> rgba;
        if (bgra)
        {
            try
            {
                rgba.resize(static_cast<std::size_t>(tightRow));
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }
        }
        for (UINT y = 0; y < height; ++y)
        {
            const BYTE* row = cpu + static_cast<std::size_t>(y) * footprint.RowPitch;
            if (bgra)
            {
                copySdrRowToRgba(rgba.data(), row, rgba.size(), footprint.Format);
                row = rgba.data();
            }
            HRESULT hr = writeBytes(file, row, static_cast<std::size_t>(tightRow));
            if (FAILED(hr))
                return hr;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size))
            return HRESULT_FROM_WIN32(GetLastError());
        return size.QuadPart == static_cast<LONGLONG>(tightRow * height) ? S_OK : E_FAIL;
    }

    static HRESULT writeBytes(HANDLE file, const void* data, std::size_t bytes)
    {
        const BYTE* cursor = static_cast<const BYTE*>(data);
        while (bytes != 0)
        {
            const DWORD chunk = bytes > UINT_MAX ? UINT_MAX : static_cast<DWORD>(bytes);
            DWORD written = 0;
            if (!WriteFile(file, cursor, chunk, &written, nullptr))
                return HRESULT_FROM_WIN32(GetLastError());
            if (written == 0 || written > chunk)
                return E_FAIL;
            cursor += written;
            bytes -= written;
        }
        return S_OK;
    }

    static HRESULT writeFileContents(HANDLE file, const void* data, std::size_t bytes)
    {
        HRESULT hr = writeBytes(file, data, bytes);
        if (FAILED(hr))
            return hr;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size))
            return HRESULT_FROM_WIN32(GetLastError());
        return size.QuadPart == static_cast<LONGLONG>(bytes) ? S_OK : E_FAIL;
    }

    static UINT64 drawDigest(const std::vector<level_view::Draw>& draws)
    {
        UINT64 hash = 14695981039346656037ull;
        constexpr UINT64 prime = 1099511628211ull;
        for (const level_view::Draw& draw : draws)
        {
            const std::uint32_t words[10] = {
                draw.ordinal, draw.visual, draw.material, draw.vb, draw.ib,
                draw.stride, draw.baseVertex, draw.vertexCount, draw.firstIndex,
                draw.indexCount,
            };
            for (std::uint32_t word : words)
            {
                for (unsigned byte = 0; byte < 4; ++byte)
                {
                    hash ^= static_cast<std::uint8_t>(word >> (byte * 8));
                    hash *= prime;
                }
            }
        }
        return hash;
    }

    void publishReceipt()
    {
        Slot& slot = slots_[recordingSlot_];
        const level_view::View* mainView = findView(false);
        r5::LevelLivePresent result{};
        if (mainView)
        {
            result.deviceFrame = mainView->frame;
            result.playFrame = mainView->play;
            result.mainDraws = static_cast<std::uint32_t>(slot.targets[0].issued.size());
            result.mainDigest = drawDigest(slot.targets[0].issued);
        }
        if (mainView)
        {
            // Log the scale actually applied to this present, with its
            // source fold; unity with source 0 when no generation-safe
            // fold exists (never a stale-generation scale).
            result.exposureValid = true;
            if (appliedExposure(*mainView, result.exposureScale,
                    result.exposureFrame, result.exposureGeneration,
                    result.exposureMeasured, result.exposureAdapted))
            {
            }
            else
            {
                result.exposureFrame = 0;
                result.exposureGeneration = mainView->frameRecord.exposureGeneration;
                result.exposureMeasured = 0.f;
                result.exposureAdapted = 0.f;
                result.exposureScale = 1.f;
            }
        }
        if (findView(true))
        {
            result.hasPip = true;
            result.pipDraws = static_cast<std::uint32_t>(slot.targets[1].issued.size());
            result.pipDigest = drawDigest(slot.targets[1].issued);
        }
        latest_ = result;
        latestValid_ = mainView != nullptr;
    }

    static D3D12_RESOURCE_DESC textureDesc(
        UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = flags;
        return desc;
    }

    static HRESULT createTexture(ID3D12Device* device,
        const D3D12_HEAP_PROPERTIES& heap, const D3D12_RESOURCE_DESC& desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE* clear,
        ID3D12Resource** out)
    {
        return device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, state, clear, IID_PPV_ARGS(out));
    }

    static HRESULT createBuffer(ID3D12Device* device, UINT64 bytes,
        D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state,
        ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = heapType;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(out));
    }

    static HRESULT footprint(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc,
        D3D12_SUBRESOURCE_FOOTPRINT& out, UINT& rows, UINT64& bytes)
    {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
        device->GetCopyableFootprints(
            &desc, 0, 1, 0, &placed, &rows, nullptr, &bytes);
        if (rows == 0 || bytes == 0 ||
            placed.Footprint.Width != desc.Width ||
            placed.Footprint.Height != desc.Height ||
            placed.Footprint.Depth != 1)
        {
            return R5_UNEXPECTED;
        }
        out = placed.Footprint;
        return S_OK;
    }

    static UINT64 align(UINT64 value, UINT64 alignment)
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    static D3D12_CPU_DESCRIPTOR_HANDLE offset(
        D3D12_CPU_DESCRIPTOR_HANDLE base, UINT stride, std::size_t index)
    {
        base.ptr += static_cast<SIZE_T>(stride * index);
        return base;
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    static void copyTexture(ID3D12GraphicsCommandList* list,
        ID3D12Resource* destination, ID3D12Resource* source)
    {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = destination;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = source;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    static void copyToReadback(ID3D12GraphicsCommandList* list, ID3D12Resource* readback,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, ID3D12Resource* source)
    {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = source;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    void resetReadback(Readback& readback)
    {
        if (readback.cpu && readback.resource)
        {
            const D3D12_RANGE empty{ 0, 0 };
            readback.resource->Unmap(0, &empty);
        }
        readback = Readback{};
    }

    void resetTarget(Target& target)
    {
        target.thermal = {};
        resetReadback(target.idReadback);
        resetReadback(target.colorReadback);
        resetReadback(target.depthReadback);
        resetReadback(target.postReadback);
        resetReadback(target.prePpReadback);
        for (auto& readback : target.gradeLensReadbacks)
            resetReadback(readback);
        for (auto& readback : target.postBlurReadbacks)
            resetReadback(readback);
        resetReadback(target.postBloomReadback);
        resetReadback(target.postBloomBlur2Readback);
        target.postBloomSkip = "not_recorded";
        target.postBloomResponse = {};
        for (auto& readback : target.postBloomDownsampleReadbacks)
            resetReadback(readback);
        target.postBloomDownsampleSkip = "not_recorded";
        for (auto& readback : target.postBloomUpsampleReadbacks)
            resetReadback(readback);
        target.postBloomUpsampleSkip = "not_recorded";
        resetReadback(target.postBloomCombineReadback);
        target.postBloomCombineSkip = "not_recorded";
        for (auto& readback : target.postDofReadbacks)
            resetReadback(readback);
        resetReadback(target.postDofFixtureReadback);
        resetReadback(target.postShaftsReadback);
        for (auto& readback : target.postShaftsBlurReadbacks)
            resetReadback(readback);
        target.postShaftsSkip = "not_recorded";
        for (auto& readback : target.postShaftsFinalReadbacks)
            resetReadback(readback);
        target.postShaftsFinalSkip = "not_recorded";
        resetReadback(target.velocityReadback);
        resetReadback(target.scopeReadback);
        resetReadback(target.uiPresentReadback);
        target.light.reset();
        target.fxCapture.reset();
        target.particleTarget.reset();
        target.particlePositionSrv = {};
        target.distortionTarget.reset();
        target.wallmarkTarget.reset();
        target.forwardTarget.reset();
        target.emissiveTarget.reset();
        target.transparentTarget.reset();
        target.meadowTarget.reset();
        // N7 local (L): the per-view capture alongside the target; the
        // shared depth array itself is released separately at idle.
        target.localCapture.reset();
        target.cones.reset();
        // N7 M2 sun shadows (L): idle-owned triple alongside the target.
        target.shadowTargets.reset();
        target = Target{};
    }

    void resetOutputReadback(Slot& slot)
    {
        if (slot.outputCpu && slot.outputReadback)
        {
            const D3D12_RANGE empty{ 0, 0 };
            slot.outputReadback->Unmap(0, &empty);
        }
        slot.outputCpu = nullptr;
        slot.outputReadback.Reset();
    }

    static float halfToFloat(std::uint16_t h)
    {
        const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
        const std::uint32_t exp = (h >> 10) & 0x1fu;
        const std::uint32_t man = h & 0x3ffu;
        std::uint32_t bits = sign;
        if (exp == 0x1fu)
            bits |= 0x7f800000u | (man << 13);
        else if (exp == 0)
            bits |= man ? 0x33800000u : 0u; // subnormal/zero approximation is ample for luminance
        else
            bits |= ((exp + 112u) << 23) | (man << 13);
        float out;
        std::memcpy(&out, &bits, sizeof out);
        return out;
    }

    // N8 M1 1B: history release happens only at idle drain/reset, where
    // no fence can still reference the contents. Both views are
    // invalidated so the next bind starts from a clean generation.
    void resetHistory()
    {
        for (uint32_t v = 0; v < level_targets::kViews; ++v)
        {
            historyPool_.invalidate(static_cast<level_frame::ViewId>(v));
            for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i)
                history_[v][i] = HistoryTarget{};
        }
#if defined(OGSR_PRIVATE_FAULT)
        resetReadback(poisonedHistory_);
#endif
        historyRtvHeap_.Reset();
        historySrvHeap_.Reset();
        historyRtvStride_ = 0;
        historySrvStride_ = 0;
    }

    void resetTargets()
    {
        scopeDepth_.reset();
        thermalGlass_.reset();
        thermalRestore_.reset();
        thermalResolve_ = {};
        previousDisplayBlur_.Reset();
        postBlur_.reset();
        postBloom_.reset();
        postDof_.reset();
        postShafts_.reset();
        manowar_.reset();
        sunVolume_.reset();
        for (Slot& slot : slots_)
        {
            resetTarget(slot.targets[0]);
            resetTarget(slot.targets[1]);
            resetOutputReadback(slot);
            slot.rtvHeap.Reset();
            slot.dsvHeap.Reset();
            slot.rtvStride = 0;
            slot.dsvStride = 0;
        }
        // N7 local (L): the one shared depth array, idle-owned like the
        // per-target captures above.
        local_.reset();
        largeLocal_.reset();
    }

    HRESULT poison(HRESULT hr)
    {
        if (FAILED(hr) && SUCCEEDED(brokenHr_))
            brokenHr_ = hr;
        return hr;
    }

    // N8 M1 GA crash diagnostic: name the first enqueue guard that
    // rejected a view (with the draw ordinal where one applies), so a
    // backend_rejected_* log line identifies the exact check instead
    // of only the downstream Present failure.
    HRESULT reject(const char* guard, int ordinal = -1)
    {
        rejectGuard_ = guard;
        rejectOrdinal_ = ordinal;
        return poison(E_INVALIDARG);
    }

    Slot slots_[kNativeFrameSlots];
    // Only the main view folds exposure. PiP keeps its unity scale.
    level_exposure::RetiredHistory exposureHistory_;
    float exposureScale_[level_targets::kViews] = { 1.f, 1.f };
    // N8 M1 fix F2: per-frame-slot 64x64 reduction ring. Each deferred
    // main frame reduces its Scene plane into the recording slot's
    // scratch and readback; entries fold in frame order once their
    // fence retires, independent of sampled dumps.
    struct ExposureSlot
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> scratch;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        D3D12_SUBRESOURCE_FOOTPRINT footprint{};
        std::uint32_t frame = 0;
        std::uint32_t generation = 0;
        UINT64 fence = 0;
        bool valid = false;
        bool folded = true;
        level_exposure::LiveInputs inputs{};
    };
    ExposureSlot exposureSlots_[kNativeFrameSlots];
    struct ExposureFold
    {
        std::uint32_t frame = 0;
        std::uint32_t generation = 0;
        float measured = 0.f;
        float adapted = 0.f;
        float scale = 1.f;
        bool valid = false;
        level_exposure::FoldTiming timing{};
    };
    ExposureFold lastExposureFold_;
    std::string exposureFoldTrace_; // -r5_exposure_trace only
    std::vector<ExposureFold> recentExposureFolds_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> exposureRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> exposurePso_;
    Microsoft::WRL::ComPtr<ID3DBlob> exposureVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> exposurePs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> exposureSrvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> exposureRtvHeap_;
    UINT exposureSrvStride_ = 0;
    UINT exposureRtvStride_ = 0;
    // N8 M1 1B: history targets, heaps and the portable ownership pool.
    HistoryTarget history_[level_targets::kViews][level_targets::kSlotsPerView];
    level_targets::Pool historyPool_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> historyRtvHeap_;
#if defined(OGSR_PRIVATE_FAULT)
    Readback poisonedHistory_;
    std::wstring poisonedHistoryPath_;
#endif
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> historySrvHeap_;
    UINT historyRtvStride_ = 0;
    UINT historySrvStride_ = 0;
    // N8 M1 1E: temporal resolve pipeline, root signature and SRV heap.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> temporalRoot_;
    bool temporalDisplay_ = false; // strict native: R4-place resolve (lead item 74 C)
    Microsoft::WRL::ComPtr<ID3D12PipelineState> temporalPsoResolve_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> temporalPsoCopy_;
    Microsoft::WRL::ComPtr<ID3DBlob> temporalVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> temporalPs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> temporalSrvHeap_;
    UINT temporalSrvStride_ = 0;
    // N8 M1 1F: PiP scope resolve pipeline, root signature and heaps.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> pipRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipPso_;
    Microsoft::WRL::ComPtr<ID3DBlob> pipVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> pipPs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pipSrvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pipRtvHeap_;
    UINT pipSrvStride_ = 0;
    UINT pipRtvStride_ = 0;
    // N8 M1 1G: lens composite pipeline, root signature and heaps.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> lensRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> lensPso_;
    Microsoft::WRL::ComPtr<ID3DBlob> lensVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> lensPs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> lensSrvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> lensRtvHeap_;
    UINT lensSrvStride_ = 0;
    UINT lensRtvStride_ = 0;
    // Batch 3: true DX12 generic 3DSS reticle + glass composition pass.
    r5_reticle::ReticlePass<kNativeFrameSlots> reticle_;
    ScopeDepthPass scopeDepth_;
    ScopeDepthPass thermalGlass_{ScopeDepthPass::Mode::ThermalPrime};
    ScopeDepthPass thermalRestore_{ScopeDepthPass::Mode::ThermalRestore};
    ThermalResolve thermalResolve_;
    Microsoft::WRL::ComPtr<ID3D12Resource> previousDisplayBlur_;
    BlurPass postBlur_;
    BloomPass postBloom_;
    DofPass postDof_;
    ShaftsPass postShafts_;
    PostManowarPass<kNativeFrameSlots> manowar_;
    SunVolumePass sunVolume_;
    PostPpPass<kNativeFrameSlots> postPp_;
    FlarePass flare_;
    FlarePass sunDisc_{FlareMode::SunAdditive};
    FlarePass moonDisc_{FlareMode::SunOpaque};
    WorldUiPass worldUiPass_;
    WorldUiPass worldUiPreLensPass_; // FP16 scene target, its own PSO format
    std::optional<level_world_ui::Stream> worldUi_;
    DynamicWallmarkPass dynamicWallmarkPass_;
    std::array<std::optional<level_dynamic_wallmark::Stream>, 2> dynamicWallmarks_; // main, PiP
    std::map<const level_post_pp::NoiseImage*, Target::PostPpNoise> dynamicImages_;
    std::size_t lastBlurSlot_ = SIZE_MAX; // newest blur_4, for the rain streaks
    const char* failedCall_ = "";
    bool exposureApplied_ = false;
    bool resetPending_ = false;
    std::uint32_t firstFrameAfterReset_ = 0;
    // N8 M1 1H: post chain pipeline, heaps, config and executed log.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> postRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> postPsoFp16_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> postPsoCopy_;
    Microsoft::WRL::ComPtr<ID3DBlob> postVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> postPs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> postSrvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> postRtvHeap_;
    UINT postSrvStride_ = 0;
    UINT postRtvStride_ = 0;
    level_post::Chain postChain_;
    std::string postLog_;
    // N8 M1 1I: grade-present pipeline and heaps; device remembered
    // from record() because copyToOutput receives no device.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> gradeRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradePso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeShaftsPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeFp16Pso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeFlarePso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeFlareFp16Pso_;
    DXGI_FORMAT outputFormat_ = DXGI_FORMAT_UNKNOWN;
    Microsoft::WRL::ComPtr<ID3DBlob> gradeVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> gradePs_;
    Microsoft::WRL::ComPtr<ID3DBlob> gradeFlarePs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeShaftsFp16Pso_;
    Microsoft::WRL::ComPtr<ID3DBlob> gradeShaftsPs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeFlareShaftsPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeFlareShaftsFp16Pso_;
    Microsoft::WRL::ComPtr<ID3DBlob> gradeFlareShaftsPs_;
    std::uint64_t lensExposureMismatches_ = 0;
    Microsoft::WRL::ComPtr<ID3DBlob> gradeCasPs_[8];             // flare + 2 shafts + 4 housing
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeCasPso_[16]; // + 8 toPrePp
    Microsoft::WRL::ComPtr<ID3DBlob> gradeManowarPs_[8];             // flare + 2 housing + 4 cas
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeManowarPso_[16]; // + 8 toPrePp
    Microsoft::WRL::ComPtr<ID3DBlob> gradeHousingPs_[2][2];      // [flare][shafts]
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gradeHousingPso_[2][2][2]; // [flare][shafts][toPrePp]
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> gradeSrvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> gradeRtvHeap_;
    UINT gradeSrvStride_ = 0;
    UINT gradeRtvStride_ = 0;
    ID3D12Device* device_ = nullptr;
    // N8 M1 1C follow-up: velocity generation pipeline and heap.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> velocityRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> velocityPso_;
    Microsoft::WRL::ComPtr<ID3DBlob> velocityVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> velocityPs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> velocitySrvHeap_;
    UINT velocitySrvStride_ = 0;
    std::vector<level_view::View> pending_;
    std::vector<level_view::View> active_;
    std::unique_ptr<PipelineCache> cache_;
    bool preparing_ = false; // set only by preparePipelines
    bool samplerCheck_ = true;
    float builtMipBias_ = 0.f;
    uint32_t builtAnisotropy_ = 0;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    LevelSurface surface_;
    RigidPass rigid_;
    SkinPass skin_;
    // N7 M1 deferred (G): independent G-buffer instances plus the shared
    // lighting pass. Never mixed with the boot or diagnostic PSOs above.
    LevelSurface gbufferSurface_;
    RigidPass gbufferRigid_;
    SkinPass gbufferSkin_;
    DeferredPass deferred_;
    WallmarkPass wallmark_;
    ParticlePass particles_;
    DistortionPass distortion_;
    ForwardPass forward_;
    EmissivePass emissive_;
    WaterPipeline water_;
    // N7 M2 sun shadows (L): one shared depth pass for all views.
    ShadowPass shadow_;
    // N7 local (L): one shared depth array for all views and slots (one
    // direct queue). Pinned device until idle drain/reset; never
    // released on failure.
    // Presets can change while older slots still reference the shared DSVs.
    // Allocate each size lazily and retain it until the existing idle drain.
    LocalTargets& localTargets(const level_local::Stream& stream) noexcept
    {
        return stream.sizes.array == level_local::kPreviewMaxEdge ? largeLocal_ : local_;
    }
    LocalTargets local_, largeLocal_;
    // N7 M1 deferred animated models (L): one resident cache for the
    // whole frame, staged once per display frame per slot above. Pinned
    // device/generation until idle drain/reset; never released on failure.
    ModelCache models_;
    // N7 M4 transparent: one shared pass plus one resident cache for the
    // whole frame. The cache is begun once per display frame per slot
    // above (pinned device/generation until idle drain/reset, never
    // released on failure); the pass prepares one per-view target.
    TransparentPass transparentPass_;
    TransparentCache transparent_;
    // N7 M4 meadow: one shared grass pass for the whole frame. The cache
    // is the pass itself (immutable VB/IB plus the baked quad IB, pinned
    // device/generation until idle drain/reset, never released on
    // failure); each active view records into its own per-view target.
    MeadowPass meadow_;
    WindMotion windMotion_;
    ID3D12PipelineState* pso_ = nullptr;
    unsigned recordingSlot_ = kNativeFrameSlots;
    bool recording_ = false;
    HRESULT brokenHr_ = S_OK;
    const char* rejectGuard_ = "";
    int rejectOrdinal_ = -1;
    r5::LevelLivePresent latest_{};
    bool latestValid_ = false;
};

} // namespace r5::native

#pragma once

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

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../Include/level_atmosphere.h"
#include "../../Include/level_emissive.h"
#include "../../Include/level_equipment.h"
#include "../../Include/level_foliage.h"
#include "../../Include/level_lighting.h"
#include "../../Include/level_model_surface.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_transparent.h"
#include "../../Include/level_view.h"
// N6 M3 hands (A): B-owned level_hands.h, landed with the View.hands
// fields per the frozen n6-m3.txt interface.
#include "../../Include/level_hands.h"
#include "level_diagnostic_shader.h"
#include "r5_level_draw.h"
#include "r5_native_arena.h"
#include "r5_native_deferred.h"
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
    static constexpr std::size_t kMaxDrawsPerView = 4096;

    LevelLive() = default;
    LevelLive(const LevelLive&) = delete;
    LevelLive& operator=(const LevelLive&) = delete;

    HRESULT enqueue(const level_view::View& view)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || pending_.size() >= kMaxViewsPerFrame)
            return poison(E_UNEXPECTED);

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
            return poison(hr);
        if (!level_rigid::validate(view.rigid))
            return poison(E_INVALIDARG);
        if (!level_skin::validate(view.skin))
            return poison(E_INVALIDARG);
        // N6 M3: full hands check (reuses level_skin validation plus the
        // arm-slot, generation and projection rules). Rejects armed PiP;
        // PiP views stay hands-inactive.
        if (!level_hands::validate(view))
            return poison(E_INVALIDARG);
        if (!equipmentGate(view))
        {
            return poison(E_INVALIDARG);
        }
        if (!level_lighting::validate(view.lighting))
            return poison(E_INVALIDARG);
        if (!receiverGate(view))
            return poison(E_INVALIDARG);
        if (!level_wallmark::validate(view.wallmarks,
                level_catalog::instance(), level_texture::instance()) ||
            !wallmarkGate(view))
        {
            return poison(E_INVALIDARG);
        }
        if (!particleGate(view))
            return poison(E_INVALIDARG);
        if (!forwardGate(view))
            return poison(E_INVALIDARG);
        if (!emissiveGate(view))
            return poison(E_INVALIDARG);
        if (!transparentGate(view))
            return poison(E_INVALIDARG);
        if (!meadowGate(view))
            return poison(E_INVALIDARG);
        if (!localGate(view))
            return poison(E_INVALIDARG);
        // N7 M1 deferred direct BRDF (A): every view carries a Direct
        // packet validated even when inactive, and the deferred flag must
        // agree with the packet's active flag. Legacy views keep an
        // inactive zero packet.
        if (!level_lighting::validateDirect(view.direct))
            return poison(E_INVALIDARG);
        if (view.deferred != view.direct.active)
            return poison(E_INVALIDARG);
        // N7 M1 deferred (G): lit views with a valid active lighting
        // stream; rigid and skin active on both views; hands active
        // exactly on the main view; and one shared generation across
        // lighting, rigid and skin (level_hands validation already ties
        // active hands to the skin generation). Unarmed views keep the
        // old path.
        if (view.deferred)
        {
            if (!view.lit || !view.lighting.active)
                return poison(E_INVALIDARG);
            if (view.lighting.generation != view.rigid.generation ||
                view.lighting.generation != view.skin.generation)
                return poison(E_INVALIDARG);
            if (!view.rigid.active || !view.skin.active)
                return poison(E_INVALIDARG);
            if (view.hands.active == view.pip)
                return poison(E_INVALIDARG);
            // Sourced G-buffer material: exactly one float per static/tree
            // draw indexed by draw.ordinal, each finite in [0, 4/3].
            if (view.staticMaterial.size() != view.draws.size())
                return poison(E_INVALIDARG);
            for (float materialValue : view.staticMaterial)
            {
                if (!std::isfinite(materialValue) || materialValue < 0.0f ||
                    materialValue > 4.0f / 3.0f)
                {
                    return poison(E_INVALIDARG);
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
                return poison(E_INVALIDARG);
            {
                const std::size_t glossImageCount =
                    level_texture::instance().names.size();
                for (const auto& gloss : view.staticGloss)
                {
                    if (!level_gloss::validateParallax(gloss, glossImageCount))
                        return poison(E_INVALIDARG);
                }
            }
            // N7 M1 native weather (L): the packet rides only on deferred
            // views and shares the lighting generation when active.
            // Sampled views rehash image bytes.
            if (view.weather.active != view.deferred)
                return poison(E_INVALIDARG);
            if (view.weather.active &&
                view.weather.generation != view.lighting.generation)
                return poison(E_INVALIDARG);
            if (!level_weather::validate(view.weather, !view.directory.empty()))
                return poison(E_INVALIDARG);
            // N7 M1 deferred animated models (L): exactly one binding per
            // animated draw, validated against the real row count without
            // rehash (hands bindings require hands=true, the rest false).
            if (view.modelSurface.rigid.size() != view.rigid.draws.size() ||
                view.modelSurface.skin.size() != view.skin.draws.size() ||
                view.modelSurface.hands.size() != view.hands.draws.size())
            {
                return poison(E_INVALIDARG);
            }
            for (std::size_t i = 0; i < view.modelSurface.rigid.size(); ++i)
            {
                if (!level_model_surface::validateBinding(
                        view.modelSurface.rigid[i], false,
                        view.rigid.draws[i].vb.size(), false))
                {
                    return poison(E_INVALIDARG);
                }
            }
            for (std::size_t i = 0; i < view.modelSurface.skin.size(); ++i)
            {
                if (view.skin.draws[i].geometry == nullptr ||
                    !level_model_surface::validateBinding(
                        view.modelSurface.skin[i], false,
                        view.skin.draws[i].geometry->vb.size(), false))
                {
                    return poison(E_INVALIDARG);
                }
            }
            for (std::size_t i = 0; i < view.modelSurface.hands.size(); ++i)
            {
                if (view.hands.draws[i].geometry == nullptr ||
                    !level_model_surface::validateBinding(
                        view.modelSurface.hands[i], true,
                        view.hands.draws[i].geometry->vb.size(), false))
                {
                    return poison(E_INVALIDARG);
                }
            }
        }
        else if (!view.staticMaterial.empty() || !view.staticGloss.empty() ||
            !view.modelSurface.rigid.empty() || !view.modelSurface.skin.empty() ||
            !view.modelSurface.hands.empty())
        {
            // Non-deferred views carry no animated surface bindings.
            return poison(E_INVALIDARG);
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
            if (!level_shadow::validatePublished(view.shadows,
                    level_catalog::instance(), imageCount))
            {
                return poison(E_INVALIDARG);
            }
            if (view.shadows.active && !shadowGate(view))
                return poison(E_INVALIDARG);
        }
        if (!pending_.empty())
        {
            const level_view::View& first = pending_.front();
            if (first.frame != view.frame || first.play != view.play ||
                first.pip == view.pip || !first.pip || view.pip ||
                first.deferred != view.deferred)
            {
                return poison(E_INVALIDARG);
            }
            // N7 M1 deferred animated models (L): one staging begin per
            // display frame, so PiP and main share the lighting generation.
            if (first.deferred &&
                first.lighting.generation != view.lighting.generation)
            {
                return poison(E_INVALIDARG);
            }
            // N7 M2 sun shadows (L): PiP and main never mix active flags
            // or generations inside one frame.
            if (first.shadows.active != view.shadows.active)
                return poison(E_INVALIDARG);
            if (first.shadows.active && view.shadows.active &&
                first.shadows.generation != view.shadows.generation)
            {
                return poison(E_INVALIDARG);
            }
            // N7 M4 wallmarks (A): the producer may enable the stream only
            // for a complete main/PiP pair and both views use one generation.
            if (first.wallmarks.active != view.wallmarks.active)
                return poison(E_INVALIDARG);
            if (view.wallmarks.active &&
                first.wallmarks.generation != view.wallmarks.generation)
            {
                return poison(E_INVALIDARG);
            }
            // N7 M4 meadow (L): the producer enables the stream only for
            // a complete main/PiP pair and both views use one generation.
            // Disabled views carry no further constraint.
            if (first.meadow.active != view.meadow.active)
                return poison(E_INVALIDARG);
            if (view.meadow.active &&
                first.meadow.generation != view.meadow.generation)
            {
                return poison(E_INVALIDARG);
            }
            // N7 local (L): the producer enables the stream only for a
            // complete main/PiP pair and both views use one generation.
            if (first.local.active != view.local.active)
                return poison(E_INVALIDARG);
            if (view.local.active &&
                first.local.generation != view.local.generation)
            {
                return poison(E_INVALIDARG);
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

    bool hasMain() const
    {
        return SUCCEEDED(brokenHr_) && !recording_ &&
            pending_.size() != 0 && !pending_.back().pip;
    }

    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, unsigned slot)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (recording_ || !hasMain() || slot >= kNativeFrameSlots ||
            device == nullptr || list == nullptr || arena == nullptr)
        {
            return poison(E_UNEXPECTED);
        }
        if (pending_.size() > kMaxViewsPerFrame)
            return poison(E_UNEXPECTED);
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
            return poison(E_UNEXPECTED);

        const level_view::View* mainView = findView(false);
        if (mainView == nullptr)
            return poison(E_UNEXPECTED);
        Slot& slot = slots_[recordingSlot_];
        Target& main = slot.targets[0];
        const D3D12_RESOURCE_DESC desc = output->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            desc.Width != mainView->width || desc.Height != mainView->height ||
            desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
            desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
            desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0)
        {
            return poison(E_INVALIDARG);
        }

        D3D12_RESOURCE_BARRIER enterCopyDest = transition(output,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &enterCopyDest);
        copyTexture(list, output, main.color.Get());
        if (!mainView->directory.empty())
        {
            if (!slot.outputReadback || main.outputBytes == 0)
                return poison(E_UNEXPECTED);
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
                return poison(E_UNEXPECTED);
            if (!pipView->directory.empty())
                hr = copyAttachments(list, slot.targets[1]);
        }
        if (FAILED(hr))
            return poison(hr);
        restoreAttachments(list);
        return S_OK;
    }

    HRESULT commit()
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!recording_ || recordingSlot_ >= kNativeFrameSlots)
            return poison(E_UNEXPECTED);
        recording_ = false;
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
            return poison(E_UNEXPECTED);
        if (!needsSampleWait())
            return poison(E_UNEXPECTED);
        const HRESULT hr = writeOutputs();
        if (FAILED(hr))
            return poison(hr);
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
            return poison(E_UNEXPECTED);
        publishReceipt();
        active_.clear();
        recordingSlot_ = kNativeFrameSlots;
        return S_OK;
    }

    void abandon()
    {
        pending_.clear();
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
            return poison(E_UNEXPECTED);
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
        water_.reset();
        resetTargets();
        return S_OK;
    }

    void reset()
    {
        resetTargets();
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
            return E_UNEXPECTED;
        if (!pending_.empty() && !hasMain())
            return E_UNEXPECTED;
        return S_OK;
    }

    HRESULT failure() const { return brokenHr_; }

    // Telemetry accessor for r5_level_upload.h: individual ID/color/depth
    // attachments plus every readback resource across all frame slots.
    // Descriptor heaps are deliberately not counted.
    UINT64 targetCount() const
    {
        UINT64 count = 0;
        for (const Slot& slot : slots_)
        {
            for (const Target& target : slot.targets)
            {
                if (target.id)
                    ++count;
                if (target.color)
                    ++count;
                if (target.depth)
                    ++count;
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
        }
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
        Microsoft::WRL::ComPtr<ID3D12Resource> id;
        Microsoft::WRL::ComPtr<ID3D12Resource> color;
        Microsoft::WRL::ComPtr<ID3D12Resource> depth;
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
        // N7 local (L): one sampled capture plus one issued receipt per
        // volume, per retired slot/view. The depth array itself is the
        // one shared LocalTargets below. Invalidated when inactive,
        // recorded during the deferred record when active, reused only
        // after fence retirement; never released on cancel.
        LocalTargets::Capture localCapture;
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
        if (view.width == 0 || view.height == 0 ||
            view.width > kMaxViewDimension || view.height > kMaxViewDimension ||
            view.draws.size() > kMaxDrawsPerView)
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
    // active caster set needs deferred lit playback with an active sun, a
    // real play id, and the shadow generation tracking the lighting
    // generation; disabled streams skip the gate and record nothing.
    static bool shadowGate(const level_view::View& view) noexcept
    {
        return view.deferred && view.lighting.active && view.lighting.sunActive == 1u &&
            view.play != UINT32_MAX && view.shadows.generation == view.lighting.generation;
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
        if (!level_equipment::validate(view) ||
            view.equipment.active !=
                (view.wallmarks.active && !view.pip))
        {
            return false;
        }
        for (const level_model_surface::Binding& binding :
            view.equipmentBindings)
        {
            if (binding.mode != level_model_surface::Mode::Hud)
                return false;
        }
        return true;
    }

    HRESULT recordFrame(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, unsigned slotIndex)
    {
        const bool surface = level_surface::instance().ready;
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
            hr = gbufferSurface_.prepare(device, list, true);
            if (FAILED(hr))
                return hr;
        }
        else if (surface)
        {
            hr = surface_.prepare(device, list);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            hr = ensurePipeline(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().wallmarks.active)
        {
            hr = wallmark_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().particles.active)
        {
            hr = particles_.prepare(device);
            if (FAILED(hr))
                return hr;
            hr = distortion_.prepare(device);
            if (FAILED(hr))
                return hr;
        }
        if (active_.front().forward.active)
        {
            hr = forward_.prepare(device);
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
            hr = water_.prepare(device);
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
            hr = models_.begin(device, active_.front().lighting.generation,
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
                hr = transparent_.begin(device,
                    active_.front().transparent.generation,
                    slot.transparentUpload);
                if (FAILED(hr))
                    return hr;
            }
        }
        hr = ensureTargets(device, slotIndex);
        if (FAILED(hr))
            return hr;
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
            hr = recordView(device, list, arena, view, slot, targetIndex, surface);
            if (FAILED(hr))
                return hr;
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
        HRESULT hr = D3DCompile(level_diag::source, sizeof(level_diag::source) - 1,
            "level_diagnostic_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_diag::source, sizeof(level_diag::source) - 1,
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
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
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
        desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
    }

    HRESULT ensureTargets(ID3D12Device* device, unsigned slotIndex)
    {
        Slot& slot = slots_[slotIndex];
        if (!slot.rtvHeap)
        {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            heap.NumDescriptors = 4;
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
                return E_UNEXPECTED;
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
                if (view.local.active && !view.local.volumes.empty())
                {
                    if (sampled && view.local.sizes != level_local::Sizes{})
                        return E_INVALIDARG;
                    const HRESULT localHr = localTargets(view.local).ensure(device, view.local.sizes.array);
                    if (FAILED(localHr))
                        return localHr;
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
                slot.rtvStride, index * 2);
            D3D12_RENDER_TARGET_VIEW_DESC idView{};
            idView.Format = DXGI_FORMAT_R32_UINT;
            idView.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(target.id.Get(), &idView, rtv);
            D3D12_RENDER_TARGET_VIEW_DESC colorView{};
            colorView.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            colorView.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(target.color.Get(), &colorView,
                offset(rtv, slot.rtvStride, 1));
            D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
                slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
                slot.dsvStride, index);
            D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
            depthView.Format = DXGI_FORMAT_D32_FLOAT;
            depthView.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            device->CreateDepthStencilView(target.depth.Get(), &depthView, dsv);
            any = true;
        }
        return any ? S_OK : E_UNEXPECTED;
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
            DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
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
        target.width = view.width;
        target.height = view.height;
        target.depthTypeless = view.deferred;

        UINT rows = 0;
        UINT64 bytes = 0;
        hr = footprint(device, idDesc, target.idFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        target.outputFootprint = {};
        hr = footprint(device, colorDesc, target.colorFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        target.outputFootprint = target.colorFootprint;
        target.outputBytes = bytes;
        hr = footprint(device, depthDesc, target.depthFootprint, rows, bytes);
        if (FAILED(hr) || rows != view.height)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        return S_OK;
    }

    HRESULT ensureReadbacks(ID3D12Device* device, Target& target)
    {
        HRESULT hr = ensureReadback(device, target.idFootprint,
            target.idReadback);
        if (FAILED(hr))
            return hr;
        hr = ensureReadback(device, target.colorFootprint, target.colorReadback);
        if (FAILED(hr))
            return hr;
        return ensureReadback(device, target.depthFootprint, target.depthReadback);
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
            slot.rtvStride, targetIndex * 2);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.dsvStride, targetIndex);
        constexpr float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        list->ClearRenderTargetView(rtv, zero, 0, nullptr);
        list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 1), zero, 0, nullptr);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(view.width);
        viewport.Height = static_cast<float>(view.height);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(view.width);
        scissor.bottom = static_cast<LONG>(view.height);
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
                    return E_UNEXPECTED;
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
            return E_UNEXPECTED;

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

        std::vector<D3D12_RESOURCE_BARRIER> barriers;
        try
        {
            barriers.push_back(transition(target.id.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE));
            barriers.push_back(transition(target.color.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE));
            barriers.push_back(transition(target.depth.Get(),
                D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE));
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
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
            return E_UNEXPECTED;
        }
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
            slot.rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.rtvStride, targetIndex * 2);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            slot.dsvHeap->GetCPUDescriptorHandleForHeapStart(),
            slot.dsvStride, targetIndex);
        constexpr float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        list->ClearRenderTargetView(rtv, zero, 0, nullptr);
        list->ClearRenderTargetView(offset(rtv, slot.rtvStride, 1), zero, 0, nullptr);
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
            const HRESULT weatherHr = target.weatherPass->record(device, list,
                view.weather, view.width, view.height,
                light.texture(LightTargets::Plane::Accum), accumRtv, sceneRtv,
                sampled, target.weatherUpload);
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
                    return E_UNEXPECTED;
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

            hr = gbufferSurface_.bind(list, arena, view, draw, tree);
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
            return E_UNEXPECTED;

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
            &models_, &view.modelSurface.rigid);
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
            const HRESULT handsHr = gbufferSkin_.recordHands(device, list, arena,
                view.handsProjection, view.hands, target.issuedHands,
                target.handsGeneration, handsDrew, view.lighting.view,
                &models_, &view.modelSurface.hands);
            if (FAILED(handsHr))
            {
                list->RSSetViewports(1, &viewport);
                return handsHr;
            }
            bool equipmentDrew = false;
            HRESULT equipmentHr = S_OK;
            if (view.equipment.active)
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

        // N7 M4 native wallmarks (A): after all opaque camera geometry and
        // the restored hands viewport, before sun-shader work and lighting.
        // The pass reads the existing R32 ID as PS SRV, writes only Albedo
        // RGB with source-alpha blending, and restores the G-buffer binding.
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
        if (view.local.active && !view.local.volumes.empty())
        {
            if (view.local.volumes.size() > level_local::kMaxVolumes)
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
            const bool localSampled = !view.directory.empty();
            for (std::size_t volume = 0;
                volume < view.local.volumes.size(); ++volume)
            {
                const level_local::Volume& entry =
                    view.local.volumes[volume];
                if (entry.ordinal != static_cast<std::uint32_t>(volume))
                    return E_INVALIDARG;
                if (!level_shadow::validateDraws(entry.graph,
                        level_catalog::instance(), localImages, false))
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
                    entry.edge, maps.dsv(static_cast<UINT>(volume)),
                    localSampled, receipts.statics, arena, receipts.trees,
                    models_, receipts.models);
                if (FAILED(localHr))
                    return localHr;
            }
            const HRESULT localRestoreHr =
                gbufferSurface_.prepare(device, list, true);
            if (FAILED(localRestoreHr))
                return localRestoreHr;
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            if (localSampled)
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
            localDepth);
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

        std::vector<D3D12_RESOURCE_BARRIER> barriers;
        try
        {
            barriers.push_back(transition(target.id.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE));
            barriers.push_back(transition(target.color.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE));
            barriers.push_back(transition(target.depth.Get(),
                D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE));
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
        return S_OK;
    }

    HRESULT copyAttachments(ID3D12GraphicsCommandList* list, Target& target)
    {
        if (!target.idReadback.resource || !target.colorReadback.resource ||
            !target.depthReadback.resource)
        {
            return E_UNEXPECTED;
        }
        copyToReadback(list, target.idReadback.resource.Get(),
            target.idReadback.footprint, target.id.Get());
        copyToReadback(list, target.colorReadback.resource.Get(),
            target.colorReadback.footprint, target.color.Get());
        copyToReadback(list, target.depthReadback.resource.Get(),
            target.depthReadback.footprint, target.depth.Get());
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

    HRESULT writeOutputs()
    {
        Slot& slot = slots_[recordingSlot_];
        std::vector<const level_view::View*> views;
        std::vector<std::wstring> paths;
        std::vector<std::string> receipts;
        std::vector<std::string> treeReceipts;
        std::vector<std::size_t> pathBases;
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
                        return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
                        }
                        equipmentWords += SkinPass::kReceiptFixedWords +
                            24ull * draw.boneCount;
                    }
                    if (equipmentWords >
                            std::numeric_limits<std::size_t>::max() / 4u ||
                        equipmentReceipt.size() !=
                            static_cast<std::size_t>(equipmentWords) * 4u)
                    {
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
                    }
                    std::string receipt =
                        WallmarkPass::receipt(wallmarks);
                    if (receipt.size() !=
                        view.wallmarks.draws.size() * 56u)
                    {
                        return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
                        }
                        gbufferBytes.push_back(std::move(bytes));
                    }
                    // N7 M1 native weather (L): two tight RGBA16F planes per
                    // sampled deferred view after .scene.raw, post-sky then
                    // post-cloud, 8 B/px each, never silently omitted.
                    paths.push_back(filePath(view.directory, name, L".sky.raw"));
                    paths.push_back(filePath(view.directory, name, L".weather.raw"));
                    if (!gtarget.weatherPass)
                        return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
                        }
                        gbufferBytes.push_back(std::move(weatherBytes));
                    }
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
                            return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
                        }
                        if (starget.shadowIssued[cascade].size()
#if defined(OGSR_N7_SHADOW_CONTROLS)
                            + starget.shadowControl.missingWords(ShadowControl::Kind::Static, cascade)
#endif
                            !=
                            view.shadows.cascades[cascade].statics.size() * 16)
                        {
                            return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
                    }
                    std::string receipt =
                        ParticlePass::receipt(ptarget.particleTarget);
                    if (receipt.size() !=
                        expectedRows * ParticlePass::kReceiptRowBytes)
                    {
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
                    const std::size_t expectedRows =
                        view.forward.draws.size();
                    if (ftarget.forwardTarget.issued().size() !=
                            expectedRows ||
                        !ForwardPass::verifyReceipt(
                            ftarget.forwardTarget, view.forward))
                    {
                        return E_UNEXPECTED;
                    }
                    std::string receipt = ForwardPass::receipt(
                        ftarget.forwardTarget);
                    if (receipt.size() != expectedRows *
                            ForwardPass::kReceiptRowBytes)
                    {
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                        return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                    if (!view.local.volumes.empty())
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
                                return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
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
                            return E_UNEXPECTED;
                        }
                        localCookie2Bases.back() = paths.size();
                        paths.push_back(filePath(
                            view.directory, name, L".cookie2"));
                        std::vector<std::uint8_t> bytes;
                        if (!appendCookieBytes(bytes, *view.local.cookie2))
                        {
                            return E_UNEXPECTED;
                        }
                        localCookie2Bytes.push_back(std::move(bytes));
                    }
                    else
                    {
                        if (view.local.cookie2Mask != 0u)
                        {
                            return E_UNEXPECTED;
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
            return E_UNEXPECTED;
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
                hr = writeTexture(files[base + 1],
                    view.pip ? target.colorReadback.cpu : slot.outputCpu,
                    view.pip ? target.colorReadback.footprint : target.outputFootprint,
                    view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = writeTexture(files[base + 2], target.depthReadback.cpu,
                    target.depthReadback.footprint, view.width, view.height);
                if (FAILED(hr))
                    break;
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
                        hr = E_UNEXPECTED;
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
                        hr = E_UNEXPECTED;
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
                        hr = E_UNEXPECTED;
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
                        (view.transparent.sorted.size() +
                            view.transparent.distort.size()) * 10u)
                    {
                        hr = E_UNEXPECTED;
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
                        hr = E_UNEXPECTED;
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
                                hr = E_UNEXPECTED;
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
                        hr = E_UNEXPECTED;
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
        const std::size_t draws = view.transparent.sorted.size() +
            view.transparent.distort.size();
        if (draws > 2u * level_transparent::kMaxDraws)
            return false;
        out.reserve(draws * 10u);
        for (const level_transparent::Draw& draw : view.transparent.sorted)
        {
            out.push_back(2u);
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
        if (file == INVALID_HANDLE_VALUE || cpu == nullptr || width == 0 || height == 0)
            return E_INVALIDARG;
        const UINT64 tightRow = static_cast<UINT64>(width) * 4;
        if (footprint.RowPitch < tightRow)
            return E_INVALIDARG;
        for (UINT y = 0; y < height; ++y)
        {
            HRESULT hr = writeBytes(file, cpu +
                static_cast<std::size_t>(y) * footprint.RowPitch,
                static_cast<std::size_t>(tightRow));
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
            return E_UNEXPECTED;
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
        resetReadback(target.idReadback);
        resetReadback(target.colorReadback);
        resetReadback(target.depthReadback);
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

    void resetTargets()
    {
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

    Slot slots_[kNativeFrameSlots];
    std::vector<level_view::View> pending_;
    std::vector<level_view::View> active_;
    std::unique_ptr<PipelineCache> cache_;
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
    ID3D12PipelineState* pso_ = nullptr;
    unsigned recordingSlot_ = kNativeFrameSlots;
    bool recording_ = false;
    HRESULT brokenHr_ = S_OK;
    r5::LevelLivePresent latest_{};
    bool latestValid_ = false;
};

} // namespace r5::native

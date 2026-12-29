#pragma once
#include "../../Include/r5_diag_gate.h"
// r5_native_reticle.h — Batch 3 first real DX12 generic 3DSS reticle + glass
// composition pass (true post-GS geometry draw into FP16 main target post-lens,
// before recordPost / recordGrade).
//
// Preserves resource/fence slot lifetime, descriptor heaps, barriers, resize
// and teardown:
//   - Per-slot upload VB (all draws concatenated at distinct offsets)
//   - Per-slot 256-byte-aligned upload CB array (distinct slice per draw)
//   - Per-slot staging buffer vector cleared only when that slot is re-recorded
//   - Per-slot owned scene copy (t2 = s_main_scene) for hazard-free blending
//   - Immutable s_base / s_inside texture cache keyed by (hash, width, height, mips, format)
//   - SRV heap sized kNativeFrameSlots * kMaxReticleDraws * 4 (distinct per draw)
//   - Full barrier restore: main.color and pip.scope leave in RENDER_TARGET.

#include "r5_native_sampler.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../../Include/level_lens.h"
#include "../../Include/level_pip.h"
#include "../../Include/level_reticle.h"
#include "../../Include/level_reticle_shader.h"
#include "../../Include/level_texture.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5_reticle {

struct GpuVertex {
    float hpos[4];
    float tc0[2];
    float w_P[3];
    float w_T[3];
    float w_B[3];
    float w_N[3];
    float v_P[3];
    float v_T[3];
    float v_B[3];
    float v_N[3];
};
static_assert(sizeof(GpuVertex) == 120, "GpuVertex must match level_reticle::Vertex layout (30 floats)");
static_assert(sizeof(GpuVertex) == sizeof(level_reticle::Vertex), "GpuVertex size mismatch");

struct alignas(256) ReticleConstants {
    float s3ds_param_1[4]{};
    float s3ds_param_2[4]{};
    float s3ds_param_3[4]{};
    float s3ds_param_4[4]{};
    float s3ds_pip_params[4]{};
    float mark_number[4]{};
    float mark_color[4]{};
    float m_hud_params[4]{};
    float pip_lens_clamp_rect[4]{};
    float screen_res[4]{};
    float lens_circle[4]{};
    float misc_params[4]{}; // x=FOV, y=lensActive, z=hasScope, w=hasBase
    float misc_params2[4]{}; // x=hasInside, y=lensTraceMode, z=PSO pupil draw, w=pip_eyecup_c.w
    float pip_eyecup_p[4]{};
    float r5_domain[4]{};  // HLSL c14: x = grade exposure scale (display-domain lens), yzw = eye_position
    float r5_sun_w[4]{};   // HLSL c15: xyz = L_sun_dir_w (display-domain lens)
};
static_assert(sizeof(ReticleConstants) == 256, "ReticleConstants must be 256 bytes");
static_assert(offsetof(ReticleConstants, pip_eyecup_p) == 208, "Pupil uniform must match HLSL c13");
static_assert(offsetof(ReticleConstants, r5_domain) == 224, "Lens domain uniform must match HLSL c14");

// Diagnostic payload for the existing -pbt main.blur.src.raw FP16 readback.
inline int lensTraceMode() {
    static const int mode = [] {
        wchar_t value[2]{};
        if (r5_diag_gate::envW(L"OGSR_N8_LENS_TRACE", value, 2) != 1 || value[0] < L'1' || value[0] > L'3')
            return 0;

        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv)
            return 0;
        bool found = false;
        for (int i = 1; i < argc; ++i) {
            if (std::wcscmp(argv[i], L"-pbt") == 0) {
                found = true;
                break;
            }
        }
        LocalFree(argv);
        return found ? value[0] - L'0' : 0;
    }();
    return mode;
}

inline bool lensLayersEnabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        return !(r5_diag_gate::envW(L"OGSR_N8_LENS_LAYERS", value, 2) == 1 && value[0] == L'0');
    }();
    return enabled;
}

inline bool psoPupilEnabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        return r5_diag_gate::envW(L"OGSR_N8_PSO_PUPIL", value, 2) == 1 && value[0] == L'1';
    }();
    return enabled;
}

// Compiled R4 reticles are on by default; OGSR_N8_PSO_PUPIL=0 turns them off.
inline bool r4ReticleEnabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        return !(r5_diag_gate::envW(L"OGSR_N8_PSO_PUPIL", value, 2) == 1 && value[0] == L'0');
    }();
    return enabled;
}

// OGSR_N8_R4_ACES=0 restores the old order (main ACES after the reticle shader).
inline bool r4AcesOrderEnabled() {
    static const bool enabled = [] {
        wchar_t value[2]{};
        return !(r5_diag_gate::envW(L"OGSR_N8_R4_ACES", value, 2) == 1 && value[0] == L'0');
    }();
    return enabled;
}

inline bool isR4Draw(const level_reticle::Stream& stream, const level_reticle::Draw& d) {
    return stream.r4.valid && r4ReticleEnabled() &&
           (level_reticle::usesR4PixelShader(d) || level_reticle::usesThermalPixelShader(d, stream.exports));
}

// For recordLens: pass the same resolved PiP scope availability used by recordReticle.
inline bool hasEligibleReticleDraws(const level_reticle::Stream& stream, bool hasResolvedPipScope) {
    return level_reticle::hasEligibleGenericDraws(stream) ||
        std::any_of(stream.draws.begin(), stream.draws.end(),
            [&](const level_reticle::Draw& d) { return isR4Draw(stream, d) && !d.vertices.empty(); }) ||
        (hasResolvedPipScope && psoPupilEnabled() && level_reticle::hasEligiblePsoPupilDraws(stream));
}

inline constexpr UINT kLensLayerCount = 3;
inline constexpr DXGI_FORMAT kLensLayerFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

struct LensLayerInputs {
    ID3D12Resource* back = nullptr;
    ID3D12Resource* scope1 = nullptr;
    ID3D12Resource* scope2 = nullptr;
    ID3D12Resource* compiledDisplay = nullptr;
    explicit operator bool() const noexcept { return back != nullptr; }
};

struct TexKey {
    std::uint64_t hash = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mipCount = 0;
    std::uint32_t format = 0;

    bool operator==(const TexKey& o) const noexcept {
        return hash == o.hash && width == o.width && height == o.height &&
               mipCount == o.mipCount && format == o.format;
    }
};

struct TexKeyHash {
    std::size_t operator()(const TexKey& k) const noexcept {
        std::size_t h = static_cast<std::size_t>(k.hash);
        h ^= static_cast<std::size_t>(k.width) * 0x9e3779b97f4a7c15ULL;
        h ^= static_cast<std::size_t>(k.height) * 0xbf58476d1ce4e5b9ULL;
        h ^= static_cast<std::size_t>(k.mipCount) * 0x94d049bb133111ebULL;
        h ^= static_cast<std::size_t>(k.format) * 0x2545f4914f6cdd1dULL;
        return h;
    }
};

struct CachedTexture {
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    UINT mipLevels = 1;
};

struct SlotState {
    Microsoft::WRL::ComPtr<ID3D12Resource> vb;
    UINT vbCapacityBytes = 0;
    std::uint8_t* vbMapped = nullptr;

    Microsoft::WRL::ComPtr<ID3D12Resource> cb;
    std::uint8_t* cbMapped = nullptr;

    Microsoft::WRL::ComPtr<ID3D12Resource> sceneCopy;
    UINT sceneWidth = 0;
    UINT sceneHeight = 0;
    DXGI_FORMAT sceneFormat = DXGI_FORMAT_UNKNOWN;
    D3D12_RESOURCE_STATES sceneState = D3D12_RESOURCE_STATE_COMMON;

    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kLensLayerCount> lensLayers;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> lensLayerRtvHeap;
    UINT lensLayerWidth = 0;
    UINT lensLayerHeight = 0;
    UINT lensLayerRtvStride = 0;
    ID3D12Resource* compiledDisplay = nullptr; // borrowed from the R4 pass
    bool lensLayersValid = false;
    bool lensDisplay = false; // layers carry the housing for grade

    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> staging;
};

inline DXGI_FORMAT toDxgi(level_texture::Format fmt) noexcept {
    switch (fmt) {
    case level_texture::Format::BC1:        return DXGI_FORMAT_BC1_UNORM;
    case level_texture::Format::BC1_SRGB:   return DXGI_FORMAT_BC1_UNORM_SRGB;
    case level_texture::Format::BC2:        return DXGI_FORMAT_BC2_UNORM;
    case level_texture::Format::BC2_SRGB:   return DXGI_FORMAT_BC2_UNORM_SRGB;
    case level_texture::Format::BC3:        return DXGI_FORMAT_BC3_UNORM;
    case level_texture::Format::BC3_SRGB:   return DXGI_FORMAT_BC3_UNORM_SRGB;
    case level_texture::Format::BC4:        return DXGI_FORMAT_BC4_UNORM;
    case level_texture::Format::BC4_SNORM:  return DXGI_FORMAT_BC4_SNORM;
    case level_texture::Format::BC5:        return DXGI_FORMAT_BC5_UNORM;
    case level_texture::Format::BC5_SNORM:  return DXGI_FORMAT_BC5_SNORM;
    case level_texture::Format::BC6H_UF16:  return DXGI_FORMAT_BC6H_UF16;
    case level_texture::Format::BC6H_SF16:  return DXGI_FORMAT_BC6H_SF16;
    case level_texture::Format::BC7:        return DXGI_FORMAT_BC7_UNORM;
    case level_texture::Format::BC7_SRGB:   return DXGI_FORMAT_BC7_UNORM_SRGB;
    case level_texture::Format::RGBA8:      return DXGI_FORMAT_R8G8B8A8_UNORM;
    case level_texture::Format::RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case level_texture::Format::BGRA8:      return DXGI_FORMAT_B8G8R8A8_UNORM;
    case level_texture::Format::BGRA8_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case level_texture::Format::BGRX8:      return DXGI_FORMAT_B8G8R8X8_UNORM;
    case level_texture::Format::BGRX8_SRGB: return DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
    case level_texture::Format::R8:         return DXGI_FORMAT_R8_UNORM;
    case level_texture::Format::RG8:        return DXGI_FORMAT_R8G8_UNORM;
    case level_texture::Format::A8:         return DXGI_FORMAT_A8_UNORM;
    case level_texture::Format::RGBA16F:    return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default:                                return DXGI_FORMAT_UNKNOWN;
    }
}

inline D3D12_RESOURCE_BARRIER barrierTransition(ID3D12Resource* res,
                                                D3D12_RESOURCE_STATES before,
                                                D3D12_RESOURCE_STATES after) noexcept {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
}

inline D3D12_CPU_DESCRIPTOR_HANDLE offsetCpu(D3D12_CPU_DESCRIPTOR_HANDLE base,
                                               UINT stride, std::size_t index) noexcept {
    base.ptr += static_cast<SIZE_T>(stride) * index;
    return base;
}

inline D3D12_GPU_DESCRIPTOR_HANDLE offsetGpu(D3D12_GPU_DESCRIPTOR_HANDLE base,
                                               UINT stride, std::size_t index) noexcept {
    base.ptr += static_cast<UINT64>(stride) * index;
    return base;
}

} // namespace r5_reticle

#include "r5_native_reticle_r4.h"

namespace r5_reticle {

template <std::size_t Slots>
class ReticlePass {
public:
    void thermalInputs(R4Reticle::Thermal inputs) { r4_.thermal = inputs; }

    static constexpr std::size_t kMaxDraws = level_reticle::kMaxReticleDraws;
    static constexpr UINT kSrvsPerDraw = 4u;
    static constexpr UINT kTotalSrvs = static_cast<UINT>(Slots * kMaxDraws * kSrvsPerDraw);

    std::function<void(const char*)> engineLog; // game log sink

    // Creates the compiled R4 reticle pipelines as soon as R4 has the bytecode.
    void warmup(ID3D12Device* device) {
        if (!r4ReticleEnabled())
            return;
        if (!r4_.log)
            r4_.log = [this](const char* text) {
                emitDiag("%s", text);
                if (engineLog)
                    engineLog(text);
            };
        r4_.warmup(device);
    }

    HRESULT prepareR4Shader(ID3D12Device* device, const char* name, const void* code, std::size_t bytes) {
        return r4ReticleEnabled() ? r4_.prepare(device, name, code, bytes) : S_FALSE;
    }

    // Lead 480: the pipelines an aim can ask for. The PSO pupil variant is a diagnostic switch.
    HRESULT preparePipelines(ID3D12Device* device, DXGI_FORMAT targetFormat, unsigned& created) {
        for (const PipelineVariant variant :
             {PipelineVariant::Generic, PipelineVariant::LensLayers, PipelineVariant::LensDisplay}) {
            const HRESULT hr = ensurePipeline(device, targetFormat, variant);
            if (FAILED(hr))
                return hr;
            ++created;
        }
        return S_OK;
    }

    // Call at the start of the caller's slot recording, including paths that
    // skip record(). The slot must have completed its previous GPU work.
    void invalidateLensLayers(unsigned slotIndex) noexcept {
        if (slotIndex < Slots) {
            slots_[slotIndex].lensLayersValid = false;
            slots_[slotIndex].compiledDisplay = nullptr;
        }
    }

    // Borrowed for this slot recording. All three are in PIXEL_SHADER_RESOURCE.
    LensLayerInputs lensLayers(unsigned slotIndex) const noexcept {
        if (slotIndex >= Slots || !slots_[slotIndex].lensLayersValid)
            return {};
        const auto& layers = slots_[slotIndex].lensLayers;
        return {layers[0].Get(), layers[1].Get(), layers[2].Get(), slots_[slotIndex].compiledDisplay};
    }

    // The current layers were drawn in R4's display domain.
    bool lensDisplay(unsigned slotIndex) const noexcept {
        return slotIndex < Slots && slots_[slotIndex].lensLayersValid && slots_[slotIndex].lensDisplay;
    }

    void reset() {
        for (SlotState& s : slots_) {
            if (s.vb && s.vbMapped) {
                s.vb->Unmap(0, nullptr);
            }
            if (s.cb && s.cbMapped) {
                s.cb->Unmap(0, nullptr);
            }
            s.vb.Reset();
            s.vbCapacityBytes = 0;
            s.vbMapped = nullptr;
            s.cb.Reset();
            s.cbMapped = nullptr;
            s.sceneCopy.Reset();
            s.sceneWidth = 0;
            s.sceneHeight = 0;
            s.sceneFormat = DXGI_FORMAT_UNKNOWN;
            s.sceneState = D3D12_RESOURCE_STATE_COMMON;
            s.lensLayers = {};
            s.lensLayerRtvHeap.Reset();
            s.lensLayerWidth = 0;
            s.lensLayerHeight = 0;
            s.lensLayerRtvStride = 0;
            s.lensLayersValid = false;
            s.compiledDisplay = nullptr;
            s.staging.clear();
        }
        r4_.reset();
        textures_.clear();
        fallbackTex_.Reset();
        rootSig_.Reset();
        pso_.Reset();
        psoFormat_ = DXGI_FORMAT_UNKNOWN;
        pupilPso_.Reset();
        pupilPsoFormat_ = DXGI_FORMAT_UNKNOWN;
        lensLayerPso_.Reset();
        lensDisplayPso_.Reset();
        vs_.Reset();
        ps_.Reset();
        srvHeap_.Reset();
        srvStride_ = 0;
        hasDiagGen_ = false;
        diagGen_ = 0;
        lastLoggedDrawCount_ = 0;
        lastLoggedClamp_ = false;
        lastLoggedInside_ = false;
        lastLoggedPsoPupil_ = false;
    }

    UINT64 resourceCount() const noexcept {
        UINT64 count = static_cast<UINT64>(textures_.size());
        if (fallbackTex_) ++count;
        for (const SlotState& s : slots_) {
            if (s.vb) ++count;
            if (s.cb) ++count;
            if (s.sceneCopy) ++count;
            for (const auto& layer : s.lensLayers)
                if (layer) ++count;
        }
        return count;
    }

    // Records eligible reticle draws onto mainColor (must enter in
    // RENDER_TARGET state) with pipScope (must enter in RENDER_TARGET state, or
    // nullptr when no PiP scope target is available). Leaves both resources in
    // RENDER_TARGET state on success.
    HRESULT record(ID3D12Device* device,
                   ID3D12GraphicsCommandList* list,
                   unsigned slotIndex,
                   DXGI_FORMAT targetFormat,
                   UINT width,
                   UINT height,
                   const level_reticle::Stream& stream,
                   ID3D12Resource* mainColor,
                   D3D12_CPU_DESCRIPTOR_HANDLE mainColorRtv,
                   ID3D12Resource* pipScope,
                   UINT pipWidth,
                   UINT pipHeight,
                   const level_pip::Sampling& pipSampling,
                   const level_lens::Packet& lensPacket,
                   float displayExposure = 0.f, const level_reticle::ScopeGrade* grade = nullptr) {
        invalidateLensLayers(slotIndex);
        if (!stream.active || stream.draws.empty()) {
            return S_OK;
        }
        if (!device || !list || !mainColor || width == 0 || height == 0) {
            return E_INVALIDARG;
        }
        if (slotIndex >= Slots) {
            return E_INVALIDARG;
        }

        const bool allowPsoPupil = pipScope && pipWidth > 0 && pipHeight > 0 && psoPupilEnabled();
        warmup(device);
        std::vector<const level_reticle::Draw*> r4Draws;
        std::vector<const level_reticle::Draw*> draws;
        draws.reserve(stream.draws.size());
        std::array<bool, kMaxDraws> psoPupilDraws{};
        std::size_t firstPsoPupil = stream.draws.size();
        std::size_t totalVerts = 0;
        std::uint32_t skippedNonGeneric = 0;
        for (const level_reticle::Draw& d : stream.draws) {
            bool fallback = false;
            if (isR4Draw(stream, d) && !d.vertices.empty() && (d.vertices.size() % 3u) == 0u) {
                const bool thermal = level_reticle::usesThermalPixelShader(d, stream.exports);
                const char* blocked = thermal && (!grade || !lensLayersEnabled() || !r4AcesOrderEnabled()) ? "no_display_layers" :
                    targetFormat != kLensLayerFormat ? "target_format" :
                    r4Draws.size() >= R4Reticle::kMaxDraws ? "draw_limit" : nullptr;
                if (r4_.usable(device, stream, d, displayExposure, blocked)) {
                    r4Draws.push_back(&d);
                    totalVerts += d.vertices.size();
                    continue;
                }
                fallback = true; // the generic shader still shows the aiming mark
            }
            const bool psoPupil = !stream.r4.valid && allowPsoPupil && level_reticle::isEligiblePsoPupilDraw(stream, d);
            if (!psoPupil && !fallback && !level_reticle::isGenericDraw(d)) {
                ++skippedNonGeneric;
                continue;
            }
            if (d.vertices.empty() || (d.vertices.size() % 3u) != 0u) {
                continue;
            }
            if (draws.size() >= kMaxDraws) {
                break;
            }
            if (psoPupil && firstPsoPupil == stream.draws.size()) {
                firstPsoPupil = draws.size();
            }
            psoPupilDraws[draws.size()] = psoPupil;
            draws.push_back(&d);
            totalVerts += d.vertices.size();
        }
        if ((draws.empty() && r4Draws.empty()) || totalVerts == 0) {
            if (skippedNonGeneric > 0 && (!hasDiagGen_ || diagGen_ != stream.generation || lastLoggedPsoPupil_)) {
                hasDiagGen_ = true;
                diagGen_ = stream.generation;
                if (lastLoggedPsoPupil_)
                    lastLoggedDrawCount_ = 0;
                lastLoggedPsoPupil_ = false;
                emitDiag("LEVELRETICLEDX12 skip gen=%u frame=%u reason=non_generic_only skipped=%u",
                    stream.generation, stream.frame, skippedNonGeneric);
            }
            return S_OK;
        }

        SlotState& slot = slots_[slotIndex];
        // Safe to release previous staging buffers: caller waited on this slot's fence.
        // Must happen BEFORE any new uploads (including ensureFallbackTexture).
        slot.staging.clear();

        const level_reticle::ShaderExports& ex = stream.exports;
        const bool hasExports = ex.valid;
        // The native live route uses FP16 only with grade presentation enabled.
        const bool gradedPip = pipScope && targetFormat == kLensLayerFormat;
        const int traceMode = gradedPip ? lensTraceMode() : 0;
        const bool hasPsoPupil = firstPsoPupil < draws.size();
        // R4 IT_NONE = 0, RT_ADDITIVE = 7, and ST_NVG_BLUR is settings bit 0.
        // Match the shader's integer truncation before checking that bit.
        const bool emitLayers = !hasPsoPupil && gradedPip && traceMode == 0 && lensLayersEnabled() &&
            stream.draws.size() == 1 && !draws.empty() && draws[0]->params.pipParams.y > 0.5f &&
            hasExports && ex.param3.x == 0.f && ex.param3.y >= 0.f && ex.param3.y < 7.f &&
            std::fmod(std::trunc(ex.param4.w), 2.f) == 0.f;
        const PipelineVariant variant = hasPsoPupil ? PipelineVariant::PsoPupil :
            (!emitLayers ? PipelineVariant::Generic :
                displayExposure > 0.f ? PipelineVariant::LensDisplay : PipelineVariant::LensLayers);
        HRESULT hr = ensurePipeline(device, targetFormat, variant);
        if (FAILED(hr)) return hr;
        if (emitLayers) {
            hr = ensureLensLayers(device, slot, width, height);
            if (FAILED(hr)) return hr;
        }
        hr = ensureFallbackTexture(device, list, slot);
        if (FAILED(hr)) return hr;

        hr = ensureSlotBuffers(device, slot, totalVerts * sizeof(GpuVertex));
        if (FAILED(hr)) return hr;
        hr = ensureSceneCopy(device, slot, width, height, targetFormat);
        if (FAILED(hr)) return hr;
        // The R4 pass creates its own root signature; textures and the VB are shared.
        std::vector<UINT> r4Offsets;

        // Upload vertices contiguously into slot VB.
        std::size_t vertCursor = 0;
        std::vector<UINT> drawOffsets;
        drawOffsets.reserve(draws.size());
        auto* vbDst = reinterpret_cast<GpuVertex*>(slot.vbMapped);
        for (const level_reticle::Draw* d : draws) {
            drawOffsets.push_back(static_cast<UINT>(vertCursor));
            std::memcpy(vbDst + vertCursor, d->vertices.data(),
                        d->vertices.size() * sizeof(GpuVertex));
            vertCursor += d->vertices.size();
        }
        for (const level_reticle::Draw* d : r4Draws) {
            r4Offsets.push_back(static_cast<UINT>(vertCursor));
            std::memcpy(vbDst + vertCursor, d->vertices.data(),
                        d->vertices.size() * sizeof(GpuVertex));
            vertCursor += d->vertices.size();
        }

        // Effective clamp rect: prefer valid R4 pip_lens_clamp_rect, else half-texel
        // inset of committed pipSampling.bounds when tight on the native route.
        const level_reticle::ClampRect clampRect = level_reticle::resolveEffectiveClampRect(
            stream,
            pipSampling.active,
            pipSampling.bounds.x,
            pipSampling.bounds.y,
            pipSampling.bounds.width,
            pipSampling.bounds.height,
            static_cast<int>(pipWidth),
            static_cast<int>(pipHeight));
        const bool clampUsed = level_reticle::clampActive(clampRect);

        // Prepare per-draw s_base and s_inside textures before drawing.
        std::vector<ID3D12Resource*> baseTexRes;
        std::vector<DXGI_FORMAT> baseTexFmt;
        std::vector<UINT> baseTexMips;
        std::vector<bool> hasBase;
        std::vector<ID3D12Resource*> insideTexRes;
        std::vector<DXGI_FORMAT> insideTexFmt;
        std::vector<UINT> insideTexMips;
        std::vector<bool> hasInside;
        baseTexRes.reserve(draws.size());
        baseTexFmt.reserve(draws.size());
        baseTexMips.reserve(draws.size());
        hasBase.reserve(draws.size());
        insideTexRes.reserve(draws.size());
        insideTexFmt.reserve(draws.size());
        insideTexMips.reserve(draws.size());
        hasInside.reserve(draws.size());

        for (std::size_t i = 0; i < draws.size(); ++i) {
            const level_reticle::Draw* d = draws[i];
            const bool psoPupil = psoPupilDraws[i];
            ID3D12Resource* tex = fallbackTex_.Get();
            DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
            UINT mips = 1u;
            bool ok = false;
            if (level_reticle::hasValidTexturePayload(d->sBase)) {
                CachedTexture* cached = ensureTexture(device, list, slot, d->sBase, hr);
                if (cached && cached->resource) {
                    tex = cached->resource.Get();
                    fmt = cached->format;
                    mips = cached->mipLevels;
                    ok = true;
                } else if (FAILED(hr)) {
                    return hr;
                }
            }
            baseTexRes.push_back(tex);
            baseTexFmt.push_back(fmt);
            baseTexMips.push_back(mips);
            hasBase.push_back(ok);

            ID3D12Resource* inTex = fallbackTex_.Get();
            DXGI_FORMAT inFmt = DXGI_FORMAT_R8G8B8A8_UNORM;
            UINT inMips = 1u;
            bool inOk = false;
            if (psoPupil || level_reticle::canBindInsideTexture(*d)) {
                CachedTexture* cached = ensureTexture(device, list, slot, d->sInside, hr);
                if (cached && cached->resource) {
                    inTex = cached->resource.Get();
                    inFmt = cached->format;
                    inMips = cached->mipLevels;
                    inOk = true;
                } else if (FAILED(hr)) {
                    return hr;
                }
            }
            if (psoPupil && (!ok || !inOk)) {
                emitDiag("LEVELRETICLEPSODX12 reject frame=%u ord=%u reason=missing_bound_texture base=%d inside=%d",
                    stream.frame, d->ordinal, ok ? 1 : 0, inOk ? 1 : 0);
                return E_FAIL;
            }
            insideTexRes.push_back(inTex);
            insideTexFmt.push_back(inFmt);
            insideTexMips.push_back(inMips);
            hasInside.push_back(inOk);
        }

        // R4 draws the lenses in submission order, and a later lens covers an earlier
        // one (the MP-133 HUD submits a SUSAT lens under the Elcan's).
        const auto recordR4 = [&]() -> HRESULT {
            if (r4Draws.empty())
                return S_OK;
                R4Reticle::Frame frame{};
                frame.device = device;
                frame.list = list;
                frame.slot = slotIndex;
                frame.width = width;
                frame.height = height;
                frame.mainColor = mainColor;
                frame.mainRtv = mainColorRtv;
                frame.pipScope = pipScope && pipWidth > 0 && pipHeight > 0 ? pipScope : nullptr;
                frame.pipWidth = pipWidth;
                frame.pipHeight = pipHeight;
                frame.clamp = clampRect;
                frame.exposure = displayExposure;
                // The lens layers are free only without a generic draw; a mixed
                // two-lens stack keeps the old order on both.
                const bool toLayers = draws.empty() && grade && displayExposure > 0.f &&
                    lensLayersEnabled() && r4AcesOrderEnabled();
                if (toLayers) {
                    hr = ensureLensLayers(device, slot, width, height);
                    if (FAILED(hr)) return hr;
                    frame.grade = grade;
                    for (UINT i = 0; i < kLensLayerCount; ++i) {
                        frame.layers[i] = slot.lensLayers[i].Get();
                        frame.layerRtvs[i] = offsetCpu(slot.lensLayerRtvHeap->GetCPUDescriptorHandleForHeapStart(),
                                                       slot.lensLayerRtvStride, i);
                    }
                }
                HRESULT textureHr = S_OK;
                const auto source = [&](const level_reticle::TextureIdentity& id) {
                    R4Reticle::Texture out{};
                    CachedTexture* cached = ensureTexture(device, list, slot, id, textureHr);
                    if (cached && cached->resource)
                        out = {cached->resource.Get(), cached->format, cached->mipLevels};
                    return out;
                };
                hr = r4_.record(frame, stream, r4Draws, slot.vb->GetGPUVirtualAddress(), r4Offsets,
                                static_cast<UINT>(vertCursor * sizeof(GpuVertex)), source);
                if (FAILED(hr)) return FAILED(textureHr) ? textureHr : hr;
                if (toLayers) {
                    slot.lensLayersValid = true;
                    slot.lensDisplay = true;
                    if (level_reticle::completeCompiledStack(stream, r4Draws.size()))
                        slot.compiledDisplay = r4_.workDisplay(slotIndex);
                }
            return S_OK;
        };
        const bool r4First = !draws.empty() && !r4Draws.empty() && r4Draws.front() < draws.front();
        if (r4First) {
            hr = recordR4();
            if (FAILED(hr)) return hr;
        }

        if (!draws.empty()) {
        // Copy main.color -> slot.sceneCopy so PS can sample t2 safely without hazard.
        {
            D3D12_RESOURCE_BARRIER pre[2]{};
            UINT preCount = 0;
            pre[preCount++] = barrierTransition(mainColor,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            if (slot.sceneState != D3D12_RESOURCE_STATE_COPY_DEST) {
                pre[preCount++] = barrierTransition(slot.sceneCopy.Get(),
                    slot.sceneState,
                    D3D12_RESOURCE_STATE_COPY_DEST);
                slot.sceneState = D3D12_RESOURCE_STATE_COPY_DEST;
            }
            list->ResourceBarrier(preCount, pre);
        }
        list->CopyResource(slot.sceneCopy.Get(), mainColor);
        {
            D3D12_RESOURCE_BARRIER mid[3]{};
            UINT midCount = 0;
            mid[midCount++] = barrierTransition(mainColor,
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            mid[midCount++] = barrierTransition(slot.sceneCopy.Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            slot.sceneState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            if (pipScope) {
                mid[midCount++] = barrierTransition(pipScope,
                    D3D12_RESOURCE_STATE_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }
            list->ResourceBarrier(midCount, mid);
        }

        // Bind pipeline state and viewport/scissor.
        ID3D12DescriptorHeap* heaps[] = { srvHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(rootSig_.Get());
        list->SetPipelineState(pipelineFor(variant).Get());

        D3D12_VIEWPORT vp{};
        vp.Width = static_cast<float>(width);
        vp.Height = static_cast<float>(height);
        vp.MaxDepth = 1.f;
        list->RSSetViewports(1, &vp);
        const D3D12_RECT sc{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        list->RSSetScissorRects(1, &sc);
        if (emitLayers) {
            D3D12_RESOURCE_BARRIER barriers[kLensLayerCount]{};
            for (UINT i = 0; i < kLensLayerCount; ++i) {
                barriers[i] = barrierTransition(slot.lensLayers[i].Get(),
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            }
            list->ResourceBarrier(kLensLayerCount, barriers);

            D3D12_CPU_DESCRIPTOR_HANDLE rtvs[1 + kLensLayerCount]{mainColorRtv};
            const auto base = slot.lensLayerRtvHeap->GetCPUDescriptorHandleForHeapStart();
            constexpr float clear[4]{};
            for (UINT i = 0; i < kLensLayerCount; ++i) {
                rtvs[i + 1] = offsetCpu(base, slot.lensLayerRtvStride, i);
                list->ClearRenderTargetView(rtvs[i + 1], clear, 0, nullptr);
            }
            list->OMSetRenderTargets(1 + kLensLayerCount, rtvs, FALSE, nullptr);
        } else {
            list->OMSetRenderTargets(1, &mainColorRtv, FALSE, nullptr);
        }

        D3D12_VERTEX_BUFFER_VIEW vbv{};
        vbv.BufferLocation = slot.vb->GetGPUVirtualAddress();
        vbv.SizeInBytes = static_cast<UINT>(vertCursor * sizeof(GpuVertex));
        vbv.StrideInBytes = sizeof(GpuVertex);
        list->IASetVertexBuffers(0, 1, &vbv);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        const bool lensMaskActive = stream.lensMaskControl &&
                                    lensPacket.active &&
                                    level_lens::validPacket(lensPacket);
        for (std::size_t i = 0; i < draws.size(); ++i) {
            const level_reticle::Draw* d = draws[i];
            ReticleConstants cb{};
            if (hasExports) {
                cb.s3ds_param_1[0] = ex.param1.x; cb.s3ds_param_1[1] = ex.param1.y;
                cb.s3ds_param_1[2] = ex.param1.z; cb.s3ds_param_1[3] = ex.param1.w;
                cb.s3ds_param_2[0] = ex.param2.x; cb.s3ds_param_2[1] = ex.param2.y;
                cb.s3ds_param_2[2] = ex.param2.z; cb.s3ds_param_2[3] = ex.param2.w;
                cb.s3ds_param_3[0] = ex.param3.x; cb.s3ds_param_3[1] = ex.param3.y;
                cb.s3ds_param_3[2] = ex.param3.z; cb.s3ds_param_3[3] = ex.param3.w;
                cb.s3ds_param_4[0] = ex.param4.x; cb.s3ds_param_4[1] = ex.param4.y;
                cb.s3ds_param_4[2] = ex.param4.z; cb.s3ds_param_4[3] = ex.param4.w;
                cb.mark_number[0]  = ex.markNumber.x; cb.mark_number[1] = ex.markNumber.y;
                cb.mark_number[2]  = ex.markNumber.z; cb.mark_number[3] = ex.markNumber.w;
                cb.mark_color[0]   = ex.markColor.x; cb.mark_color[1] = ex.markColor.y;
                cb.mark_color[2]   = ex.markColor.z; cb.mark_color[3] = ex.markColor.w;
                cb.m_hud_params[0] = ex.hudParams.x; cb.m_hud_params[1] = ex.hudParams.y;
                cb.m_hud_params[2] = ex.hudParams.z; cb.m_hud_params[3] = ex.hudParams.w;
                cb.misc_params[0]  = ex.fov;
            } else {
                cb.s3ds_param_4[0] = 1.f; cb.s3ds_param_4[1] = 1.f; cb.s3ds_param_4[2] = 1.f;
                cb.m_hud_params[0] = 1.f;
                cb.misc_params[0]  = 67.5f;
            }
            cb.s3ds_pip_params[0] = d->params.pipParams.x;
            cb.s3ds_pip_params[1] = d->params.pipParams.y;
            cb.s3ds_pip_params[2] = d->params.pipParams.z;
            cb.s3ds_pip_params[3] = d->params.pipParams.w;
            cb.pip_lens_clamp_rect[0] = clampRect.u0;
            cb.pip_lens_clamp_rect[1] = clampRect.v0;
            cb.pip_lens_clamp_rect[2] = clampRect.u1;
            cb.pip_lens_clamp_rect[3] = clampRect.v1;
            cb.screen_res[0] = static_cast<float>(width);
            cb.screen_res[1] = static_cast<float>(height);
            cb.screen_res[2] = 1.f / static_cast<float>(width);
            cb.screen_res[3] = 1.f / static_cast<float>(height);
            if (lensMaskActive) {
                cb.lens_circle[0] = lensPacket.circle.centerX;
                cb.lens_circle[1] = lensPacket.circle.centerY;
                cb.lens_circle[2] = lensPacket.circle.radius;
                cb.lens_circle[3] = lensPacket.circle.feather;
            }
            cb.misc_params[1] = lensMaskActive ? 1.f : 0.f;
            cb.misc_params[2] = pipScope ? 1.f : 0.f;
            cb.misc_params[3] = hasBase[i] ? 1.f : 0.f;
            cb.r5_domain[0] = displayExposure;
            // c13 is the display variant's scope grade; a pupil draw uses it itself.
            if (displayExposure > 0.f && !psoPupilDraws[i]) {
                cb.pip_eyecup_p[0] = grade ? grade->color[0] : -1.f;
                cb.pip_eyecup_p[1] = grade ? grade->color[1] : 0.f;
                cb.pip_eyecup_p[2] = grade ? grade->color[2] : 0.f;
                cb.pip_eyecup_p[3] = grade ? grade->saturation : 0.f;
                cb.r5_sun_w[3] = grade ? grade->exposure : 0.f;
            }
            cb.r5_domain[1] = stream.eyeWorld.x;
            cb.r5_domain[2] = stream.eyeWorld.y;
            cb.r5_domain[3] = stream.eyeWorld.z;
            cb.r5_sun_w[0] = stream.sunDirWorld.x;
            cb.r5_sun_w[1] = stream.sunDirWorld.y;
            cb.r5_sun_w[2] = stream.sunDirWorld.z;
            cb.misc_params2[0] = hasInside[i] ? 1.f : 0.f;
            cb.misc_params2[1] = psoPupilDraws[i] ? 0.f : static_cast<float>(traceMode);
            if (psoPupilDraws[i]) {
                cb.misc_params2[2] = 1.f;
                cb.misc_params2[3] = d->params.eyecupCW;
                const level_reticle::Vec4& p = stream.eyecupPupil;
                cb.pip_eyecup_p[0] = p.x; cb.pip_eyecup_p[1] = p.y;
                cb.pip_eyecup_p[2] = p.z; cb.pip_eyecup_p[3] = p.w;
            }

            std::memcpy(slot.cbMapped + i * sizeof(ReticleConstants), &cb, sizeof(cb));

            const std::size_t descBaseIndex =
                (static_cast<std::size_t>(slotIndex) * kMaxDraws + i) * kSrvsPerDraw;
            const D3D12_CPU_DESCRIPTOR_HANDLE cpuBase = offsetCpu(
                srvHeap_->GetCPUDescriptorHandleForHeapStart(), srvStride_, descBaseIndex);

            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;

            // t0 = s_base
            srv.Format = baseTexFmt[i];
            srv.Texture2D.MipLevels = baseTexMips[i];
            device->CreateShaderResourceView(baseTexRes[i], &srv, cpuBase);

            // t1 = t_scope (fallback texture if pipScope absent)
            srv.Format = pipScope ? targetFormat : DXGI_FORMAT_R8G8B8A8_UNORM;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(pipScope ? pipScope : fallbackTex_.Get(),
                &srv, offsetCpu(cpuBase, srvStride_, 1));

            // t2 = t_scene
            srv.Format = targetFormat;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(slot.sceneCopy.Get(),
                &srv, offsetCpu(cpuBase, srvStride_, 2));

            // t3 = t_inside (fallback 1x1 zeroed RGBA8 when unbound; shader gates on misc_params2.x > 0.5)
            srv.Format = insideTexFmt[i];
            srv.Texture2D.MipLevels = insideTexMips[i];
            device->CreateShaderResourceView(insideTexRes[i],
                &srv, offsetCpu(cpuBase, srvStride_, 3));

            list->SetGraphicsRootConstantBufferView(
                0, slot.cb->GetGPUVirtualAddress() + static_cast<UINT64>(i * sizeof(ReticleConstants)));
            list->SetGraphicsRootDescriptorTable(
                1, offsetGpu(srvHeap_->GetGPUDescriptorHandleForHeapStart(), srvStride_, descBaseIndex));

            list->DrawInstanced(static_cast<UINT>(d->vertices.size()), 1u, drawOffsets[i], 0u);
            const auto& sight = d->sBase.name.empty() ? d->modelName : d->sBase.name;
            if (engineLog && thermalSightOmissions_.shouldLog(stream, psoPupilDraws[i], sight)) {
                char line[1024]{};
                std::snprintf(line, sizeof(line), "R5OMIT %u thermal_sight_generic gen=%u sight=%s",
                    stream.frame, stream.generation, sight.c_str());
                engineLog(line);
            }
        }

        if (emitLayers) {
            list->OMSetRenderTargets(1, &mainColorRtv, FALSE, nullptr);
            D3D12_RESOURCE_BARRIER barriers[kLensLayerCount]{};
            for (UINT i = 0; i < kLensLayerCount; ++i) {
                barriers[i] = barrierTransition(slot.lensLayers[i].Get(),
                    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }
            list->ResourceBarrier(kLensLayerCount, barriers);
            slot.lensLayersValid = true;
            slot.lensDisplay = variant == PipelineVariant::LensDisplay;
        }

        // Restore pip.scope to RENDER_TARGET (main.color is already RENDER_TARGET).
        if (pipScope) {
            const D3D12_RESOURCE_BARRIER restore = barrierTransition(
                pipScope,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &restore);
        }

        // Bounded runtime diagnostic with CPU clip/NDC coverage evidence.
        const bool shouldLog = !hasDiagGen_ || diagGen_ != stream.generation ||
                               lastLoggedDrawCount_ != draws.size() ||
                               lastLoggedClamp_ != clampUsed ||
                               lastLoggedInside_ != hasInside[0] ||
                               lastLoggedPsoPupil_ != hasPsoPupil;
        if (shouldLog) {
            hasDiagGen_ = true;
            diagGen_ = stream.generation;
            lastLoggedDrawCount_ = draws.size();
            lastLoggedClamp_ = clampUsed;
            lastLoggedInside_ = hasInside[0];
            lastLoggedPsoPupil_ = hasPsoPupil;
            const level_reticle::CoverageEstimate cov =
                level_reticle::estimateCoverage(draws[0]->vertices, width, height);
            emitDiag("LEVELRETICLEDX12 draw gen=%u frame=%u play=%u draws=%u skipped_non_gen=%u "
                "verts=%u tex_ok=%d inside_ok=%d clamp=%d(%.4f,%.4f,%.4f,%.4f) lens_mask=%d "
                "exports=%d fmt=%u cov_tris=%u/%u cov_px=[%u,%u..%u,%u]",
                stream.generation, stream.frame, stream.play,
                static_cast<unsigned>(draws.size()), skippedNonGeneric,
                static_cast<unsigned>(vertCursor), hasBase[0] ? 1 : 0,
                hasInside[0] ? 1 : 0,
                clampUsed ? 1 : 0, clampRect.u0, clampRect.v0, clampRect.u1, clampRect.v1,
                lensMaskActive ? 1 : 0,
                hasExports ? 1 : 0,
                static_cast<unsigned>(targetFormat),
                cov.validTriangles, cov.totalTriangles,
                cov.minPxX, cov.minPxY, cov.maxPxX, cov.maxPxY);
            if (hasPsoPupil) {
                const auto& d = *draws[firstPsoPupil];
                const auto& p = stream.eyecupPupil;
                const auto& pip = d.params.pipParams;
                const auto psoCov = level_reticle::estimateCoverage(d.vertices, width, height);
                emitDiag("LEVELRETICLEPSODX12 draw gen=%u frame=%u play=%u ord=%u "
                    "pip=(%.6f,%.6f,%.6f,%.6f) ec=(%.6f,%.6f) pupil=(%.6f,%.6f,%.6f,%.6f) "
                    "mark=(%.6f,%.6f) aim=%.6f fov=%.6f layers=0 cov_tris=%u/%u cov_px=[%u,%u..%u,%u]",
                    stream.generation, stream.frame, stream.play, d.ordinal,
                    pip.x, pip.y, pip.z, pip.w, d.params.eyecupCW, d.params.eyecupFitZ,
                    p.x, p.y, p.z, p.w, ex.param1.x, ex.param1.y, ex.hudParams.x, ex.fov,
                    psoCov.validTriangles, psoCov.totalTriangles,
                    psoCov.minPxX, psoCov.minPxY, psoCov.maxPxX, psoCov.maxPxY);
            }
        }
        }
        if (!r4First) {
            hr = recordR4();
            if (FAILED(hr)) return hr;
        }
        return S_OK;
    }

private:
    enum class PipelineVariant { Generic, LensLayers, LensDisplay, PsoPupil };

    Microsoft::WRL::ComPtr<ID3D12PipelineState>& pipelineFor(PipelineVariant variant) {
        if (variant == PipelineVariant::LensLayers)
            return lensLayerPso_;
        if (variant == PipelineVariant::LensDisplay)
            return lensDisplayPso_;
        return variant == PipelineVariant::PsoPupil ? pupilPso_ : pso_;
    }

    HRESULT ensurePipeline(ID3D12Device* device, DXGI_FORMAT targetFormat, PipelineVariant variant) {
        const bool display = variant == PipelineVariant::LensDisplay;
        const bool emitLayers = display || variant == PipelineVariant::LensLayers;
        const bool psoPupil = variant == PipelineVariant::PsoPupil;
        auto& pipeline = pipelineFor(variant);
        auto& pipelineFormat = psoPupil ? pupilPsoFormat_ : psoFormat_;
        if (pipeline && (emitLayers || pipelineFormat == targetFormat)) {
            return S_OK;
        }
        pipeline.Reset();

        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        if (!vs_ || !ps_) {
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            HRESULT hr = r5_shader::compile(level_reticle_shader::source,
                sizeof(level_reticle_shader::source) - 1,
                "level_reticle_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
                flags, 0, &vs_, &errors);
            if (FAILED(hr) || !vs_) {
                if (errors && errors->GetBufferSize() > 0) {
                    emitDiag("LEVELRETICLEDX12 vs_compile_error %.*s",
                        static_cast<int>(errors->GetBufferSize()),
                        static_cast<const char*>(errors->GetBufferPointer()));
                }
                return FAILED(hr) ? hr : E_FAIL;
            }
            errors.Reset();
            hr = r5_shader::compile(level_reticle_shader::source,
                sizeof(level_reticle_shader::source) - 1,
                "level_reticle_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
                flags, 0, &ps_, &errors);
            if (FAILED(hr) || !ps_) {
                if (errors && errors->GetBufferSize() > 0) {
                    emitDiag("LEVELRETICLEDX12 ps_compile_error %.*s",
                        static_cast<int>(errors->GetBufferSize()),
                        static_cast<const char*>(errors->GetBufferPointer()));
                }
                return FAILED(hr) ? hr : E_FAIL;
            }
        }

        if (!rootSig_) {
            D3D12_DESCRIPTOR_RANGE range{};
            range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            range.NumDescriptors = kSrvsPerDraw;
            range.BaseShaderRegister = 0;

            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[0].Descriptor.ShaderRegister = 0;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].DescriptorTable.NumDescriptorRanges = 1;
            params[1].DescriptorTable.pDescriptorRanges = &range;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC samplers[2]{};
            // s0 = smp_base (linear wrap)
            samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
            samplers[0].ShaderRegister = 0;
            samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            // s1 = smp_rtlinear (linear clamp)
            samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
            samplers[1].ShaderRegister = 1;
            samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            samplers[0].MipLODBias = samplers[1].MipLODBias = r5_sampler::mainMipBias();

            D3D12_ROOT_SIGNATURE_DESC rootDesc{};
            rootDesc.NumParameters = 2;
            rootDesc.pParameters = params;
            rootDesc.NumStaticSamplers = 2;
            rootDesc.pStaticSamplers = samplers;
            rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> err;
            HRESULT hr = D3D12SerializeRootSignature(&rootDesc,
                D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
            if (FAILED(hr)) return hr;
            hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
                blob->GetBufferSize(), IID_PPV_ARGS(&rootSig_));
            if (FAILED(hr)) return hr;
        }

        if (!srvHeap_) {
            D3D12_DESCRIPTOR_HEAP_DESC hd{};
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            hd.NumDescriptors = kTotalSrvs;
            hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            HRESULT hr = device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srvHeap_));
            if (FAILED(hr)) return hr;
            srvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (srvStride_ == 0) return R5_UNEXPECTED;
        }

        Microsoft::WRL::ComPtr<ID3DBlob> variantPs;
        if (emitLayers || psoPupil) {
            const char* entry = emitLayers ? "PSMainLayers" : "PSMain";
            const D3D_SHADER_MACRO macros[] = {
                {emitLayers ? "OGSR_RETICLE_LENS_MRT" : "OGSR_RETICLE_PSO_PUPIL", "1"},
                {display ? "R5_LENS_DISPLAY" : nullptr, display ? "1" : nullptr}, {nullptr, nullptr}};
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            const HRESULT hr = r5_shader::compile(level_reticle_shader::source,
                sizeof(level_reticle_shader::source) - 1,
                "level_reticle_shader.h", macros, nullptr, entry, "ps_5_0",
                flags | D3DCOMPILE_WARNINGS_ARE_ERRORS, 0, &variantPs, &errors);
            if (FAILED(hr) || !variantPs) {
                if (errors && errors->GetBufferSize() > 0) {
                    emitDiag("LEVELRETICLEDX12 %s %.*s", emitLayers ? "ps_layers_compile_error" : "ps_pupil_compile_error",
                        static_cast<int>(errors->GetBufferSize()),
                        static_cast<const char*>(errors->GetBufferPointer()));
                }
                return FAILED(hr) ? hr : E_FAIL;
            }
        }

        static constexpr D3D12_INPUT_ELEMENT_DESC kLayout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(GpuVertex, hpos), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(GpuVertex, tc0),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "POSITION", 1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, w_P),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, w_T),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, w_B),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, w_N),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "POSITION", 2, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, v_P),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT",  1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, v_T),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, v_B),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL",   1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, v_N),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = rootSig_.Get();
        desc.InputLayout = { kLayout, static_cast<UINT>(sizeof(kLayout) / sizeof(kLayout[0])) };
        desc.VS = { vs_->GetBufferPointer(), vs_->GetBufferSize() };
        ID3DBlob* const pixelShader = variantPs ? variantPs.Get() : ps_.Get();
        desc.PS = { pixelShader->GetBufferPointer(), pixelShader->GetBufferSize() };
        desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
        desc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        // R4 draws the lenses with CULL_CCW. A back face drawn here has a flipped
        // tangent frame and its exit-pupil shadow blacks out the glass.
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = targetFormat;
        desc.SampleDesc.Count = 1;
        if (emitLayers) {
            desc.NumRenderTargets += kLensLayerCount;
            desc.BlendState.IndependentBlendEnable = TRUE;
            for (UINT i = 1; i < desc.NumRenderTargets; ++i) {
                desc.RTVFormats[i] = kLensLayerFormat;
                auto& blend = desc.BlendState.RenderTarget[i];
                blend = desc.BlendState.RenderTarget[0];
                blend.BlendEnable = FALSE;
            }
        }

        HRESULT hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pipeline));
        if (SUCCEEDED(hr) && pipeline && !emitLayers) {
            pipelineFormat = targetFormat;
        }
        return FAILED(hr) ? hr : (pipeline ? S_OK : E_FAIL);
    }

    HRESULT createUploadBuffer(ID3D12Device* device, UINT64 bytes,
                               ID3D12Resource** out) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(out));
    }

    HRESULT ensureSlotBuffers(ID3D12Device* device, SlotState& slot, std::size_t vbBytesNeeded) {
        if (!slot.vb || slot.vbCapacityBytes < vbBytesNeeded) {
            if (slot.vb && slot.vbMapped) {
                slot.vb->Unmap(0, nullptr);
            }
            slot.vb.Reset();
            slot.vbMapped = nullptr;
            slot.vbCapacityBytes = 0;
            const std::size_t cap = std::max<std::size_t>(vbBytesNeeded, 180u * sizeof(GpuVertex));
            HRESULT hr = createUploadBuffer(device, cap, &slot.vb);
            if (FAILED(hr)) return hr;
            void* ptr = nullptr;
            D3D12_RANGE none{ 0, 0 };
            hr = slot.vb->Map(0, &none, &ptr);
            if (FAILED(hr)) return hr;
            slot.vbMapped = static_cast<std::uint8_t*>(ptr);
            slot.vbCapacityBytes = static_cast<UINT>(cap);
        }
        if (!slot.cb) {
            const UINT64 cbBytes = static_cast<UINT64>(kMaxDraws) * sizeof(ReticleConstants);
            HRESULT hr = createUploadBuffer(device, cbBytes, &slot.cb);
            if (FAILED(hr)) return hr;
            void* ptr = nullptr;
            D3D12_RANGE none{ 0, 0 };
            hr = slot.cb->Map(0, &none, &ptr);
            if (FAILED(hr)) return hr;
            slot.cbMapped = static_cast<std::uint8_t*>(ptr);
        }
        return S_OK;
    }

    HRESULT ensureSceneCopy(ID3D12Device* device, SlotState& slot,
                            UINT width, UINT height, DXGI_FORMAT format) {
        if (slot.sceneCopy && slot.sceneWidth == width &&
            slot.sceneHeight == height && slot.sceneFormat == format) {
            return S_OK;
        }
        slot.sceneCopy.Reset();
        slot.sceneState = D3D12_RESOURCE_STATE_COMMON;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&slot.sceneCopy));
        if (FAILED(hr)) return hr;
        slot.sceneWidth = width;
        slot.sceneHeight = height;
        slot.sceneFormat = format;
        slot.sceneState = D3D12_RESOURCE_STATE_COPY_DEST;
        return S_OK;
    }

    HRESULT ensureLensLayers(ID3D12Device* device, SlotState& slot, UINT width, UINT height) {
        if (slot.lensLayerWidth == width && slot.lensLayerHeight == height)
            return S_OK;

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = kLensLayerCount;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap;
        HRESULT hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap));
        if (FAILED(hr)) return hr;
        const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        const auto base = rtvHeap->GetCPUDescriptorHandleForHeapStart();

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = kLensLayerFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = kLensLayerFormat;

        decltype(slot.lensLayers) layers;
        for (UINT i = 0; i < kLensLayerCount; ++i) {
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&layers[i]));
            if (FAILED(hr)) return hr;
            device->CreateRenderTargetView(layers[i].Get(), nullptr, offsetCpu(base, stride, i));
        }
        slot.lensLayers = std::move(layers);
        slot.lensLayerRtvHeap = std::move(rtvHeap);
        slot.lensLayerWidth = width;
        slot.lensLayerHeight = height;
        slot.lensLayerRtvStride = stride;
        return S_OK;
    }

    HRESULT ensureFallbackTexture(ID3D12Device* device,
                                  ID3D12GraphicsCommandList* list,
                                  SlotState& slot) {
        if (fallbackTex_) return S_OK;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = 1;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&fallbackTex_));
        if (FAILED(hr)) return hr;

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT numRows = 0;
        UINT64 rowBytes = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &numRows, &rowBytes, &totalBytes);

        Microsoft::WRL::ComPtr<ID3D12Resource> staging;
        hr = createUploadBuffer(device, totalBytes, &staging);
        if (FAILED(hr)) return hr;
        std::uint8_t* dst = nullptr;
        D3D12_RANGE none{ 0, 0 };
        hr = staging->Map(0, &none, reinterpret_cast<void**>(&dst));
        if (FAILED(hr)) return hr;
        std::memset(dst, 0, static_cast<std::size_t>(totalBytes));
        staging->Unmap(0, nullptr);

        D3D12_TEXTURE_COPY_LOCATION dstLoc{};
        dstLoc.pResource = fallbackTex_.Get();
        dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = staging.Get();
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint = fp;
        list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        const D3D12_RESOURCE_BARRIER b = barrierTransition(
            fallbackTex_.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        slot.staging.push_back(std::move(staging));
        return S_OK;
    }

    CachedTexture* ensureTexture(ID3D12Device* device,
                                 ID3D12GraphicsCommandList* list,
                                 SlotState& slot,
                                 const level_reticle::TextureIdentity& tex,
                                 HRESULT& hrOut) {
        hrOut = S_OK;
        const TexKey key{ tex.hash, tex.width, tex.height, tex.mipCount, tex.format };
        auto it = textures_.find(key);
        if (it != textures_.end()) {
            return &it->second;
        }
        const auto ltFmt = static_cast<level_texture::Format>(tex.format);
        const DXGI_FORMAT dxgi = toDxgi(ltFmt);
        if (dxgi == DXGI_FORMAT_UNKNOWN || tex.width == 0 || tex.height == 0 || tex.mipCount == 0) {
            hrOut = S_OK;
            return nullptr;
        }

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = tex.width;
        desc.Height = tex.height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = static_cast<UINT16>(tex.mipCount);
        desc.Format = dxgi;
        desc.SampleDesc.Count = 1;

        Microsoft::WRL::ComPtr<ID3D12Resource> res;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&res));
        if (FAILED(hr)) {
            hrOut = hr;
            return nullptr;
        }

        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> fps(tex.mipCount);
        std::vector<UINT> numRows(tex.mipCount);
        std::vector<UINT64> rowBytes(tex.mipCount);
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, tex.mipCount, 0,
            fps.data(), numRows.data(), rowBytes.data(), &totalBytes);

        Microsoft::WRL::ComPtr<ID3D12Resource> staging;
        hr = createUploadBuffer(device, totalBytes, &staging);
        if (FAILED(hr)) {
            hrOut = hr;
            return nullptr;
        }
        std::uint8_t* dst = nullptr;
        D3D12_RANGE none{ 0, 0 };
        hr = staging->Map(0, &none, reinterpret_cast<void**>(&dst));
        if (FAILED(hr)) {
            hrOut = hr;
            return nullptr;
        }

        const std::uint8_t* src = tex.ownedPixels->data();
        const std::size_t srcTotal = tex.ownedPixels->size();
        std::size_t srcOffset = 0;
        UINT mw = tex.width;
        UINT mh = tex.height;
        for (UINT mip = 0; mip < tex.mipCount; ++mip) {
            std::uint32_t tightRow = 0;
            std::uint32_t tightRows = 0;
            if (!level_texture::layout(ltFmt, mw, mh, tightRow, tightRows)) {
                staging->Unmap(0, nullptr);
                hrOut = E_INVALIDARG;
                return nullptr;
            }
            const std::size_t tightSlice =
                static_cast<std::size_t>(tightRow) * static_cast<std::size_t>(tightRows);
            if (srcOffset + tightSlice > srcTotal ||
                tightRow > rowBytes[mip] ||
                tightRows != numRows[mip]) {
                staging->Unmap(0, nullptr);
                hrOut = E_INVALIDARG;
                return nullptr;
            }
            std::uint8_t* dstMip = dst + fps[mip].Offset;
            for (std::uint32_t r = 0; r < tightRows; ++r) {
                std::memcpy(dstMip + static_cast<std::size_t>(r) * fps[mip].Footprint.RowPitch,
                            src + srcOffset + static_cast<std::size_t>(r) * tightRow,
                            tightRow);
            }
            srcOffset += tightSlice;
            mw = mw > 1u ? mw >> 1u : 1u;
            mh = mh > 1u ? mh >> 1u : 1u;
        }
        staging->Unmap(0, nullptr);

        for (UINT mip = 0; mip < tex.mipCount; ++mip) {
            D3D12_TEXTURE_COPY_LOCATION dstLoc{};
            dstLoc.pResource = res.Get();
            dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dstLoc.SubresourceIndex = mip;
            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = staging.Get();
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint = fps[mip];
            list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
        }

        const D3D12_RESOURCE_BARRIER b = barrierTransition(
            res.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        slot.staging.push_back(std::move(staging));

        CachedTexture entry{};
        entry.resource = std::move(res);
        entry.format = dxgi;
        entry.mipLevels = tex.mipCount;
        auto [inserted, _] = textures_.emplace(key, std::move(entry));
        return &inserted->second;
    }

    void emitDiag(const char* fmt, ...) {
        char buf[1024]{};
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(buf, sizeof(buf) - 1, fmt, args);
        va_end(args);
        if (n <= 0) {
            return;
        }
        const std::size_t len = std::min<std::size_t>(
            static_cast<std::size_t>(n), sizeof(buf) - 2);
        lastDiag_.assign(buf, len);
        buf[len] = '\n';
        buf[len + 1] = '\0';
        OutputDebugStringA(buf);
    }

    std::string lastDiag_;
    R4Reticle r4_;
    std::array<SlotState, Slots> slots_{};
    std::unordered_map<TexKey, CachedTexture, TexKeyHash> textures_{};
    Microsoft::WRL::ComPtr<ID3D12Resource> fallbackTex_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSig_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    DXGI_FORMAT psoFormat_ = DXGI_FORMAT_UNKNOWN;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pupilPso_;
    DXGI_FORMAT pupilPsoFormat_ = DXGI_FORMAT_UNKNOWN;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> lensLayerPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> lensDisplayPso_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
    UINT srvStride_ = 0;
    level_reticle::ThermalSightOmissions thermalSightOmissions_;
    bool hasDiagGen_ = false;
    std::uint32_t diagGen_ = 0;
    std::size_t lastLoggedDrawCount_ = 0;
    bool lastLoggedClamp_ = false;
    bool lastLoggedInside_ = false;
    bool lastLoggedPsoPupil_ = false;
};

} // namespace r5_reticle

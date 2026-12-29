#pragma once

#include "r5_sdr_output.h"

// r5_native_ui.h — native D3D12 flat UI display pass (N6 M4, A).
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library, plus the portable
// level_ui.h (B), the shared level_ui_shader.h (A), and r5_native_shader.h
// for strict SM5.0 reflection. Included by r5_device.cpp alone, never by
// shared engine interfaces. C++20, NOMINMAX, namespace r5::native.
// Links d3dcompiler.lib (D3DCompile) and d3d12.lib (root signature / PSO).
// Single render thread; no exceptions escape.
//
// One NativeUi renders portable level_ui::Frame packets directly onto the
// swap-chain output on native no-import only, normally after the world copy
// or blank clear. The sampled early-order diagnostic draws before the world
// copy. While the UI owns the output it stays RENDER_TARGET except for
// the brief COPY_SOURCE windows of the sampled readbacks. Both APIs draw
// in order over the full display viewport: no depth, no cull, scissor per
// draw, SDR UNORM RT, RGB straight SRC_ALPHA/INV_SRC_ALPHA ADD, alpha
// ONE/INV_SRC_ALPHA ADD. No exposure or transfer, no multiplying RGB by
// alpha in the shader.
//
// Digest rule: the actual draw order is recorded at each DrawInstanced
// into an ordered issued sequence, and Result.digest is FNV-1a 64 over
// that sequence using the frozen receipt LE-word layout (not a wholesale
// digest(frame) after the loop). Result.issued counts the recorded draws.
//
// Texture cache: immutable uploaded textures keyed by source pointer
// (shared ownership keeps the bytes alive, so pointer identity is
// collision-safe), capped at 256 entries and 256 MiB of logical base
// data; exceeding either fails closed. Movie images bypass the shared
// cache: each swap-chain-index slot keeps its own current movie versions
// (at most 8), replaced only after that slot retires. All slot resources
// (VB, readbacks, staging, movie versions) are fence-safe until the same
// swap-chain index is reused; the present() wait on the per-index fence
// retires them. Shared cache and pipeline release only at verified idle
// (unload/drain/reset). Upload heaps are CPU-write-only (empty read
// range); readback maps are read only after fence retirement. Never
// reads mapped uploads, never touches D3D11.
// Author: Muse Spark 1.3 (Meta, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_ui.h"
#include "../../Include/level_ui_cache.h"
#include "../../Include/level_ui_shader.h"
#include "r5_native_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

// Swap-chain-index slots. Must equal r5::kMaxBuffers; r5_device.cpp
// static_asserts the match after including this header.
inline constexpr unsigned kUiSlots = 8;

class NativeUi
{
public:
    NativeUi() = default;
    NativeUi(const NativeUi&) = delete;
    NativeUi& operator=(const NativeUi&) = delete;

    // Renders `frame` onto `output` in RENDER_TARGET state using
    // swap-chain-index `slot`. The early-order diagnostic starts with
    // opaque black so the same before/after pair still tests the draws.
    // Records texture uploads, the sampled before-copy, every draw in
    // frame order, and the sampled after-copy on the caller's open list;
    // `output` is left in RENDER_TARGET state. Fills out.issued/out.digest
    // synchronously (digest from the recorded issue sequence) and clears
    // out.before/out.after; sampled bytes arrive via finishSample() after
    // the caller waits the present fence. Fails closed (sticky poison) on
    // any invalid frame, image, cap overflow, device or list failure.
    HRESULT render(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        ID3D12Resource* output, unsigned slot, const level_ui::Frame& frame,
        level_ui::Result& out, bool clearForEarlyOrder = false)
    {
        try
        {
            out.issued = 0;
            out.digest = kFnvBasis;
            out.before.clear();
            out.after.clear();
            if (FAILED(broken_))
                return broken_;
            if (device == nullptr || list == nullptr || output == nullptr)
                return poison(E_POINTER);
            if (slot >= kUiSlots)
                return poison(E_INVALIDARG);
            if (!level_ui::validate(frame))
                return poison(E_INVALIDARG);
            const D3D12_RESOURCE_DESC outDesc = output->GetDesc();
            if (outDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                outDesc.Width != frame.width || outDesc.Height != frame.height ||
                outDesc.DepthOrArraySize != 1 || outDesc.MipLevels != 1 ||
                !isSdrOutputFormat(outDesc.Format) ||
                outDesc.SampleDesc.Count != 1 || outDesc.SampleDesc.Quality != 0)
            {
                return poison(E_INVALIDARG);
            }
            if (frame.draws.size() > kMaxDraws)
                return poison(E_INVALIDARG);
            UINT64 totalVertices = 0;
            for (const level_ui::Draw& draw : frame.draws)
            {
                totalVertices += draw.vertices.size();
                if (totalVertices > kMaxVertices)
                    return poison(E_INVALIDARG);
            }
            HRESULT hr = ensurePipeline(device, outDesc.Format);
            if (FAILED(hr))
                return hr;
            Slot& s = slots_[slot];
            // The present() per-index fence wait retires this slot before
            // reuse, so prior staging uploads and movie versions are
            // GPU-idle here. Drop both: a video snapshot that changes every
            // frame must never accumulate across frames on one slot.
            s.staging.clear();
            s.movies.clear();
            s.held.clear();
            // Textures whose image the CPU cache dropped or replaced retire
            // here; a slot still in flight holds its own reference.
            ++frame_;
            cache_.eraseIf([](const CacheEntry& entry) { return entry.source.expired(); });
            hr = ensureSlotHeaps(device, s);
            if (FAILED(hr))
                return hr;
            hr = ensureDummy(device, list);
            if (FAILED(hr))
                return hr;
            issued_.clear();
            try
            {
                issued_.reserve(frame.draws.size());
            }
            catch (...)
            {
                return poison(E_OUTOFMEMORY);
            }
            srvMap_.clear();
            hr = ensureVertexBuffer(device, list, frame, s);
            if (FAILED(hr))
                return hr;
            if (frame.sample)
            {
                hr = ensureReadbacks(device, s, outDesc);
                if (FAILED(hr))
                    return hr;
            }
            // Per-draw texture SRVs, deduplicated by source identity.
            srvCount_ = 0;
            srvMap_.clear();
            drawTextures_.clear();
            try
            {
                drawTextures_.reserve(frame.draws.size());
            }
            catch (...)
            {
                return poison(E_OUTOFMEMORY);
            }
            for (const level_ui::Draw& draw : frame.draws)
            {
                const bool reticle =
                    draw.role == level_ui::Role::Reticle;
                Microsoft::WRL::ComPtr<ID3D12Resource> texture;
                if (reticle)
                {
                    texture = dummy_;
                }
                else if (draw.role == level_ui::Role::Movie)
                {
                    hr = ensureMovie(device, list, draw.image, frame.sample, s, texture);
                    if (FAILED(hr))
                        return hr;
                }
                else
                {
                    hr = ensureTexture(device, list, draw.image, frame.sample, s, texture);
                    if (FAILED(hr))
                        return hr;
                }
                if (!texture)
                    return poison(E_FAIL);
                bool found = false;
                for (const auto& bound : srvMap_)
                {
                    if (bound.first == texture.Get())
                    {
                        found = true;
                        break;
                    }
                }
                try
                {
                    drawTextures_.push_back(texture.Get());
                }
                catch (...)
                {
                    return poison(E_OUTOFMEMORY);
                }
                if (!found)
                {
                    if (srvCount_ >= kSrvHeapSize)
                        return poison(E_OUTOFMEMORY);
                    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                    srv.Shader4ComponentMapping =
                        D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    srv.Texture2D.MostDetailedMip = 0;
                    srv.Texture2D.MipLevels = 1;
                    srv.Texture2D.PlaneSlice = 0;
                    D3D12_CPU_DESCRIPTOR_HANDLE cpu =
                        s.srvHeap->GetCPUDescriptorHandleForHeapStart();
                    cpu.ptr += static_cast<SIZE_T>(srvCount_) * s.srvStride;
                    device->CreateShaderResourceView(texture.Get(), &srv, cpu);
                    try
                    {
                        s.held.push_back(texture);
                        srvMap_.emplace_back(texture.Get(), srvCount_);
                    }
                    catch (...)
                    {
                        return poison(E_OUTOFMEMORY);
                    }
                    ++srvCount_;
                }
            }
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = outDesc.Format;
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            rtv.Texture2D.MipSlice = 0;
            rtv.Texture2D.PlaneSlice = 0;
            const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
                s.rtvHeap->GetCPUDescriptorHandleForHeapStart();
            device->CreateRenderTargetView(output, &rtv, rtvHandle);
            if (clearForEarlyOrder)
            {
                constexpr float black[] = { 0.0f, 0.0f, 0.0f, 1.0f };
                list->ClearRenderTargetView(rtvHandle, black, 0, nullptr);
            }
            if (frame.sample)
            {
                hr = copyOutput(device, list, output, s.beforeRb.Get(),
                    s.beforeFootprint);
                if (FAILED(hr))
                    return hr;
            }
            D3D12_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(frame.width);
            viewport.Height = static_cast<float>(frame.height);
            viewport.MaxDepth = 1.0f;
            D3D12_RECT full{};
            full.right = static_cast<LONG>(frame.width);
            full.bottom = static_cast<LONG>(frame.height);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &full);
            list->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
            ID3D12DescriptorHeap* heaps[] = { s.srvHeap.Get() };
            list->SetDescriptorHeaps(1, heaps);
            list->SetGraphicsRootSignature(rootSig_.Get());
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->SetPipelineState(psoTri_.Get());
            bool lines = false;
            if (s.vb)
            {
                // Empty frames (including empty sampled frames) carry no
                // VB and issue no draws; skip the bind, keep the readbacks.
                D3D12_VERTEX_BUFFER_VIEW vbView{};
                vbView.BufferLocation = s.vb->GetGPUVirtualAddress();
                vbView.SizeInBytes = static_cast<UINT>(s.vbBytes);
                vbView.StrideInBytes = static_cast<UINT>(sizeof(level_ui::Vertex));
                list->IASetVertexBuffers(0, 1, &vbView);
            }
            UINT startVertex = 0;
            const float invW = 1.0f / static_cast<float>(frame.width);
            const float invH = 1.0f / static_cast<float>(frame.height);
            for (size_t i = 0; i < frame.draws.size(); ++i)
            {
                const level_ui::Draw& draw = frame.draws[i];
                if (i > std::numeric_limits<UINT>::max() ||
                    draw.vertices.size() > std::numeric_limits<UINT>::max() ||
                    static_cast<UINT64>(startVertex) + draw.vertices.size() >
                        std::numeric_limits<UINT>::max())
                {
                    return poison(E_INVALIDARG);
                }
                const bool wantLines =
                    draw.role == level_ui::Role::Reticle;
                if (wantLines != lines)
                {
                    lines = wantLines;
                    list->IASetPrimitiveTopology(lines
                        ? D3D_PRIMITIVE_TOPOLOGY_LINELIST
                        : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                    list->SetPipelineState(lines ? psoLine_.Get() : psoTri_.Get());
                }
                std::uint32_t invBitsW = 0;
                std::uint32_t invBitsH = 0;
                std::memcpy(&invBitsW, &invW, sizeof invBitsW);
                std::memcpy(&invBitsH, &invH, sizeof invBitsH);
                const UINT rootValues[4] = {
                    invBitsW, invBitsH,
                    static_cast<std::uint32_t>(draw.role), 0u,
                };
                list->SetGraphicsRoot32BitConstants(0, 4, rootValues, 0);
                const D3D12_RECT scissor{
                    draw.clip[0], draw.clip[1], draw.clip[2], draw.clip[3] };
                list->RSSetScissorRects(1, &scissor);
                list->SetGraphicsRootDescriptorTable(1,
                    srvGpuFor(s, drawTextures_[i]));
                // Zero-area clip is a legal draw that writes nothing;
                // issuing it only earns debug ID695. The issued-order
                // receipt below still records it.
                if (scissor.right > scissor.left &&
                    scissor.bottom > scissor.top)
                    list->DrawInstanced(
                        static_cast<UINT>(draw.vertices.size()),
                        1, startVertex, 0);
                // Record the actual draw order at issue time; the result
                // digest is computed from this sequence below.
                try
                {
                    issued_.push_back(static_cast<std::uint32_t>(i));
                }
                catch (...)
                {
                    return poison(E_OUTOFMEMORY);
                }
                startVertex += static_cast<UINT>(draw.vertices.size());
            }
            if (frame.sample)
            {
                hr = copyOutput(device, list, output, s.afterRb.Get(),
                    s.afterFootprint);
                if (FAILED(hr))
                    return hr;
            }
            out.issued = static_cast<std::uint32_t>(issued_.size());
            out.digest = digestIssued(frame);
            s.sampled = frame.sample;
            s.width = frame.width;
            s.height = frame.height;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return poison(E_OUTOFMEMORY);
        }
        catch (...)
        {
            return poison(E_FAIL);
        }
    }

    // Copies the sampled before/after pair into `before`/`after` as
    // top-down raw RGBA8 row-major width * height * 4. Call only after the
    // caller waited the present fence for `slot`; consumes the sample
    // once (a second call fails closed).
    HRESULT finishSample(unsigned slot, std::uint32_t width, std::uint32_t height,
        std::vector<std::uint8_t>& before, std::vector<std::uint8_t>& after)
    {
        try
        {
            before.clear();
            after.clear();
            if (FAILED(broken_))
                return broken_;
            if (slot >= kUiSlots || width == 0 || height == 0)
                return poison(E_INVALIDARG);
            Slot& s = slots_[slot];
            if (!s.sampled || s.width != width || s.height != height)
                return poison(R5_UNEXPECTED);
            if (!s.beforeRb || !s.afterRb || !s.beforeCpu || !s.afterCpu)
                return poison(R5_UNEXPECTED);
            s.sampled = false;
            const UINT64 tightRow = static_cast<UINT64>(width) * 4;
            if (tightRow > std::numeric_limits<std::size_t>::max() / height)
                return poison(E_INVALIDARG);
            const std::size_t bytes = static_cast<std::size_t>(tightRow * height);
            try
            {
                before.resize(bytes);
                after.resize(bytes);
            }
            catch (...)
            {
                return poison(E_OUTOFMEMORY);
            }
            copyTight(before.data(), s.beforeCpu, s.beforeFootprint.Footprint,
                width, height);
            copyTight(after.data(), s.afterCpu, s.afterFootprint.Footprint,
                width, height);
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return poison(E_OUTOFMEMORY);
        }
        catch (...)
        {
            return poison(E_FAIL);
        }
    }

    // Releases per-slot transients (VB, readbacks, movie versions, staging)
    // at verified queue idle; keeps heaps, pipeline and texture cache.
    // Call only after the caller waited the whole direct queue idle.
    HRESULT drain()
    {
        try
        {
            // Release unconditionally: teardown at verified idle must not
            // leak even after a sticky failure; the status still reports it.
            for (Slot& s : slots_)
                releaseSlotTransients(s);
            drawTextures_.clear();
            srvMap_.clear();
            issued_.clear();
            if (FAILED(broken_))
                return broken_;
            return S_OK;
        }
        catch (...)
        {
            return poison(E_FAIL);
        }
    }

    // Releases the texture cache, every slot and the white dummy at
    // verified queue idle (level unload). Keeps the compiled pipeline.
    HRESULT unloadIdle()
    {
        try
        {
            // Same unconditional-release rule as drain(): idle teardown
            // frees everything except the compiled pipeline.
            for (Slot& s : slots_)
                releaseSlotTransients(s);
            drawTextures_.clear();
            srvMap_.clear();
            issued_.clear();
            cache_.clear();
            for (Slot& s : slots_)
            {
                s.srvHeap.Reset();
                s.rtvHeap.Reset();
                s.srvStride = 0;
            }
            dummy_.Reset();
            dummyStaging_.clear();
            dummyDone_ = false;
            if (FAILED(broken_))
                return broken_;
            return S_OK;
        }
        catch (...)
        {
            return poison(E_FAIL);
        }
    }

    // Full teardown: releases everything including the pipeline; clears
    // the sticky failure. Call after GPU idle only.
    void reset()
    {
        try
        {
            unloadIdle();
        }
        catch (...)
        {
        }
        rootSig_.Reset();
        psoTri_.Reset();
        psoLine_.Reset();
        vs_.Reset();
        ps_.Reset();
        pipelineFormat_ = DXGI_FORMAT_UNKNOWN;
        broken_ = S_OK;
    }

    HRESULT failure() const { return broken_; }

private:
    inline static constexpr UINT64 kFnvBasis = 0xcbf29ce484222325ULL;
    inline static constexpr UINT64 kFnvPrime = 1099511628211ULL;
    inline static constexpr UINT kMaxDraws = 4096;
    inline static constexpr UINT64 kMaxVertices = 262144;
    inline static constexpr UINT kMaxTextures = level_ui::kMaxCachedTextures;
    inline static constexpr UINT64 kMaxCacheBytes = level_ui::kMaxCachedTextureBytes;
    inline static constexpr UINT64 kMaxImageBytes = 128ULL * 1024ULL * 1024ULL;
    inline static constexpr UINT kMaxImageDimension = 16384;
    inline static constexpr UINT kSrvHeapSize = kMaxTextures + 16; // cached + 8 movies + dummy + margin
    inline static constexpr UINT kMaxMoviesPerSlot = 8;

    // b0 is 4 inline root DWORDs (invSize x/y bits, role, pad): 16 bytes
    // matching the reflected UiConstants cbuffer on both stages.
    static_assert(sizeof(level_ui::Vertex) == 20, "UI vertex must stay 20 bytes");
    static_assert(offsetof(level_ui::Vertex, x) == 0, "POSITION0 must sit at 0");
    static_assert(offsetof(level_ui::Vertex, color) == 8, "COLOR0 must sit at 8");
    static_assert(offsetof(level_ui::Vertex, u) == 12, "TEXCOORD0 must sit at 12");

    // The CPU cache owns the image; this entry only watches it, so that cache
    // can drop it (M4 A7). The key is not reused while the watch exists.
    struct CacheEntry
    {
        std::weak_ptr<const level_ui::Image> source;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t frame = 0; // last frame that bound it
    };

    struct MovieEntry
    {
        const level_ui::Image* key = nullptr;
        std::shared_ptr<const level_ui::Image> keep;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        UINT64 vbBytes = 0;
        Microsoft::WRL::ComPtr<ID3D12Resource> beforeRb;
        Microsoft::WRL::ComPtr<ID3D12Resource> afterRb;
        BYTE* beforeCpu = nullptr;
        BYTE* afterCpu = nullptr;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT beforeFootprint{};
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT afterFootprint{};
        std::vector<MovieEntry> movies;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> staging;
        // Every texture this slot's list binds, until the slot is reused.
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> held;
        UINT srvStride = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        bool sampled = false;
    };

    HRESULT poison(HRESULT hr)
    {
        if (SUCCEEDED(broken_) && FAILED(hr))
            broken_ = hr;
        return FAILED(hr) ? hr : broken_;
    }

    static void releaseSlotTransients(Slot& s)
    {
        if (s.beforeCpu)
        {
            if (s.beforeRb)
                s.beforeRb->Unmap(0, nullptr);
            s.beforeCpu = nullptr;
        }
        if (s.afterCpu)
        {
            if (s.afterRb)
                s.afterRb->Unmap(0, nullptr);
            s.afterCpu = nullptr;
        }
        s.beforeRb.Reset();
        s.afterRb.Reset();
        s.beforeFootprint = {};
        s.afterFootprint = {};
        s.vb.Reset();
        s.vbBytes = 0;
        s.movies.clear();
        s.staging.clear();
        s.held.clear();
        s.width = 0;
        s.height = 0;
        s.sampled = false;
    }

    HRESULT ensurePipeline(ID3D12Device* device, DXGI_FORMAT outputFormat)
    {
        // The swap format is fixed until device teardown.
        if (pipelineFormat_ != DXGI_FORMAT_UNKNOWN)
            return pipelineFormat_ == outputFormat ? S_OK : poison(E_INVALIDARG);
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_ui::source, sizeof(level_ui::source) - 1,
            "level_ui_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return poison(FAILED(hr) ? hr : E_FAIL);
        errors.Reset();
        hr = r5_shader::compile(level_ui::source, sizeof(level_ui::source) - 1,
            "level_ui_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &ps_, &errors);
        if (FAILED(hr) || !ps_ || ps_->GetBufferSize() == 0)
            return poison(FAILED(hr) ? hr : E_FAIL);
        // Reflect both stages: one shared b0 (UiConstants, 16 bytes) plus
        // the pixel-only Texture2D t0 and sampler s0. Register bindings
        // (b0/t0/s0) are the contract; variable names are informational.
        ShaderInfo vsInfo;
        hr = reflectShader(vs_->GetBufferPointer(), vs_->GetBufferSize(),
            static_cast<UINT>(ShaderStage::Vertex), vsInfo);
        if (FAILED(hr))
            return poison(hr);
        const std::vector<ShaderBinding> vsWant = {
            { "UiConstants", D3D_SIT_CBUFFER, 0, 1, 0, 16 },
        };
        hr = validateBindings(vsInfo, vsWant);
        if (FAILED(hr))
            return poison(hr);
        ShaderInfo psInfo;
        hr = reflectShader(ps_->GetBufferPointer(), ps_->GetBufferSize(),
            static_cast<UINT>(ShaderStage::Pixel), psInfo);
        if (FAILED(hr))
            return poison(hr);
        const std::vector<ShaderBinding> psWant = {
            { "UiConstants", D3D_SIT_CBUFFER, 0, 1, 0, 16 },
            { "t0", D3D_SIT_TEXTURE, 0, 1, D3D_SRV_DIMENSION_TEXTURE2D, 0 },
            { "s0", D3D_SIT_SAMPLER, 0, 1, 0, 0 },
        };
        hr = validateBindings(psInfo, psWant);
        if (FAILED(hr))
            return poison(hr);
        if (vsWant[0].name != psWant[0].name || vsWant[0].bytes != psWant[0].bytes)
            return poison(E_FAIL); // one inline root b0 serves both stages
        try
        {
            D3D12_DESCRIPTOR_RANGE srvRange{};
            srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRange.NumDescriptors = 1;
            srvRange.BaseShaderRegister = 0;
            srvRange.RegisterSpace = 0;
            srvRange.OffsetInDescriptorsFromTableStart = 0;
            D3D12_ROOT_PARAMETER params[2]{};
            // b0 as 4 inline DWORDs: each SetGraphicsRoot32BitConstants
            // call is captured in the command stream at record time, so
            // per-draw roles can never race like a shared CBV upload would.
            // The shader still declares cbuffer UiConstants : register(b0).
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[0].Constants.ShaderRegister = 0;
            params[0].Constants.RegisterSpace = 0;
            params[0].Constants.Num32BitValues = 4;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].DescriptorTable.NumDescriptorRanges = 1;
            params[1].DescriptorTable.pDescriptorRanges = &srvRange;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_STATIC_SAMPLER_DESC sampler{};
            sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.MipLODBias = 0.0f;
            sampler.MaxAnisotropy = 1;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
            sampler.MinLOD = 0.0f; // mip 0: UI textures carry one mip
            sampler.MaxLOD = 0.0f;
            sampler.ShaderRegister = 0;
            sampler.RegisterSpace = 0;
            sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_ROOT_SIGNATURE_DESC rsDesc{};
            rsDesc.NumParameters = 2;
            rsDesc.pParameters = params;
            rsDesc.NumStaticSamplers = 1;
            rsDesc.pStaticSamplers = &sampler;
            rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> rsErrors;
            hr = D3D12SerializeRootSignature(&rsDesc,
                D3D_ROOT_SIGNATURE_VERSION_1, &blob, &rsErrors);
            if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
                return poison(FAILED(hr) ? hr : E_FAIL);
            hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
                blob->GetBufferSize(), IID_PPV_ARGS(&rootSig_));
            if (FAILED(hr) || !rootSig_)
            {
                const HRESULT removed = device->GetDeviceRemovedReason();
                return poison(FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL));
            }
            hr = makePso(device, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, outputFormat, &psoTri_);
            if (FAILED(hr))
                return hr;
            hr = makePso(device, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, outputFormat, &psoLine_);
            if (FAILED(hr))
                return hr;
        }
        catch (const std::bad_alloc&)
        {
            return poison(E_OUTOFMEMORY);
        }
        catch (...)
        {
            return poison(E_FAIL);
        }
        pipelineFormat_ = outputFormat;
        return S_OK;
    }

    HRESULT makePso(ID3D12Device* device, D3D12_PRIMITIVE_TOPOLOGY_TYPE topology,
        DXGI_FORMAT outputFormat, ID3D12PipelineState** out)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 8,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = rootSig_.Get();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 3;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
            target.BlendEnable = TRUE; // straight alpha, in order
            target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOpEnable = FALSE;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilEnable = FALSE;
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
        desc.PrimitiveTopologyType = topology;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = outputFormat;
        desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
        const HRESULT hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&pso));
        if (FAILED(hr) || !pso)
        {
            const HRESULT removed = device->GetDeviceRemovedReason();
            return poison(FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL));
        }
        *out = pso.Detach();
        return S_OK;
    }

    HRESULT ensureSlotHeaps(ID3D12Device* device, Slot& s)
    {
        if (!s.srvHeap)
        {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heap.NumDescriptors = kSrvHeapSize;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            HRESULT hr = device->CreateDescriptorHeap(&heap,
                IID_PPV_ARGS(&s.srvHeap));
            if (FAILED(hr) || !s.srvHeap)
                return poison(FAILED(hr) ? hr : E_FAIL);
            s.srvStride = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (s.srvStride == 0)
                return poison(E_FAIL);
        }
        if (!s.rtvHeap)
        {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            heap.NumDescriptors = 1;
            HRESULT hr = device->CreateDescriptorHeap(&heap,
                IID_PPV_ARGS(&s.rtvHeap));
            if (FAILED(hr) || !s.rtvHeap)
                return poison(FAILED(hr) ? hr : E_FAIL);
        }
        return S_OK;
    }

    HRESULT ensureDummy(ID3D12Device* device, ID3D12GraphicsCommandList* list)
    {
        if (dummyDone_)
            return dummy_ ? S_OK : poison(R5_UNEXPECTED);
        const std::uint8_t white[4] = { 255, 255, 255, 255 };
        Slot dummySlot{};
        HRESULT hr = uploadTexture(device, list, 1, 1, white, sizeof white,
            dummy_, dummySlot);
        if (FAILED(hr))
            return hr;
        // The staging upload belongs to no index slot; it retires with this
        // very list, so keep it alive on the shared cache lifetime instead.
        // Move it into slot 0 staging is wrong (fence mismatch); hold it in
        // a dedicated member until the next verified idle release.
        dummyStaging_ = std::move(dummySlot.staging);
        dummyDone_ = true;
        return S_OK;
    }

    // Mirrors level_ui::validImage exactly: dims, exact length, nonzero
    // hash on every frame, hash recompute on sampled frames only.
    static HRESULT checkImage(const level_ui::Image& image, bool sample, UINT64& bytes)
    {
        bytes = 0;
        if (image.width == 0 || image.height == 0 ||
            image.width > kMaxImageDimension || image.height > kMaxImageDimension)
        {
            return E_INVALIDARG;
        }
        const UINT64 size = static_cast<UINT64>(image.width) * image.height * 4;
        if (size == 0 || size > kMaxImageBytes ||
            size > static_cast<UINT64>((std::numeric_limits<std::size_t>::max)()))
        {
            return E_INVALIDARG;
        }
        if (image.rgba.size() != static_cast<std::size_t>(size))
            return E_INVALIDARG;
        if (image.hash == 0)
            return E_INVALIDARG;
        if (sample &&
            level_ui::hashBytes(image.rgba.data(), image.rgba.size()) != image.hash)
            return E_INVALIDARG;
        bytes = size;
        return S_OK;
    }

    HRESULT uploadTexture(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        std::uint32_t width, std::uint32_t height, const std::uint8_t* rgba,
        std::size_t size, Microsoft::WRL::ComPtr<ID3D12Resource>& out,
        Slot& stagingSlot)
    {
        out.Reset();
        if (width == 0 || height == 0 || rgba == nullptr)
            return poison(E_INVALIDARG);
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 transferBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr,
            nullptr, &transferBytes);
        if (transferBytes == 0 ||
            transferBytes > static_cast<UINT64>((std::numeric_limits<SIZE_T>::max)()) ||
            footprint.Footprint.Width != width || footprint.Footprint.Height != height ||
            footprint.Footprint.Depth != 1 ||
            footprint.Footprint.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
        {
            return poison(E_FAIL);
        }
        const UINT64 tightRow = static_cast<UINT64>(width) * 4;
        if (footprint.Footprint.RowPitch < tightRow ||
            (footprint.Footprint.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
        {
            return poison(E_FAIL);
        }
        if (footprint.Offset > transferBytes ||
            tightRow > transferBytes - footprint.Offset ||
            height > (transferBytes - footprint.Offset) / tightRow)
        {
            return poison(E_FAIL);
        }
        D3D12_HEAP_PROPERTIES defaultHeap{};
        defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        HRESULT hr = device->CreateCommittedResource(&defaultHeap,
            D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr, IID_PPV_ARGS(&texture));
        if (FAILED(hr) || !texture)
            return poison(FAILED(hr) ? hr : E_FAIL);
        D3D12_HEAP_PROPERTIES uploadHeap{};
        uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC bufDesc{};
        bufDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufDesc.Width = transferBytes;
        bufDesc.Height = 1;
        bufDesc.DepthOrArraySize = 1;
        bufDesc.MipLevels = 1;
        bufDesc.Format = DXGI_FORMAT_UNKNOWN;
        bufDesc.SampleDesc.Count = 1;
        bufDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Microsoft::WRL::ComPtr<ID3D12Resource> upload;
        hr = device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE,
            &bufDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&upload));
        if (FAILED(hr) || !upload)
            return poison(FAILED(hr) ? hr : E_FAIL);
        const D3D12_RANGE noRead{ 0, 0 };
        void* cpu = nullptr;
        hr = upload->Map(0, &noRead, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return poison(FAILED(hr) ? hr : E_FAIL);
        BYTE* dst = static_cast<BYTE*>(cpu);
        for (std::uint32_t y = 0; y < height; ++y)
        {
            std::memcpy(dst + static_cast<SIZE_T>(y) * footprint.Footprint.RowPitch,
                rgba + static_cast<std::size_t>(y) * tightRow,
                static_cast<std::size_t>(tightRow));
        }
        const D3D12_RANGE wrote{ 0, static_cast<SIZE_T>(transferBytes) };
        upload->Unmap(0, &wrote);
        D3D12_TEXTURE_COPY_LOCATION copyDst{};
        copyDst.pResource = texture.Get();
        copyDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        copyDst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION copySrc{};
        copySrc.pResource = upload.Get();
        copySrc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        copySrc.PlacedFootprint = footprint;
        list->CopyTextureRegion(&copyDst, 0, 0, 0, &copySrc, nullptr);
        const D3D12_RESOURCE_BARRIER ready = transition(texture.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &ready);
        try
        {
            stagingSlot.staging.push_back(upload);
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        out = texture;
        return S_OK;
    }

    HRESULT ensureTexture(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const std::shared_ptr<const level_ui::Image>& image, bool sample, Slot& s,
        Microsoft::WRL::ComPtr<ID3D12Resource>& out)
    {
        out.Reset();
        if (!image)
            return poison(E_INVALIDARG);
        if (CacheEntry* entry = cache_.find(image.get()); entry && !entry->source.expired())
        {
            if (entry->width != image->width || entry->height != image->height ||
                !entry->resource)
            {
                return poison(E_FAIL); // immutable: must never differ
            }
            entry->frame = frame_;
            out = entry->resource;
            return S_OK;
        }
        UINT64 bytes = 0;
        HRESULT hr = checkImage(*image, sample, bytes);
        if (FAILED(hr))
            return poison(hr);
        // Only a single frame that binds more than the whole budget stops here.
        if (!cache_.reserve(1, bytes,
                [this](const CacheEntry& entry) { return entry.frame != frame_; }))
            return poison(E_OUTOFMEMORY);
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        hr = uploadTexture(device, list, image->width, image->height,
            image->rgba.data(), image->rgba.size(), texture, s);
        if (FAILED(hr))
            return hr;
        try
        {
            CacheEntry entry;
            entry.source = image;
            entry.resource = texture;
            entry.width = image->width;
            entry.height = image->height;
            entry.frame = frame_;
            cache_.insert(image.get(), std::move(entry), bytes);
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        out = texture;
        return S_OK;
    }
    HRESULT ensureMovie(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const std::shared_ptr<const level_ui::Image>& image, bool sample, Slot& s,
        Microsoft::WRL::ComPtr<ID3D12Resource>& out)
    {
        out.Reset();
        if (!image)
            return poison(E_INVALIDARG);
        for (const MovieEntry& movie : s.movies)
        {
            if (movie.key == image.get())
            {
                if (movie.width != image->width || movie.height != image->height ||
                    !movie.resource)
                {
                    return poison(E_FAIL); // immutable: must never differ
                }
                out = movie.resource;
                return S_OK;
            }
        }
        UINT64 bytes = 0;
        HRESULT hr = checkImage(*image, sample, bytes);
        if (FAILED(hr))
            return poison(hr);
        if (s.movies.size() >= kMaxMoviesPerSlot)
            return poison(E_OUTOFMEMORY); // pathological: fail closed, never evict live
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        hr = uploadTexture(device, list, image->width, image->height,
            image->rgba.data(), image->rgba.size(), texture, s);
        if (FAILED(hr))
            return hr;
        try
        {
            MovieEntry movie;
            movie.key = image.get();
            movie.keep = image;
            movie.resource = texture;
            movie.width = image->width;
            movie.height = image->height;
            s.movies.push_back(std::move(movie));
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        out = texture;
        return S_OK;
    }

    HRESULT ensureVertexBuffer(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, const level_ui::Frame& frame, Slot& s)
    {
        UINT64 totalVertices = 0;
        for (const level_ui::Draw& draw : frame.draws)
        {
            totalVertices += draw.vertices.size();
            if (totalVertices > kMaxVertices)
                return poison(E_INVALIDARG);
        }
        // Empty frames carry no VB; the draw loop below then issues nothing.
        if (frame.draws.empty() || totalVertices == 0)
        {
            s.vb.Reset();
            s.vbBytes = 0;
            return S_OK;
        }
        if (totalVertices > static_cast<UINT64>((std::numeric_limits<SIZE_T>::max)()) /
                sizeof(level_ui::Vertex))
        {
            return poison(E_INVALIDARG);
        }
        const UINT64 bytes = totalVertices * sizeof(level_ui::Vertex);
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
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&vb));
        if (FAILED(hr) || !vb)
            return poison(FAILED(hr) ? hr : E_FAIL);
        // CPU-write-only: empty read range, never read back.
        const D3D12_RANGE noRead{ 0, 0 };
        void* cpu = nullptr;
        hr = vb->Map(0, &noRead, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return poison(FAILED(hr) ? hr : E_FAIL);
        BYTE* dst = static_cast<BYTE*>(cpu);
        for (const level_ui::Draw& draw : frame.draws)
        {
            if (!draw.vertices.empty())
            {
                std::memcpy(dst, draw.vertices.data(),
                    draw.vertices.size() * sizeof(level_ui::Vertex));
                dst += draw.vertices.size() * sizeof(level_ui::Vertex);
            }
        }
        const D3D12_RANGE wrote{ 0, static_cast<SIZE_T>(bytes) };
        vb->Unmap(0, &wrote);
        // Slot retired before reuse: the previous VB is GPU-idle here.
        s.vb = vb;
        s.vbBytes = bytes;
        (void)list;
        return S_OK;
    }

    HRESULT ensureReadbacks(ID3D12Device* device, Slot& s,
        const D3D12_RESOURCE_DESC& desc)
    {
        if (s.width == desc.Width && s.height == desc.Height &&
            s.beforeFootprint.Footprint.Format == desc.Format &&
            s.beforeRb && s.afterRb && s.beforeCpu && s.afterCpu)
        {
            return S_OK;
        }
        // Dims changed (or first sample): the slot retired before reuse,
        // so the old persistently mapped readbacks are GPU-idle.
        releaseReadbacks(s);
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 transferBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr,
            nullptr, &transferBytes);
        if (transferBytes == 0 ||
            transferBytes > static_cast<UINT64>((std::numeric_limits<SIZE_T>::max)()) ||
            footprint.Footprint.Width != desc.Width || footprint.Footprint.Height != desc.Height ||
            footprint.Footprint.Depth != 1 || footprint.Footprint.Format != desc.Format)
        {
            return poison(E_FAIL);
        }
        HRESULT hr = makeReadback(device, footprint, transferBytes,
            s.beforeRb, s.beforeCpu);
        if (FAILED(hr))
            return hr;
        hr = makeReadback(device, footprint, transferBytes,
            s.afterRb, s.afterCpu);
        if (FAILED(hr))
        {
            releaseReadbacks(s);
            return hr;
        }
        s.beforeFootprint = footprint;
        s.afterFootprint = footprint;
        s.width = static_cast<std::uint32_t>(desc.Width);
        s.height = desc.Height;
        return S_OK;
    }

    HRESULT makeReadback(ID3D12Device* device,
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, UINT64 bytes,
        Microsoft::WRL::ComPtr<ID3D12Resource>& out, BYTE*& cpuOut)
    {
        out.Reset();
        cpuOut = nullptr;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&out));
        if (FAILED(hr) || !out)
            return poison(FAILED(hr) ? hr : E_FAIL);
        // Persistently mapped; read only after the slot's fence retires.
        const D3D12_RANGE read{ 0, static_cast<SIZE_T>(bytes) };
        void* cpu = nullptr;
        hr = out->Map(0, &read, &cpu);
        if (FAILED(hr) || cpu == nullptr)
        {
            out.Reset();
            return poison(FAILED(hr) ? hr : E_FAIL);
        }
        cpuOut = static_cast<BYTE*>(cpu);
        (void)footprint;
        return S_OK;
    }

    static void releaseReadbacks(Slot& s)
    {
        if (s.beforeCpu)
        {
            if (s.beforeRb)
                s.beforeRb->Unmap(0, nullptr);
            s.beforeCpu = nullptr;
        }
        if (s.afterCpu)
        {
            if (s.afterRb)
                s.afterRb->Unmap(0, nullptr);
            s.afterCpu = nullptr;
        }
        s.beforeRb.Reset();
        s.afterRb.Reset();
        s.beforeFootprint = {};
        s.afterFootprint = {};
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    HRESULT copyOutput(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        ID3D12Resource* output, ID3D12Resource* readback,
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint)
    {
        if (!output || !readback)
            return poison(R5_UNEXPECTED);
        (void)device;
        const D3D12_RESOURCE_BARRIER toCopy = transition(output,
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &toCopy);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = output;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        // Restore RENDER_TARGET: the output stays writable up to Present.
        const D3D12_RESOURCE_BARRIER toRt = transition(output,
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &toRt);
        return S_OK;
    }

    static void copyTight(std::uint8_t* dst, const BYTE* cpu,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint,
        std::uint32_t width, std::uint32_t height)
    {
        const std::size_t tightRow = static_cast<std::size_t>(width) * 4;
        for (std::uint32_t y = 0; y < height; ++y)
        {
            copySdrRowToRgba(dst + static_cast<std::size_t>(y) * tightRow,
                cpu + static_cast<std::size_t>(y) * footprint.RowPitch,
                tightRow, footprint.Format);
        }
    }

    D3D12_GPU_DESCRIPTOR_HANDLE srvGpuFor(const Slot& s,
        ID3D12Resource* texture) const
    {
        D3D12_GPU_DESCRIPTOR_HANDLE gpu =
            s.srvHeap->GetGPUDescriptorHandleForHeapStart();
        for (const auto& bound : srvMap_)
        {
            if (bound.first == texture)
            {
                gpu.ptr += static_cast<UINT64>(bound.second) * s.srvStride;
                return gpu;
            }
        }
        return gpu; // unreachable: every draw texture was bound above
    }

    static void fnvAdd(UINT64& h, const void* data, std::size_t size)
    {
        const std::uint8_t* bytes = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i)
        {
            h ^= bytes[i];
            h *= kFnvPrime;
        }
    }

    static void fnvAdd32(UINT64& h, std::uint32_t v)
    {
        const std::uint8_t le[4] = {
            static_cast<std::uint8_t>(v & 0xffu),
            static_cast<std::uint8_t>((v >> 8) & 0xffu),
            static_cast<std::uint8_t>((v >> 16) & 0xffu),
            static_cast<std::uint8_t>((v >> 24) & 0xffu),
        };
        fnvAdd(h, le, sizeof le);
    }

    static void fnvAddFloat(UINT64& h, float v)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        fnvAdd32(h, bits);
    }

    // Digest over the recorded issue sequence (not the frame vector): the
    // frozen 14-word LE header per issued draw, then 5 LE words per issued
    // vertex (x, y, color, u, v bit-exact). Empty sequence digests to the
    // FNV basis, matching the empty-frame receipt.
    UINT64 digestIssued(const level_ui::Frame& frame) const
    {
        UINT64 h = kFnvBasis;
        for (std::uint32_t ordinal : issued_)
        {
            if (ordinal >= frame.draws.size())
                continue; // cannot happen: indices recorded at issue time
            const level_ui::Draw& draw = frame.draws[ordinal];
            const bool reticle = draw.role == level_ui::Role::Reticle;
            fnvAdd32(h, ordinal);
            fnvAdd32(h, static_cast<std::uint32_t>(draw.role));
            fnvAdd32(h, draw.shadow ? 1u : 0u);
            for (int c = 0; c < 4; ++c)
            {
                std::uint32_t bits = 0;
                std::memcpy(&bits, &draw.clip[c], sizeof bits);
                fnvAdd32(h, bits);
            }
            const UINT64 nameHash = reticle ? 0ULL :
                level_ui::hashBytes(draw.name.data(), draw.name.size());
            fnvAdd32(h, static_cast<std::uint32_t>(nameHash & 0xffffffffULL));
            fnvAdd32(h, static_cast<std::uint32_t>(nameHash >> 32));
            const bool hasImage = !reticle && draw.image;
            fnvAdd32(h, hasImage ? draw.image->width : 0u);
            fnvAdd32(h, hasImage ? draw.image->height : 0u);
            const UINT64 imageHash = hasImage ? draw.image->hash : 0ULL;
            fnvAdd32(h, static_cast<std::uint32_t>(imageHash & 0xffffffffULL));
            fnvAdd32(h, static_cast<std::uint32_t>(imageHash >> 32));
            if (draw.vertices.size() > (std::numeric_limits<std::uint32_t>::max)())
                continue; // cannot happen: validated before issuing
            fnvAdd32(h, static_cast<std::uint32_t>(draw.vertices.size()));
            for (const level_ui::Vertex& v : draw.vertices)
            {
                fnvAddFloat(h, v.x);
                fnvAddFloat(h, v.y);
                fnvAdd32(h, v.color);
                fnvAddFloat(h, v.u);
                fnvAddFloat(h, v.v);
            }
        }
        return h;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSig_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoTri_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoLine_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3D12Resource> dummy_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> dummyStaging_;
    level_ui_cache::Cache<const level_ui::Image*, CacheEntry> cache_{kMaxTextures, kMaxCacheBytes};
    std::uint64_t frame_ = 0;
    Slot slots_[kUiSlots]{};
    std::vector<std::uint32_t> issued_;
    std::vector<std::pair<ID3D12Resource*, UINT>> srvMap_;
    std::vector<ID3D12Resource*> drawTextures_;
    UINT srvCount_ = 0;
    DXGI_FORMAT pipelineFormat_ = DXGI_FORMAT_UNKNOWN;
    bool dummyDone_ = false;
    HRESULT broken_ = S_OK;
};

} // namespace r5::native

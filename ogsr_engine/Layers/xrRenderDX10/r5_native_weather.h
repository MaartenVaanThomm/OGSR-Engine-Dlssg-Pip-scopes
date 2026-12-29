#pragma once

// r5_native_weather.h — N7 M1 native weather pass (Worker A).
//
// Author: Muse Spark 1.3 (T3 Code harness).
// N7 M4 water sky accessor by DeepSeek V4.1 Flash (OpenCode Go).
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library, plus the real weather,
// shader and light-target headers (level_weather.h,
// level_weather_shader.h). C++20, NOMINMAX, namespace r5::native.
// CPU-recorded D3D12 work only; no waits, no CPU or GPU readbacks here
// beyond the caller's fenced read(), no exceptions escape.
//
// One WeatherPass is owned per view alongside that view's LightTargets
// (L adds one instance plus one Upload per Target). The caller invokes
// record() on an active validated level_weather::Stream, independently
// per retired frame slot AND view. The caller owns the extent (taken
// from the scratch/scene textures), retirement, and the per-slot-per-view
// Upload lifetime and resizing. All resources start and end in
// D3D12_RESOURCE_STATE_RENDER_TARGET; record() transitions only the
// scratch input it reads back to PIXEL_SHADER_RESOURCE and restores it
// to RENDER_TARGET before returning, then clears it to all zero. The
// caller restores geometry state after record() returns.
//
// Per record(): draw the indexed hbox then the optional indexed dome
// into scratch (cull none, depth off; dome blends src alpha /
// inv-src-alpha ADD RGB), capture scratch to the readbacks after the sky
// and after the clouds on sampled views only, transition scratch to a
// pixel-shader input, draw fullscreen into sceneRtv reading that scratch
// via Load with pow(max(rgb,0),2.2) unbounded RGB and alpha 1, restore
// scratch to RT and clear scratch to all zero. The scene is never
// cleared. The caller sets the full viewport/scissor, triangle list and
// no DSV before calling; this pass only binds its own heap, root
// signature, PSOs, vertex/index buffers and render target.
//
// Shaders compile once per device (strictness + O3, SM5) from
// level_weather::source, and every entry point is D3DReflect-validated
// against the exact frozen registers (b0 WeatherConstants 256 bytes;
// t0/t1 TextureCube sky, t2/t3 Texture2D clouds, t4 Texture2D scratch;
// s0 linear clamp, s1 aniso-16 wrap bias -0.5) and single-SV_Target0
// signatures. FXC thins entry-local dead bindings under O3, so each
// entry is checked for its required subset with every reflected binding
// required to match a frozen register exactly — no fallback, fail
// closed. A second device is rejected until reset() (call it only while
// the queue is idle for this instance). No D3D11 calls. No global
// mutable state.
//
// Device/fence lifetime: the pass owns only compiled state; every
// per-frame resource lives in the caller's Upload (textures, image
// owners, VB/IB, constants, copy staging, readbacks, SRV heap). Uploads
// are per slot AND view and must be fresh or retired when recorded or
// read: replaced textures, grown buffers and re-sized readbacks are
// parked in the Upload's orphan list and released at the START of the
// next record(), which is sound exactly because the caller only reuses
// an Upload after its submission retires. Nothing is released while in
// flight, scratch is never shared between views (it is a per-call
// parameter), and no mapped upload is ever read back.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_weather.h"
#include "../../Include/level_weather_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class WeatherPass
{
public:
    static constexpr UINT kMaxDimension = 16384;
    static constexpr UINT64 kMaxPixels = 33554432;
    static constexpr UINT64 kMaxReadbackBytes = 256ull * 1024ull * 1024ull;
    static constexpr unsigned kSkySlots = 2;
    // Slots 0..1 sky cubes, 2..3 clouds, 4..5 environment cubes. The heap
    // keeps only t0..t4 (scratch SRV at kScratchSlot); slots 4..5 are
    // uploaded here but never given an SRV in this heap.
    static constexpr unsigned kImageSlots = 6;
    static constexpr unsigned kSrvCount = 5; // t0..t4 incl. per-call scratch
    static constexpr unsigned kScratchSlot = 4; // heap slot of the scratch SRV

    // Per-slot-per-view upload pair, kept alive by the caller until the
    // submission that references it retires. Buffers are UPLOAD heaps
    // (constants 512 bytes: sky constants at +0, dome at +256; VB/IB
    // grown to fit; per-image-slot staging grown to fit that slot's
    // upload, so the up-to-6 image copies in one record never share a
    // staging buffer); textures are DEFAULT heaps; readbacks are
    // READBACK heaps sized to the sampled extent. Refilled/updated on
    // every record(), never mapped for reading.
    struct Upload
    {
        Upload() = default;
        Upload(const Upload&) = delete;
        Upload& operator=(const Upload&) = delete;
        Upload(Upload&& other) noexcept { *this = std::move(other); }
        Upload& operator=(Upload&& other) noexcept
        {
            if (this != &other)
            {
                textures_[0] = std::move(other.textures_[0]);
                textures_[1] = std::move(other.textures_[1]);
                textures_[2] = std::move(other.textures_[2]);
                textures_[3] = std::move(other.textures_[3]);
                textures_[4] = std::move(other.textures_[4]);
                textures_[5] = std::move(other.textures_[5]);
                owners_[0] = std::move(other.owners_[0]);
                owners_[1] = std::move(other.owners_[1]);
                owners_[2] = std::move(other.owners_[2]);
                owners_[3] = std::move(other.owners_[3]);
                owners_[4] = std::move(other.owners_[4]);
                owners_[5] = std::move(other.owners_[5]);
                srvHeap_ = std::move(other.srvHeap_);
                vb_ = std::move(other.vb_);
                ib_ = std::move(other.ib_);
                constants_ = std::move(other.constants_);
                for (unsigned i = 0; i < kImageSlots; ++i)
                    staging_[i] = std::move(other.staging_[i]);
                readbacks_[0] = std::move(other.readbacks_[0]);
                readbacks_[1] = std::move(other.readbacks_[1]);
                orphans_ = std::move(other.orphans_);
                footprints_[0] = other.footprints_[0];
                footprints_[1] = other.footprints_[1];
                readbackBytes_[0] = other.readbackBytes_[0];
                readbackBytes_[1] = other.readbackBytes_[1];
                vbBytes_ = other.vbBytes_;
                ibBytes_ = other.ibBytes_;
                for (unsigned i = 0; i < kImageSlots; ++i)
                    stagingBytes_[i] = other.stagingBytes_[i];
                srvStride_ = other.srvStride_;
                capWidth_ = other.capWidth_;
                capHeight_ = other.capHeight_;
                hasSky_ = other.hasSky_;
                hasCloud_ = other.hasCloud_;
                device_ = other.device_;
                other.footprints_[0] = D3D12_SUBRESOURCE_FOOTPRINT{};
                other.footprints_[1] = D3D12_SUBRESOURCE_FOOTPRINT{};
                other.readbackBytes_[0] = 0;
                other.readbackBytes_[1] = 0;
                other.vbBytes_ = 0;
                other.ibBytes_ = 0;
                for (unsigned i = 0; i < kImageSlots; ++i)
                    other.stagingBytes_[i] = 0;
                other.srvStride_ = 0;
                other.capWidth_ = 0;
                other.capHeight_ = 0;
                other.hasSky_ = false;
                other.hasCloud_ = false;
                other.device_ = nullptr;
            }
            return *this;
        }
        ~Upload() = default;

        // Environment cube for the deferred ambient pass: slot 4+index,
        // uploaded alongside the sky with the same cube path and fence
        // lifetimes but with no SRV in this pass's heap. Null for index
        // > 1 or when the slot holds no texture yet.
        ID3D12Resource* environment(unsigned index) const noexcept
        {
            if (index > 1)
                return nullptr;
            return textures_[4 + index].Get();
        }

        // Sky cube for the native water pass: slot index (0..1), uploaded
        // with the sky layer and kept alive for the same fence lifetime.
        // Null for index > 1 or when the slot holds no texture yet.
        ID3D12Resource* sky(unsigned index) const noexcept
        {
            if (index >= kSkySlots)
                return nullptr;
            return textures_[index].Get();
        }

    private:
        friend class WeatherPass;
        Microsoft::WRL::ComPtr<ID3D12Resource> textures_[kImageSlots];
        std::shared_ptr<const level_weather::Image> owners_[kImageSlots];
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb_;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib_;
        Microsoft::WRL::ComPtr<ID3D12Resource> constants_;
        // One staging buffer per image slot: the copies for all slots
        // are recorded into the same submission, so sharing one buffer
        // with Offset 0 would let a later slot overwrite an earlier
        // slot's rows before the GPU runs. Per-slot buffers give each
        // copy an independent lifetime; a slot's buffer is only
        // overwritten by that same slot's next upload, which the caller
        // guarantees happens after retirement.
        Microsoft::WRL::ComPtr<ID3D12Resource> staging_[kImageSlots];
        Microsoft::WRL::ComPtr<ID3D12Resource> readbacks_[2];
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> orphans_;
        D3D12_SUBRESOURCE_FOOTPRINT footprints_[2]{};
        UINT64 readbackBytes_[2] = { 0, 0 };
        UINT64 vbBytes_ = 0;
        UINT64 ibBytes_ = 0;
        UINT64 stagingBytes_[kImageSlots] = { 0, 0, 0, 0, 0, 0 };
        UINT srvStride_ = 0;
        UINT capWidth_ = 0;
        UINT capHeight_ = 0;
        bool hasSky_ = false;
        bool hasCloud_ = false;
        ID3D12Device* device_ = nullptr; // creating device; non-owned
    };

    WeatherPass() = default;
    WeatherPass(const WeatherPass&) = delete;
    WeatherPass& operator=(const WeatherPass&) = delete;
    ~WeatherPass() = default;

    // Records the sky (+ optional dome) into scratch and composites it
    // into sceneRtv. scratch is the caller's Accum plane (already
    // cleared to 0, FP16 RT, RTV/SRV compatible, same extent as the
    // scene); sceneRtv names the FP16 Scene plane. width/height name the
    // extent of both textures. sampled=true captures scratch to the
    // Upload readbacks after the sky and after the clouds (the
    // post-cloud capture is still taken when the stream carries no dome)
    // for L's fenced read(); sampled=false records no captures. All
    // pointers and handles must be live through submission; the Upload
    // must outlive it too. Disabled streams are a no-op S_OK (no effect
    // on non-deferred views): scratch and scene are untouched. Fails
    // closed (E_INVALIDARG on bad input, E_UNEXPECTED on state/identity
    // mismatch, device status on creation failure); never throws.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const level_weather::Stream& stream, UINT width, UINT height,
        ID3D12Resource* scratch, D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv, bool sampled,
        Upload& upload, const std::function<HRESULT()>& afterSky = {}) noexcept
    {
        try
        {
            // No stale captures survive any exit: invalidate first, set
            // true only on complete sampled success at the end.
            upload.hasSky_ = false;
            upload.hasCloud_ = false;
            if (device == nullptr || list == nullptr || scratch == nullptr)
                return E_INVALIDARG;
            if (scratchRtv.ptr == 0 || sceneRtv.ptr == 0)
                return E_INVALIDARG;
            if (width == 0 || height == 0 || width > kMaxDimension ||
                height > kMaxDimension)
            {
                return E_INVALIDARG;
            }
            if (static_cast<UINT64>(width) * static_cast<UINT64>(height) >
                kMaxPixels)
            {
                return E_INVALIDARG;
            }
            if (!stream.active)
                return S_OK; // no effect on non-deferred views
            // Real B validation before any GPU use, sampled or not.
            if (!level_weather::validate(stream, false))
                return E_INVALIDARG;

            if (!ready_)
            {
                const HRESULT hr = ensure(device);
                if (FAILED(hr))
                    return hr;
            }
            else if (device_ != device)
            {
                return R5_UNEXPECTED; // second device: reset() first
            }

            HRESULT hr = validateSurface(scratch, width, height);
            if (FAILED(hr))
                return hr;
            // sceneRtv names a caller-owned FP16 Scene plane of the same
            // extent; only the handle is visible here, so only its
            // presence is checked. The scratch extent is checked below.
            hr = validateLayers(stream);
            if (FAILED(hr))
                return hr;

            hr = ensureUpload(device, list, stream, width, height, sampled,
                upload);
            if (FAILED(hr))
                return hr;
            hr = fillConstants(stream, upload);
            if (FAILED(hr))
                return hr;
            hr = fillGeometry(stream, upload);
            if (FAILED(hr))
                return hr;
            hr = bindScratchSrv(device, scratch, upload);
            if (FAILED(hr))
                return hr;

            ID3D12DescriptorHeap* heaps[1] = { upload.srvHeap_.Get() };
            list->SetDescriptorHeaps(1, heaps);
            list->SetGraphicsRootSignature(root_.Get());

            const D3D12_GPU_VIRTUAL_ADDRESS constBase =
                upload.constants_->GetGPUVirtualAddress();
            const D3D12_GPU_DESCRIPTOR_HANDLE tableBase =
                upload.srvHeap_->GetGPUDescriptorHandleForHeapStart();

            D3D12_VERTEX_BUFFER_VIEW vbv{};
            vbv.BufferLocation = upload.vb_->GetGPUVirtualAddress();
            vbv.SizeInBytes = static_cast<UINT>(
                stream.sky.vertices.size() * sizeof(level_weather::Vertex) +
                stream.dome.vertices.size() * sizeof(level_weather::Vertex));
            vbv.StrideInBytes = sizeof(level_weather::Vertex);
            D3D12_INDEX_BUFFER_VIEW ibv{};
            ibv.BufferLocation = upload.ib_->GetGPUVirtualAddress();
            ibv.SizeInBytes = static_cast<UINT>(
                (stream.sky.indices.size() + stream.dome.indices.size()) *
                sizeof(std::uint16_t));
            ibv.Format = DXGI_FORMAT_R16_UINT;
            list->IASetVertexBuffers(0, 1, &vbv);
            list->IASetIndexBuffer(&ibv);

            // Sky hbox into scratch.
            list->SetPipelineState(psoSky_.Get());
            list->SetGraphicsRootConstantBufferView(0, constBase);
            list->SetGraphicsRootDescriptorTable(1, tableBase);
            list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
            list->DrawIndexedInstanced(
                static_cast<UINT>(stream.sky.indices.size()), 1, 0, 0, 0);

            if (sampled)
            {
                hr = capture(list, scratch, upload.readbacks_[0].Get(),
                    upload.footprints_[0]);
                if (FAILED(hr))
                    return hr;
            }

            if (afterSky)
            {
                // R4 RenderSky: the sun disc follows the sky box, before clouds.
                hr = afterSky();
                if (FAILED(hr))
                    return hr;
                ID3D12DescriptorHeap* restored[1] = { upload.srvHeap_.Get() };
                list->SetDescriptorHeaps(1, restored);
                list->SetGraphicsRootSignature(root_.Get());
                const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
                const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
                list->RSSetViewports(1, &viewport);
                list->RSSetScissorRects(1, &scissor);
                list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                list->IASetVertexBuffers(0, 1, &vbv);
                list->IASetIndexBuffer(&ibv);
            }

            if (stream.clouds)
            {
                // Dome on top of the sky, src-alpha blend.
                list->SetPipelineState(psoCloud_.Get());
                list->SetGraphicsRootConstantBufferView(0,
                    constBase + kLayerConstantsBytes);
                list->SetGraphicsRootDescriptorTable(1, tableBase);
                list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
                list->DrawIndexedInstanced(
                    static_cast<UINT>(stream.dome.indices.size()), 1,
                    static_cast<UINT>(stream.sky.indices.size()),
                    static_cast<INT>(
                        stream.sky.vertices.size()), 0);
            }
            if (sampled)
            {
                hr = capture(list, scratch, upload.readbacks_[1].Get(),
                    upload.footprints_[1]);
                if (FAILED(hr))
                    return hr;
            }

            // Composite scratch into the scene, restore and clear scratch.
            const D3D12_RESOURCE_BARRIER toInput = detail::transition(
                scratch, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toInput);

            list->SetPipelineState(psoFull_.Get());
            list->SetGraphicsRootConstantBufferView(0, constBase);
            list->SetGraphicsRootDescriptorTable(1, tableBase);
            list->OMSetRenderTargets(1, &sceneRtv, FALSE, nullptr);
            list->DrawInstanced(3, 1, 0, 0);

            const D3D12_RESOURCE_BARRIER toTarget = detail::transition(
                scratch, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &toTarget);

            const FLOAT clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            list->ClearRenderTargetView(scratchRtv, clear, 0, nullptr);

            upload.hasSky_ = sampled;
            upload.hasCloud_ = sampled;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Copies one captured plane out of its readback into tight rows.
    // clouds=false reads the post-sky capture, clouds=true the
    // post-cloud capture; both are tight RGBA16F (8 bytes/pixel). L
    // calls read() after the submission's fence completes; the Upload
    // must be fresh (never recorded sampled) or retired. Unsampled
    // uploads and stale captures are rejected and out is untouched.
    HRESULT read(const Upload& upload, bool clouds,
        std::vector<std::uint8_t>& out) const noexcept
    {
        try
        {
            const bool captured = clouds ? upload.hasCloud_ : upload.hasSky_;
            if (!captured)
                return R5_UNEXPECTED;
            const UINT width = upload.capWidth_;
            const UINT height = upload.capHeight_;
            if (width == 0 || height == 0 || width > kMaxDimension ||
                height > kMaxDimension)
            {
                return R5_UNEXPECTED;
            }
            const unsigned slot = clouds ? 1u : 0u;
            ID3D12Resource* readback = upload.readbacks_[slot].Get();
            if (readback == nullptr)
                return R5_UNEXPECTED;
            const D3D12_SUBRESOURCE_FOOTPRINT& footprint =
                upload.footprints_[slot];
            const UINT64 tightRow = static_cast<UINT64>(width) * 8u;
            if (footprint.Width != width || footprint.Height != height ||
                footprint.RowPitch < tightRow)
            {
                return R5_UNEXPECTED;
            }
            const UINT64 totalBytes = upload.readbackBytes_[slot];
            if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
                return R5_UNEXPECTED;
            const UINT64 tightBytes = tightRow * static_cast<UINT64>(height);
            if (tightBytes == 0 || tightBytes > kMaxReadbackBytes)
                return R5_UNEXPECTED;
            const std::size_t outBytes = static_cast<std::size_t>(tightBytes);
            try
            {
                out.resize(outBytes);
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }

            const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
            void* cpu = nullptr;
            const HRESULT hr = readback->Map(0, &readRange, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            const BYTE* src = static_cast<const BYTE*>(cpu);
            BYTE* dst = out.data();
            const std::size_t rowBytes = static_cast<std::size_t>(tightRow);
            for (UINT y = 0; y < height; ++y)
            {
                const BYTE* row = src + static_cast<std::size_t>(y) *
                    static_cast<std::size_t>(footprint.RowPitch);
                for (std::size_t b = 0; b < rowBytes; ++b)
                    dst[static_cast<std::size_t>(y) * rowBytes + b] = row[b];
            }
            const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes readbacks
            readback->Unmap(0, &wrote);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Releases every compiled object and forgets the device. Call only
    // while the queue is idle for this instance. Idempotent. Uploads are
    // caller-owned: move-assign a fresh Upload (also only while idle)
    // to release their device resources.
    void reset() noexcept
    {
        psoSky_.Reset();
        psoCloud_.Reset();
        psoFull_.Reset();
        root_.Reset();
        vsSky_.Reset();
        psSky_.Reset();
        vsCloud_.Reset();
        psCloud_.Reset();
        vsFull_.Reset();
        psFull_.Reset();
        device_ = nullptr;
        ready_ = false;
    }

private:
    static constexpr UINT64 kLayerConstantsBytes = 256;
    static constexpr UINT64 kUploadConstantsBytes = 512;
    static constexpr DXGI_FORMAT kScratchFormat =
        DXGI_FORMAT_R16G16B16A16_FLOAT;

    struct detail
    {
        static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
            D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = resource;
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = after;
            barrier.Transition.Subresource =
                D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            return barrier;
        }

        // One frozen shader binding: exact register, class and shape.
        // Sampler names are local to this unit; the contract pins their
        // registers, so only the cbuffer name is matched.
        struct FrozenBinding
        {
            const char* name; // null: match register only
            UINT type; // D3D_SHADER_INPUT_TYPE
            UINT slot;
            UINT count;
            UINT dimension; // D3D_SRV_DIMENSION, 0 for cbuffers/samplers
        };

        static constexpr FrozenBinding kFrozen[] = {
            { "WeatherConstants", 0 /*CBUFFER*/, 0, 1, 0 },
            { nullptr, 2 /*TEXTURE*/, 0, 1,
                9 /*TEXTURECUBE*/ }, // t0 skyTex0
            { nullptr, 2 /*TEXTURE*/, 1, 1,
                9 /*TEXTURECUBE*/ }, // t1 skyTex1
            { nullptr, 2 /*TEXTURE*/, 2, 1,
                4 /*TEXTURE2D*/ }, // t2 cloudTex0
            { nullptr, 2 /*TEXTURE*/, 3, 1,
                4 /*TEXTURE2D*/ }, // t3 cloudTex1
            { nullptr, 2 /*TEXTURE*/, 4, 1,
                4 /*TEXTURE2D*/ }, // t4 scratchTex
            { nullptr, 3 /*SAMPLER*/, 0, 1, 0 }, // s0 skySamp
            { nullptr, 3 /*SAMPLER*/, 1, 1, 0 }, // s1 cloudSamp
        };

        static const FrozenBinding* find(UINT type, UINT slot) noexcept
        {
            for (const FrozenBinding& frozen : kFrozen)
            {
                if (frozen.type == type && frozen.slot == slot)
                    return &frozen;
            }
            return nullptr;
        }

        // Every reflected binding must match a frozen register exactly
        // (thinned entries simply reflect fewer of them); each required
        // mask bit must be present. requiredMask bit i = kFrozen[i].
        static HRESULT checkBindings(ID3D11ShaderReflection* reflection,
            UINT requiredMask) noexcept
        {
            try
            {
                if (reflection == nullptr)
                    return E_INVALIDARG;
                D3D11_SHADER_DESC desc{};
                if (FAILED(reflection->GetDesc(&desc)))
                    return E_FAIL;
                const UINT type = (desc.Version >> 16) & 0xFFFF;
                if (type != 0) // pixel shader
                    return E_INVALIDARG;
                if ((((desc.Version >> 4) & 0xF) != 5) ||
                    ((desc.Version & 0xF) != 0))
                {
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                }
                UINT seenMask = 0;
                for (UINT i = 0; i < desc.BoundResources; ++i)
                {
                    D3D11_SHADER_INPUT_BIND_DESC bind{};
                    if (FAILED(reflection->GetResourceBindingDesc(i, &bind)) ||
                        bind.Name == nullptr)
                    {
                        return E_FAIL;
                    }
                    const FrozenBinding* frozen = find(
                        static_cast<UINT>(bind.Type), bind.BindPoint);
                    if (frozen == nullptr || bind.BindCount != frozen->count)
                        return E_INVALIDARG;
                    if (bind.Type == D3D_SIT_CBUFFER)
                    {
                        if (frozen->name == nullptr ||
                            std::strcmp(bind.Name, frozen->name) != 0)
                        {
                            return E_INVALIDARG;
                        }
                        ID3D11ShaderReflectionConstantBuffer* buffer =
                            reflection->GetConstantBufferByName(bind.Name);
                        if (buffer == nullptr)
                            return E_FAIL;
                        D3D11_SHADER_BUFFER_DESC bufferDesc{};
                        if (FAILED(buffer->GetDesc(&bufferDesc)))
                            return E_FAIL;
                        if (bufferDesc.Size != 256)
                            return E_INVALIDARG;
                    }
                    else if (bind.Type == D3D_SIT_TEXTURE)
                    {
                        if (static_cast<UINT>(bind.Dimension) !=
                                frozen->dimension ||
                            bind.Dimension == D3D_SRV_DIMENSION_UNKNOWN)
                        {
                            return E_INVALIDARG;
                        }
                    }
                    else if (bind.Type != D3D_SIT_SAMPLER)
                    {
                        return E_INVALIDARG; // UAVs and others rejected
                    }
                    const auto index = static_cast<UINT>(frozen - kFrozen);
                    if (seenMask & (1u << index))
                        return E_FAIL; // duplicate register
                    seenMask |= (1u << index);
                }
                if ((seenMask & requiredMask) != requiredMask)
                    return E_INVALIDARG;
                return S_OK;
            }
            catch (...)
            {
                return E_FAIL;
            }
        }

        static bool hasSystemValue(ID3D11ShaderReflection* reflection,
            bool input, const char* semantic, UINT semanticIndex) noexcept
        {
            try
            {
                if (reflection == nullptr || semantic == nullptr)
                    return false;
                D3D11_SHADER_DESC desc{};
                if (FAILED(reflection->GetDesc(&desc)))
                    return false;
                const UINT count =
                    input ? desc.InputParameters : desc.OutputParameters;
                for (UINT i = 0; i < count; ++i)
                {
                    D3D11_SIGNATURE_PARAMETER_DESC param{};
                    const HRESULT hr = input
                        ? reflection->GetInputParameterDesc(i, &param)
                        : reflection->GetOutputParameterDesc(i, &param);
                    if (FAILED(hr) || param.SemanticName == nullptr)
                        return false;
                    if (std::strcmp(param.SemanticName, semantic) == 0 &&
                        param.SemanticIndex == semanticIndex)
                    {
                        return true;
                    }
                }
                return false;
            }
            catch (...)
            {
                return false;
            }
        }

        // Exactly one render target at slot 0.
        static bool singleTarget0(
            ID3D11ShaderReflection* reflection) noexcept
        {
            try
            {
                if (reflection == nullptr)
                    return false;
                D3D11_SHADER_DESC desc{};
                if (FAILED(reflection->GetDesc(&desc)))
                    return false;
                if (desc.OutputParameters != 1)
                    return false;
                D3D11_SIGNATURE_PARAMETER_DESC param{};
                if (FAILED(reflection->GetOutputParameterDesc(0, &param)) ||
                    param.SemanticName == nullptr)
                {
                    return false;
                }
                return std::strcmp(param.SemanticName, "SV_Target") == 0 &&
                    param.SemanticIndex == 0 && param.Register == 0;
            }
            catch (...)
            {
                return false;
            }
        }
    };

    HRESULT ensure(ID3D12Device* device)
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (ready_)
            return device_ == device ? S_OK : R5_UNEXPECTED;

        Microsoft::WRL::ComPtr<ID3DBlob> vsSky;
        Microsoft::WRL::ComPtr<ID3DBlob> psSky;
        Microsoft::WRL::ComPtr<ID3DBlob> vsCloud;
        Microsoft::WRL::ComPtr<ID3DBlob> psCloud;
        Microsoft::WRL::ComPtr<ID3DBlob> vsFull;
        Microsoft::WRL::ComPtr<ID3DBlob> psFull;
        HRESULT hr = compile(
            vsSky, psSky, vsCloud, psCloud, vsFull, psFull);
        if (FAILED(hr))
            return hr;
        hr = reflect(vsSky.Get(), psSky.Get(), vsCloud.Get(), psCloud.Get(),
            vsFull.Get(), psFull.Get());
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = createRootSignature(device, root);
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12PipelineState> sky;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> cloud;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> full;
        hr = createPipelines(device, root.Get(), vsSky.Get(), psSky.Get(),
            vsCloud.Get(), psCloud.Get(), vsFull.Get(), psFull.Get(), sky,
            cloud, full);
        if (FAILED(hr))
        {
            if (device->GetDeviceRemovedReason() != S_OK)
                return device->GetDeviceRemovedReason();
            return hr;
        }

        vsSky_ = std::move(vsSky);
        psSky_ = std::move(psSky);
        vsCloud_ = std::move(vsCloud);
        psCloud_ = std::move(psCloud);
        vsFull_ = std::move(vsFull);
        psFull_ = std::move(psFull);
        root_ = std::move(root);
        psoSky_ = std::move(sky);
        psoCloud_ = std::move(cloud);
        psoFull_ = std::move(full);
        device_ = device;
        ready_ = true;
        return S_OK;
    }

    // Strictness + O3 for every entry point.
    static HRESULT compile(Microsoft::WRL::ComPtr<ID3DBlob>& vsSky,
        Microsoft::WRL::ComPtr<ID3DBlob>& psSky,
        Microsoft::WRL::ComPtr<ID3DBlob>& vsCloud,
        Microsoft::WRL::ComPtr<ID3DBlob>& psCloud,
        Microsoft::WRL::ComPtr<ID3DBlob>& vsFull,
        Microsoft::WRL::ComPtr<ID3DBlob>& psFull)
    {
        try
        {
            const std::string source(level_weather::source);
            constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
                D3DCOMPILE_OPTIMIZATION_LEVEL3;
            struct Job
            {
                const char* entry;
                const char* target;
                Microsoft::WRL::ComPtr<ID3DBlob>* out;
            };
            Job jobs[6] = {
                { "VSSky", "vs_5_0", &vsSky },
                { "PSSky", "ps_5_0", &psSky },
                { "VSCloud", "vs_5_0", &vsCloud },
                { "PSCloud", "ps_5_0", &psCloud },
                { "VSFull", "vs_5_0", &vsFull },
                { "PSFull", "ps_5_0", &psFull },
            };
            for (const Job& job : jobs)
            {
                Microsoft::WRL::ComPtr<ID3DBlob> code;
                Microsoft::WRL::ComPtr<ID3DBlob> errors;
                const HRESULT hr = r5_shader::compile(source.c_str(), source.size(),
                    "r5_weather", nullptr, nullptr, job.entry, job.target,
                    flags, 0, code.GetAddressOf(), errors.GetAddressOf());
                if (FAILED(hr) || !code || code->GetBufferSize() == 0)
                    return FAILED(hr) ? hr : E_FAIL;
                *job.out = std::move(code);
            }
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Sky/cloud vertex stages bind only the b0 cbuffer, the
    // fullscreen stage binds nothing; all write SV_Position. PSSky
    // needs b0 t0 t1 s0; PSCloud needs t2 t3 s1 (O3 thins its
    // unreferenced b0); PSFull needs t4. Every pixel stage writes
    // exactly one SV_Target0.
    static HRESULT reflect(ID3DBlob* vsSky, ID3DBlob* psSky,
        ID3DBlob* vsCloud, ID3DBlob* psCloud, ID3DBlob* vsFull,
        ID3DBlob* psFull)
    {
        if (vsSky == nullptr || psSky == nullptr || vsCloud == nullptr ||
            psCloud == nullptr || vsFull == nullptr || psFull == nullptr)
        {
            return E_INVALIDARG;
        }
        try
        {
            // Sky/cloud vertex stages consume the wvp row out of b0;
            // the fullscreen stage binds nothing.
            struct VsEntry
            {
                ID3DBlob* code;
                bool expectCBuffer;
            };
            const VsEntry vs[3] = {
                { vsSky, true },
                { vsCloud, true },
                { vsFull, false },
            };
            for (int v = 0; v < 3; ++v)
            {
                Microsoft::WRL::ComPtr<ID3D11ShaderReflection> refl;
                HRESULT hr = D3DReflect(vs[v].code->GetBufferPointer(),
                    vs[v].code->GetBufferSize(), IID_PPV_ARGS(&refl));
                if (FAILED(hr) || !refl)
                    return FAILED(hr) ? hr : E_FAIL;
                D3D11_SHADER_DESC desc{};
                if (FAILED(refl->GetDesc(&desc)))
                    return E_FAIL;
                if (((desc.Version >> 16) & 0xFFFF) != 1 || // vertex
                    (((desc.Version >> 4) & 0xF) != 5) ||
                    ((desc.Version & 0xF) != 0))
                {
                    return E_INVALIDARG;
                }
                const UINT wantBounds = vs[v].expectCBuffer ? 1u : 0u;
                if (desc.BoundResources != wantBounds)
                    return E_INVALIDARG;
                if (vs[v].expectCBuffer)
                {
                    D3D11_SHADER_INPUT_BIND_DESC bind{};
                    if (FAILED(refl->GetResourceBindingDesc(0, &bind)) ||
                        bind.Name == nullptr)
                    {
                        return E_FAIL;
                    }
                    if (bind.Type != D3D_SIT_CBUFFER ||
                        bind.BindPoint != 0 || bind.BindCount != 1 ||
                        std::strcmp(bind.Name, "WeatherConstants") != 0)
                    {
                        return E_INVALIDARG;
                    }
                    ID3D11ShaderReflectionConstantBuffer* buffer =
                        refl->GetConstantBufferByName(bind.Name);
                    if (buffer == nullptr)
                        return E_FAIL;
                    D3D11_SHADER_BUFFER_DESC bufferDesc{};
                    if (FAILED(buffer->GetDesc(&bufferDesc)))
                        return E_FAIL;
                    if (bufferDesc.Size != 256)
                        return E_INVALIDARG;
                }
                if (!detail::hasSystemValue(
                        refl.Get(), false, "SV_Position", 0))
                {
                    return E_INVALIDARG;
                }
            }
            // VSFull reads SV_VertexID; re-reflect it for the input check.
            {
                Microsoft::WRL::ComPtr<ID3D11ShaderReflection> refl;
                HRESULT hr = D3DReflect(vsFull->GetBufferPointer(),
                    vsFull->GetBufferSize(), IID_PPV_ARGS(&refl));
                if (FAILED(hr) || !refl)
                    return FAILED(hr) ? hr : E_FAIL;
                if (!detail::hasSystemValue(
                        refl.Get(), true, "SV_VertexID", 0))
                {
                    return E_INVALIDARG;
                }
            }

            struct Entry
            {
                ID3DBlob* code;
                UINT requiredMask; // bit i = detail::kFrozen[i]
            };
            // Mask bits: 0 b0, 1 t0, 2 t1, 3 t2, 4 t3, 5 t4, 6 s0, 7 s1.
            // PSCloud takes every word through its interpolants, so O3
            // thins the unreferenced b0 there (the dome constants still
            // reach the cloud draw through VSCloud's b0, checked above).
            const Entry entries[3] = {
                { psSky,
                    (1u << 0) | (1u << 1) | (1u << 2) | (1u << 6) },
                { psCloud, (1u << 3) | (1u << 4) | (1u << 7) },
                { psFull, (1u << 5) },
            };
            for (const Entry& entry : entries)
            {
                Microsoft::WRL::ComPtr<ID3D11ShaderReflection> refl;
                HRESULT entryHr = D3DReflect(entry.code->GetBufferPointer(),
                    entry.code->GetBufferSize(), IID_PPV_ARGS(&refl));
                if (FAILED(entryHr) || !refl)
                    return FAILED(entryHr) ? entryHr : E_FAIL;
                entryHr =
                    detail::checkBindings(refl.Get(), entry.requiredMask);
                if (FAILED(entryHr))
                    return entryHr;
                if (!detail::hasSystemValue(
                        refl.Get(), true, "SV_Position", 0) ||
                    !detail::singleTarget0(refl.Get()))
                {
                    return E_INVALIDARG;
                }
            }
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static HRESULT createRootSignature(ID3D12Device* device,
        Microsoft::WRL::ComPtr<ID3D12RootSignature>& root)
    {
        if (device == nullptr)
            return E_INVALIDARG;
        try
        {
            // Slot 0 is the b0 constants CBV, read by both the vertex
            // (wvp) and the pixel (color/wind/time) stages.
            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            params[0].Descriptor.ShaderRegister = 0;
            params[0].Descriptor.RegisterSpace = 0;
            D3D12_DESCRIPTOR_RANGE range{};
            range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            range.NumDescriptors = kSrvCount; // t0..t4
            range.BaseShaderRegister = 0;
            range.RegisterSpace = 0;
            range.OffsetInDescriptorsFromTableStart = 0;
            params[1].ParameterType =
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            params[1].DescriptorTable.NumDescriptorRanges = 1;
            params[1].DescriptorTable.pDescriptorRanges = &range;

            // s0: linear clamp pinned to mip0 (sky cubes); s1: aniso-16
            // wrap with -0.5 bias (clouds).
            D3D12_STATIC_SAMPLER_DESC samplers[2]{};
            samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[0].MaxAnisotropy = 1;
            samplers[0].MinLOD = 0.0f;
            samplers[0].MaxLOD = 0.0f;
            samplers[0].ShaderRegister = 0;
            samplers[0].RegisterSpace = 0;
            samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[1].Filter = D3D12_FILTER_ANISOTROPIC;
            samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[1].MipLODBias = r5_sampler::mainMipBias(-0.5f);
            samplers[1].MaxAnisotropy = 16;
            samplers[1].ShaderRegister = 1;
            samplers[1].RegisterSpace = 0;
            samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;

            D3D12_ROOT_SIGNATURE_DESC desc{};
            desc.NumParameters = 2;
            desc.pParameters = params;
            desc.NumStaticSamplers = 2;
            desc.pStaticSamplers = samplers;
            desc.Flags =
                D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            HRESULT hr = D3D12SerializeRootSignature(&desc,
                D3D_ROOT_SIGNATURE_VERSION_1_0, blob.GetAddressOf(),
                errors.GetAddressOf());
            if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
                return FAILED(hr) ? hr : E_FAIL;
            hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
                blob->GetBufferSize(), IID_PPV_ARGS(&root));
            if (FAILED(hr) || !root)
                return FAILED(hr) ? hr : E_FAIL;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static void fillDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps, bool blend)
    {
        desc = D3D12_GRAPHICS_PIPELINE_STATE_DESC{};
        desc.pRootSignature = root;
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (int i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].BlendOp = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].BlendOpAlpha =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp = D3D12_LOGIC_OP_NOOP;
            if (blend) // clouds: src-alpha / inv-src-alpha ADD RGB
            {
                desc.BlendState.RenderTarget[i].BlendEnable = TRUE;
                desc.BlendState.RenderTarget[i].SrcBlend =
                    D3D12_BLEND_SRC_ALPHA;
                desc.BlendState.RenderTarget[i].DestBlend =
                    D3D12_BLEND_INV_SRC_ALPHA;
                desc.BlendState.RenderTarget[i].SrcBlendAlpha =
                    D3D12_BLEND_ONE;
                desc.BlendState.RenderTarget[i].DestBlendAlpha =
                    D3D12_BLEND_ZERO;
            }
            else
            {
                desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
                desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
                desc.BlendState.RenderTarget[i].DestBlend =
                    D3D12_BLEND_ZERO;
                desc.BlendState.RenderTarget[i].SrcBlendAlpha =
                    D3D12_BLEND_ONE;
                desc.BlendState.RenderTarget[i].DestBlendAlpha =
                    D3D12_BLEND_ZERO;
            }
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
                D3D12_COLOR_WRITE_ENABLE_ALL;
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
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        desc.DepthStencilState.FrontFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = kScratchFormat;
        desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
    }

    static HRESULT createPipelines(ID3D12Device* device,
        ID3D12RootSignature* root, ID3DBlob* vsSky, ID3DBlob* psSky,
        ID3DBlob* vsCloud, ID3DBlob* psCloud, ID3DBlob* vsFull,
        ID3DBlob* psFull,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& sky,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& cloud,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& full)
    {
        if (device == nullptr || root == nullptr || vsSky == nullptr ||
            psSky == nullptr || vsCloud == nullptr || psCloud == nullptr ||
            vsFull == nullptr || psFull == nullptr)
        {
            return E_INVALIDARG;
        }
        try
        {
            // POSITION float3 + TEXCOORD0 float3: level_weather::Vertex.
            D3D12_INPUT_ELEMENT_DESC layout[2]{};
            layout[0].SemanticName = "POSITION";
            layout[0].SemanticIndex = 0;
            layout[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
            layout[0].InputSlot = 0;
            layout[0].AlignedByteOffset = 0;
            layout[0].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            layout[1].SemanticName = "TEXCOORD";
            layout[1].SemanticIndex = 0;
            layout[1].Format = DXGI_FORMAT_R32G32B32_FLOAT;
            layout[1].InputSlot = 0;
            layout[1].AlignedByteOffset = 12;
            layout[1].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;

            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            fillDesc(desc, root, vsSky, psSky, false);
            desc.InputLayout.pInputElementDescs = layout;
            desc.InputLayout.NumElements = 2;
            HRESULT hr = r5_shader::graphicsPipeline(device,
                &desc, IID_PPV_ARGS(&sky));
            if (FAILED(hr) || !sky)
                return FAILED(hr) ? hr : E_FAIL;
            fillDesc(desc, root, vsCloud, psCloud, true);
            desc.InputLayout.pInputElementDescs = layout;
            desc.InputLayout.NumElements = 2;
            hr = r5_shader::graphicsPipeline(device,
                &desc, IID_PPV_ARGS(&cloud));
            if (FAILED(hr) || !cloud)
                return FAILED(hr) ? hr : E_FAIL;
            fillDesc(desc, root, vsFull, psFull, false);
            desc.InputLayout.pInputElementDescs = nullptr;
            desc.InputLayout.NumElements = 0;
            hr = r5_shader::graphicsPipeline(device,
                &desc, IID_PPV_ARGS(&full));
            if (FAILED(hr) || !full)
                return FAILED(hr) ? hr : E_FAIL;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Caller-owned scratch plane: FP16 RT/SRV-compatible 2D of the
    // record extent, like the deferred Accum plane.
    static HRESULT validateSurface(
        ID3D12Resource* resource, UINT width, UINT height)
    {
        if (resource == nullptr)
            return E_INVALIDARG;
        try
        {
            const D3D12_RESOURCE_DESC desc = resource->GetDesc();
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                desc.Format != kScratchFormat ||
                desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
                desc.SampleDesc.Count != 1 ||
                desc.SampleDesc.Quality != 0 ||
                desc.Width != width || desc.Height != height)
            {
                return E_INVALIDARG;
            }
            if (!(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
                return E_INVALIDARG;
            if (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)
                return E_INVALIDARG;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Structural stream check for the pass itself: exact hbox shape,
    // dome ranges, finite words, in-bounds indices and present images
    // with matching cube flags and tight bytes. Identical image pointers
    // are allowed (same-slot reuse). record() also runs the real
    // level_weather::validate before this.
    static HRESULT validateLayers(const level_weather::Stream& stream)
    {
        try
        {
            if (stream.generation == 0)
                return E_INVALIDARG;
            if (!std::isfinite(stream.time) || !(stream.time >= 0.0f))
                return E_INVALIDARG;
            for (int i = 0; i < 16; ++i)
            {
                if (!std::isfinite(stream.sky.wvp[i]) ||
                    !std::isfinite(stream.dome.wvp[i]))
                {
                    return E_INVALIDARG;
                }
            }
            if (stream.sky.vertices.size() != 12 ||
                stream.sky.indices.size() != 60)
            {
                return E_INVALIDARG;
            }
            for (const level_weather::Vertex& v : stream.sky.vertices)
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (!std::isfinite(v.position[i]) ||
                        !std::isfinite(v.direction[i]))
                    {
                        return E_INVALIDARG;
                    }
                }
                const double len2 = static_cast<double>(v.direction[0]) *
                        static_cast<double>(v.direction[0]) +
                    static_cast<double>(v.direction[1]) *
                        static_cast<double>(v.direction[1]) +
                    static_cast<double>(v.direction[2]) *
                        static_cast<double>(v.direction[2]);
                if (!(len2 > 0.0))
                    return E_INVALIDARG;
            }
            for (std::uint16_t index : stream.sky.indices)
            {
                if (index >= stream.sky.vertices.size())
                    return E_INVALIDARG;
            }
            for (unsigned i = 0; i < kSkySlots; ++i)
            {
                const auto& image = stream.sky.images[i];
                if (!image || !image->cube)
                    return E_INVALIDARG;
                if (!level_weather::validateImage(*image, false))
                    return E_INVALIDARG;
            }
            if (!stream.clouds)
            {
                if (stream.wind != 0)
                    return E_INVALIDARG;
                if (!stream.dome.vertices.empty() ||
                    !stream.dome.indices.empty() ||
                    stream.dome.images[0] || stream.dome.images[1])
                {
                    return E_INVALIDARG;
                }
                return S_OK;
            }
            if (stream.dome.vertices.size() < 3 ||
                stream.dome.vertices.size() > 65535)
            {
                return E_INVALIDARG;
            }
            if (stream.dome.indices.size() < 3 ||
                stream.dome.indices.size() > 393216 ||
                stream.dome.indices.size() % 3 != 0)
            {
                return E_INVALIDARG;
            }
            for (const level_weather::Vertex& v : stream.dome.vertices)
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (!std::isfinite(v.position[i]) ||
                        !std::isfinite(v.direction[i]))
                    {
                        return E_INVALIDARG;
                    }
                }
                if (!(v.direction[0] == 0.0f && v.direction[1] == 0.0f &&
                        v.direction[2] == 0.0f))
                {
                    return E_INVALIDARG;
                }
                if (!(v.position[1] >= 0.0f))
                    return E_INVALIDARG;
            }
            for (std::uint16_t index : stream.dome.indices)
            {
                if (index >= stream.dome.vertices.size())
                    return E_INVALIDARG;
            }
            for (unsigned i = 0; i < kSkySlots; ++i)
            {
                const auto& image = stream.dome.images[i];
                if (!image || image->cube)
                    return E_INVALIDARG;
                if (!level_weather::validateImage(*image, false))
                    return E_INVALIDARG;
            }
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Brings the Upload to the record state: releases orphans (sound
    // exactly because the caller only reuses a retired Upload), adopts a
    // device on a resource-free Upload, reuses same-slot images by
    // pointer, uploads new images pitch-correct through staging, grows
    // VB/IB/constants/staging as needed, (re)sizes the sampled readbacks
    // and (re)creates the SRV heap. Capture flags are owned by record(),
    // not here.
    static HRESULT ensureUpload(ID3D12Device* device,
        ID3D12GraphicsCommandList* list,
        const level_weather::Stream& stream, UINT width, UINT height,
        bool sampled, Upload& upload)
    {
        if (device == nullptr || list == nullptr)
            return E_INVALIDARG;
        try
        {
            if (upload.device_ != nullptr && upload.device_ != device)
                return R5_UNEXPECTED; // live resources: reset path instead
            upload.device_ = device;
            upload.orphans_.clear();

            HRESULT hr = ensureHeap(device, upload);
            if (FAILED(hr))
                return hr;
            hr = ensureConstants(device, upload);
            if (FAILED(hr))
                return hr;
            hr = ensureGeometry(device, stream, upload);
            if (FAILED(hr))
                return hr;
            hr = ensureImages(device, list, stream, upload);
            if (FAILED(hr))
                return hr;
            return ensureReadbacks(device, width, height, sampled, upload);
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static HRESULT ensureHeap(ID3D12Device* device, Upload& upload)
    {
        if (upload.srvHeap_ && upload.srvStride_ != 0)
            return S_OK;
        try
        {
            upload.srvHeap_.Reset();
            upload.srvStride_ = 0;
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heap.NumDescriptors = kSrvCount;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            HRESULT hr = device->CreateDescriptorHeap(&heap,
                IID_PPV_ARGS(&upload.srvHeap_));
            if (FAILED(hr) || !upload.srvHeap_)
                return FAILED(hr) ? hr : E_FAIL;
            upload.srvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (upload.srvStride_ == 0)
            {
                upload.srvHeap_.Reset();
                return E_FAIL;
            }
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static HRESULT ensureConstants(ID3D12Device* device, Upload& upload)
    {
        if (upload.constants_)
            return S_OK;
        try
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = kUploadConstantsBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                IID_PPV_ARGS(&upload.constants_));
            if (FAILED(hr) || !upload.constants_)
                return FAILED(hr) ? hr : E_FAIL;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static HRESULT ensureBuffer(ID3D12Device* device,
        Microsoft::WRL::ComPtr<ID3D12Resource>& buffer, UINT64& bytes,
        UINT64 need, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>&
        orphans)
    {
        if (buffer && bytes >= need)
            return S_OK;
        try
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = need;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
            HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                IID_PPV_ARGS(&fresh));
            if (FAILED(hr) || !fresh)
                return FAILED(hr) ? hr : E_FAIL;
            if (buffer)
                orphans.push_back(std::move(buffer));
            buffer = std::move(fresh);
            bytes = need;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static HRESULT ensureGeometry(ID3D12Device* device,
        const level_weather::Stream& stream, Upload& upload)
    {
        const UINT64 vbNeed =
            (static_cast<UINT64>(stream.sky.vertices.size()) +
                static_cast<UINT64>(stream.dome.vertices.size())) *
            sizeof(level_weather::Vertex);
        const UINT64 ibNeed =
            (static_cast<UINT64>(stream.sky.indices.size()) +
                static_cast<UINT64>(stream.dome.indices.size())) *
            sizeof(std::uint16_t);
        if (vbNeed == 0 || ibNeed == 0)
            return E_INVALIDARG;
        HRESULT hr = ensureBuffer(device, upload.vb_, upload.vbBytes_,
            vbNeed, upload.orphans_);
        if (FAILED(hr))
            return hr;
        return ensureBuffer(device, upload.ib_, upload.ibBytes_, ibNeed,
            upload.orphans_);
    }

    // B's Format to the DXGI UNORM view the shaders sample. Typeless is
    // never used; UNKNOWN fails closed.
    static DXGI_FORMAT imageFormat(level_weather::Format format)
    {
        switch (format)
        {
        case level_weather::Format::BC1: return DXGI_FORMAT_BC1_UNORM;
        case level_weather::Format::BC2: return DXGI_FORMAT_BC2_UNORM;
        case level_weather::Format::BC3: return DXGI_FORMAT_BC3_UNORM;
        case level_weather::Format::BGRA8:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case level_weather::Format::RGBA8:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        default: return DXGI_FORMAT_UNKNOWN;
        }
    }

    static D3D12_CPU_DESCRIPTOR_HANDLE heapCpu(Upload& upload, UINT slot)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            upload.srvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(slot) *
            static_cast<SIZE_T>(upload.srvStride_);
        return handle;
    }

    static void writeImageSrv(ID3D12Device* device, Upload& upload,
        UINT slot, ID3D12Resource* texture, bool cube)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = texture->GetDesc().Format; // UNORM, set at creation
        srv.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (cube)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            srv.TextureCube.MostDetailedMip = 0;
            srv.TextureCube.MipLevels = 1;
            srv.TextureCube.ResourceMinLODClamp = 0.0f;
        }
        else
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MostDetailedMip = 0;
            srv.Texture2D.MipLevels = 1;
            srv.Texture2D.PlaneSlice = 0;
            srv.Texture2D.ResourceMinLODClamp = 0.0f;
        }
        device->CreateShaderResourceView(texture, &srv,
            heapCpu(upload, slot));
    }

    // Writes a valid null Texture2D descriptor so an unbound cloud
    // slot still names a real heap entry. The sky/full draws bind the
    // whole t0..t4 table, so slots 2..3 must be valid even when the
    // dome is disabled or was just cleared after a previous record.
    static void writeNullImageSrv(ID3D12Device* device, Upload& upload,
        UINT slot)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MostDetailedMip = 0;
        srv.Texture2D.MipLevels = 1;
        srv.Texture2D.PlaneSlice = 0;
        srv.Texture2D.ResourceMinLODClamp = 0.0f;
        // Null resource: valid descriptor, samples as zero/black.
        device->CreateShaderResourceView(nullptr, &srv,
            heapCpu(upload, slot));
    }

    // Per-slot images: sky cubes on slots 0..1, cloud 2D on 2..3 when
    // enabled, environment cubes on 4..5 regardless of clouds. Same
    // pointer reuses the texture; a new pointer uploads and orphans the
    // old (retired by caller contract). Disabled cloud slots are
    // released to orphans and rebound as null Texture2D descriptors so
    // the heap stays fully valid. Environment slots never touch the
    // heap: no SRV is written for them here.
    static HRESULT ensureImages(ID3D12Device* device,
        ID3D12GraphicsCommandList* list,
        const level_weather::Stream& stream, Upload& upload)
    {
        if (list == nullptr)
            return E_INVALIDARG;
        for (unsigned i = 0; i < kSkySlots; ++i)
        {
            const auto& want = stream.sky.images[i];
            if (upload.owners_[i].get() == want.get() &&
                upload.textures_[i])
            {
                continue;
            }
            HRESULT hr = uploadImage(device, list, upload, i, want, true);
            if (FAILED(hr))
                return hr;
        }
        for (unsigned i = 0; i < kSkySlots; ++i)
        {
            const unsigned slot = kSkySlots + i;
            if (!stream.clouds)
            {
                if (upload.textures_[slot])
                {
                    upload.orphans_.push_back(
                        std::move(upload.textures_[slot]));
                    upload.owners_[slot].reset();
                }
                try
                {
                    writeNullImageSrv(device, upload, slot);
                }
                catch (...)
                {
                    return E_FAIL;
                }
                continue;
            }
            const auto& want = stream.dome.images[i];
            if (upload.owners_[slot].get() == want.get() &&
                upload.textures_[slot])
            {
                continue;
            }
            HRESULT hr =
                uploadImage(device, list, upload, slot, want, false);
            if (FAILED(hr))
                return hr;
        }
        // Environment cubes on slots 4..5 regardless of clouds, via the
        // same cube upload path and fence lifetimes as the sky. The heap
        // keeps only t0..t4, so no SRV is written for these slots.
        for (unsigned i = 0; i < kSkySlots; ++i)
        {
            const unsigned slot = 2u * kSkySlots + i;
            const auto& want = stream.environment[i];
            if (upload.owners_[slot].get() == want.get() &&
                upload.textures_[slot])
            {
                continue;
            }
            HRESULT hr = uploadImage(device, list, upload, slot, want, true);
            if (FAILED(hr))
                return hr;
        }
        return S_OK;
    }

    // Uploads one tight mip0 image pitch-correct through the slot's own
    // staging buffer: staging rows follow the footprint RowPitch (never
    // the tight source pitch), one CopyTextureRegion per face, six faces
    // in order for cubes, then a whole-resource transition to readable.
    // Each slot owns its staging buffer so the copies for all slots in
    // one record never share memory; no wait is needed because nothing
    // is overwritten while in flight. The old texture is orphaned only
    // after the new one is fully ready.
    static HRESULT uploadImage(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, Upload& upload, unsigned slot,
        const std::shared_ptr<const level_weather::Image>& owner, bool cube)
    {
        if (list == nullptr || slot >= kImageSlots || !owner)
            return E_INVALIDARG;
        const level_weather::Image& image = *owner;
        const DXGI_FORMAT format = imageFormat(image.format);
        if (format == DXGI_FORMAT_UNKNOWN || image.size == 0)
            return E_INVALIDARG;
        const UINT edge = image.size;
        const UINT faces = cube ? 6u : 1u;

        // Tight source shape per face: BC rows are block rows
        // (edge/4), uncompressed rows are texel rows (edge). B
        // validators guarantee bytes.size() ==
        // tightByteCount(format, edge, cube); recheck here fail-closed.
        const bool compressed =
            image.format == level_weather::Format::BC1 ||
            image.format == level_weather::Format::BC2 ||
            image.format == level_weather::Format::BC3;
        if (compressed && (edge % 4u) != 0u)
            return E_INVALIDARG;
        const UINT64 expectRows =
            static_cast<UINT64>(compressed ? edge / 4u : edge);
        UINT64 tightFace = 0;
        switch (image.format)
        {
        case level_weather::Format::BC1:
            tightFace = static_cast<UINT64>(edge / 4u) *
                static_cast<UINT64>(edge / 4u) * 8u;
            break;
        case level_weather::Format::BC2:
        case level_weather::Format::BC3:
            tightFace = static_cast<UINT64>(edge / 4u) *
                static_cast<UINT64>(edge / 4u) * 16u;
            break;
        default:
            tightFace = static_cast<UINT64>(edge) *
                static_cast<UINT64>(edge) * 4u;
            break;
        }
        if (tightFace == 0 || expectRows == 0)
            return E_INVALIDARG;
        if (tightFace > static_cast<UINT64>(SIZE_MAX) /
            static_cast<UINT64>(faces))
        {
            return E_INVALIDARG;
        }
        if (static_cast<UINT64>(image.bytes.size()) !=
            tightFace * static_cast<UINT64>(faces))
        {
            return E_INVALIDARG;
        }
        const UINT64 tightPitch = tightFace / expectRows;

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = edge;
        desc.Height = edge;
        desc.DepthOrArraySize = static_cast<UINT16>(faces);
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;

        const UINT subresources = faces;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layouts[6]{};
        UINT numRows[6]{};
        UINT64 rowBytes[6]{};
        UINT64 stagingNeed = 0;
        device->GetCopyableFootprints(&desc, 0, subresources, 0, layouts,
            numRows, rowBytes, &stagingNeed);
        if (stagingNeed == 0 || stagingNeed > 128ull * 1024ull * 1024ull)
            return E_FAIL;
        for (UINT f = 0; f < faces; ++f)
        {
            // Rows and tight bytes come from the footprint query, not
            // from edge: BC faces carry edge/4 block rows.
            if (static_cast<UINT64>(numRows[f]) != expectRows ||
                rowBytes[f] != tightPitch)
            {
                return E_FAIL;
            }
            const UINT64 pitch = layouts[f].Footprint.RowPitch;
            if (layouts[f].Footprint.Format != format || pitch < rowBytes[f])
                return E_FAIL;
            // Offset + (rows-1)*RowPitch + rowBytes <= stagingNeed,
            // overflow-safe. rows >= 1 here (expectRows != 0, equal).
            const UINT64 rows = static_cast<UINT64>(numRows[f]);
            if (pitch == 0)
                return E_FAIL;
            if ((rows - 1u) > (UINT64_MAX - rowBytes[f]) / pitch)
                return E_FAIL;
            const UINT64 extent = (rows - 1u) * pitch + rowBytes[f];
            if (layouts[f].Offset > stagingNeed ||
                extent > stagingNeed - layouts[f].Offset)
            {
                return E_FAIL;
            }
        }

        HRESULT hr = ensureBuffer(device, upload.staging_[slot],
            upload.stagingBytes_[slot], stagingNeed, upload.orphans_);
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(&texture));
            if (FAILED(hr) || !texture)
                return FAILED(hr) ? hr : E_FAIL;
        }

        void* cpu = nullptr;
        const D3D12_RANGE noRead{ 0, 0 }; // write-only: CPU never reads
        hr = upload.staging_[slot]->Map(0, &noRead, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        const std::uint8_t* srcFace = image.bytes.data();
        for (UINT f = 0; f < faces; ++f)
        {
            BYTE* dst = static_cast<BYTE*>(cpu) +
                layouts[f].Offset;
            const UINT64 dstPitch = layouts[f].Footprint.RowPitch;
            if (image.format == level_weather::Format::BC1 ||
                image.format == level_weather::Format::BC2 ||
                image.format == level_weather::Format::BC3)
            {
                // Block rows: (edge/4) rows of (edge/4)*blockBytes.
                const UINT blockRows = edge / 4u;
                const UINT64 srcPitch = tightFace /
                    static_cast<UINT64>(blockRows);
                for (UINT r = 0; r < blockRows; ++r)
                {
                    std::memcpy(dst + static_cast<std::size_t>(r) *
                        static_cast<std::size_t>(dstPitch),
                        srcFace + static_cast<std::size_t>(r) *
                        static_cast<std::size_t>(srcPitch),
                        static_cast<std::size_t>(srcPitch));
                }
            }
            else
            {
                for (UINT r = 0; r < edge; ++r)
                {
                    std::memcpy(dst + static_cast<std::size_t>(r) *
                        static_cast<std::size_t>(dstPitch),
                        srcFace + static_cast<std::size_t>(r) *
                        static_cast<std::size_t>(edge) * 4u,
                        static_cast<std::size_t>(edge) * 4u);
                }
            }
            srcFace += tightFace;
        }
        const D3D12_RANGE wrote{ 0, static_cast<SIZE_T>(stagingNeed) };
        upload.staging_[slot]->Unmap(0, &wrote);

        // Copies are recorded before any render target is bound (the
        // caller runs ensureUpload first), then the texture becomes a
        // readable input for the rest of the submission. The slot's
        // staging stays alive in the Upload; it is never released while
        // in flight, and no other slot writes it.
        for (UINT f = 0; f < faces; ++f)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = texture.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = f;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = upload.staging_[slot].Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = layouts[f];
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        const D3D12_RESOURCE_BARRIER toReadable = detail::transition(
            texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toReadable);

        // Slots 4..5 (environment cubes) are uploaded but never given an
        // SRV in this pass's 5-entry heap; the deferred pass binds them
        // itself from the Upload getter.
        if (slot < 2u * kSkySlots)
        {
            try
            {
                writeImageSrv(device, upload, slot, texture.Get(), cube);
            }
            catch (...)
            {
                return E_FAIL;
            }
        }

        // Fully ready: orphan the retired texture and adopt the new one
        // with the caller's shared_ptr owner (kept alive until the next
        // same-slot replacement or a fresh Upload).
        if (upload.textures_[slot])
            upload.orphans_.push_back(std::move(upload.textures_[slot]));
        upload.textures_[slot] = std::move(texture);
        upload.owners_[slot] = owner;
        return S_OK;
    }

    // Sampled readbacks sized to the record extent: one RGBA16F plane
    // each for the post-sky and post-cloud captures. Re-created (old
    // retired) on extent change; released on unsampled records. Stale
    // captures are impossible: record() invalidates the flags first.
    static HRESULT ensureReadbacks(ID3D12Device* device, UINT width,
        UINT height, bool sampled, Upload& upload)
    {
        if (!sampled)
        {
            for (unsigned i = 0; i < 2; ++i)
            {
                if (upload.readbacks_[i])
                {
                    upload.orphans_.push_back(
                        std::move(upload.readbacks_[i]));
                    upload.readbackBytes_[i] = 0;
                    upload.footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
                }
            }
            upload.capWidth_ = 0;
            upload.capHeight_ = 0;
            return S_OK;
        }
        if (upload.readbacks_[0] && upload.readbacks_[1] &&
            upload.capWidth_ == width && upload.capHeight_ == height)
        {
            return S_OK;
        }
        try
        {
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = width;
            desc.Height = height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = kScratchFormat;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            desc.Flags = D3D12_RESOURCE_FLAG_NONE;

            D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
            UINT numRows = 0;
            UINT64 rowBytes = 0;
            UINT64 total = 0;
            device->GetCopyableFootprints(&desc, 0, 1, 0, &layout,
                &numRows, &rowBytes, &total);
            if (total == 0 || total > kMaxReadbackBytes || numRows == 0)
                return E_FAIL;

            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC buf{};
            buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            buf.Width = total;
            buf.Height = 1;
            buf.DepthOrArraySize = 1;
            buf.MipLevels = 1;
            buf.Format = DXGI_FORMAT_UNKNOWN;
            buf.SampleDesc.Count = 1;
            buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            for (unsigned i = 0; i < 2; ++i)
            {
                Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
                HRESULT hr = device->CreateCommittedResource(&heap,
                    D3D12_HEAP_FLAG_NONE, &buf,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                    IID_PPV_ARGS(&fresh));
                if (FAILED(hr) || !fresh)
                    return FAILED(hr) ? hr : E_FAIL;
                if (upload.readbacks_[i])
                {
                    upload.orphans_.push_back(
                        std::move(upload.readbacks_[i]));
                }
                upload.readbacks_[i] = std::move(fresh);
                upload.footprints_[i] = layout.Footprint;
                upload.readbackBytes_[i] = total;
            }
            upload.capWidth_ = width;
            upload.capHeight_ = height;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Distinct per-layer constants: sky at +0, dome at +256.
    static HRESULT fillConstants(const level_weather::Stream& stream,
        Upload& upload)
    {
        if (!upload.constants_ || upload.device_ == nullptr)
            return R5_UNEXPECTED;
        try
        {
            static_assert(sizeof(level_weather::Constants) ==
                kLayerConstantsBytes);
            level_weather::Constants layers[2]{};
            std::memcpy(layers[0].wvp, stream.sky.wvp, sizeof(layers[0].wvp));
            layers[0].color = stream.sky.color;
            layers[0].wind = 0;
            layers[0].time = 0.0f;
            layers[0].pad0 = 0;
            std::memcpy(layers[1].wvp, stream.dome.wvp,
                sizeof(layers[1].wvp));
            layers[1].color = stream.dome.color;
            layers[1].wind = stream.wind;
            layers[1].time = stream.time;
            layers[1].pad0 = 0;

            void* cpu = nullptr;
            const D3D12_RANGE noRead{ 0, 0 }; // write-only
            HRESULT hr = upload.constants_->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            std::memcpy(cpu, layers, sizeof(layers));
            const D3D12_RANGE wrote{ 0, sizeof(layers) };
            upload.constants_->Unmap(0, &wrote);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Sky vertices/indices first, dome appended: the record draws match
    // these offsets (dome BaseVertexLocation/first-index offsets).
    static HRESULT fillGeometry(const level_weather::Stream& stream,
        Upload& upload)
    {
        if (!upload.vb_ || !upload.ib_)
            return R5_UNEXPECTED;
        try
        {
            const std::size_t skyVb =
                stream.sky.vertices.size() * sizeof(level_weather::Vertex);
            const std::size_t domeVb =
                stream.dome.vertices.size() * sizeof(level_weather::Vertex);
            const std::size_t skyIb =
                stream.sky.indices.size() * sizeof(std::uint16_t);
            const std::size_t domeIb =
                stream.dome.indices.size() * sizeof(std::uint16_t);

            void* cpu = nullptr;
            const D3D12_RANGE noRead{ 0, 0 }; // write-only
            HRESULT hr = upload.vb_->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            BYTE* dst = static_cast<BYTE*>(cpu);
            if (skyVb != 0)
            {
                std::memcpy(dst, stream.sky.vertices.data(), skyVb);
            }
            if (domeVb != 0)
            {
                std::memcpy(dst + skyVb, stream.dome.vertices.data(),
                    domeVb);
            }
            const D3D12_RANGE wroteVb{ 0, skyVb + domeVb };
            upload.vb_->Unmap(0, &wroteVb);

            const D3D12_RANGE noReadIb{ 0, 0 }; // write-only
            hr = upload.ib_->Map(0, &noReadIb, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            dst = static_cast<BYTE*>(cpu);
            if (skyIb != 0)
            {
                std::memcpy(dst, stream.sky.indices.data(), skyIb);
            }
            if (domeIb != 0)
            {
                std::memcpy(dst + skyIb, stream.dome.indices.data(),
                    domeIb);
            }
            const D3D12_RANGE wroteIb{ 0, skyIb + domeIb };
            upload.ib_->Unmap(0, &wroteIb);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // The per-call scratch SRV on heap slot t4. Rewritten every record:
    // sound because the Upload is only reused after its submission
    // retires, and scratch is never shared between views.
    static HRESULT bindScratchSrv(ID3D12Device* device,
        ID3D12Resource* scratch, Upload& upload)
    {
        if (device == nullptr || scratch == nullptr ||
            !upload.srvHeap_ || upload.srvStride_ == 0)
        {
            return E_INVALIDARG;
        }
        try
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = kScratchFormat;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping =
                D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MostDetailedMip = 0;
            srv.Texture2D.MipLevels = 1;
            srv.Texture2D.PlaneSlice = 0;
            srv.Texture2D.ResourceMinLODClamp = 0.0f;
            device->CreateShaderResourceView(scratch, &srv,
                heapCpu(upload, kScratchSlot));
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Copies scratch into a readback: caller transitions RT->COPY_SOURCE
    // around this, like the deferred LightTargets capture.
    static HRESULT capture(ID3D12GraphicsCommandList* list,
        ID3D12Resource* scratch, ID3D12Resource* readback,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint)
    {
        if (list == nullptr || scratch == nullptr || readback == nullptr)
            return E_INVALIDARG;
        try
        {
            D3D12_RESOURCE_BARRIER toCopy = detail::transition(scratch,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &toCopy);
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = readback;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint.Offset = 0;
            dst.PlacedFootprint.Footprint = footprint;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = scratch;
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            D3D12_RESOURCE_BARRIER toTarget = detail::transition(scratch,
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &toTarget);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    Microsoft::WRL::ComPtr<ID3DBlob> vsSky_;
    Microsoft::WRL::ComPtr<ID3DBlob> psSky_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsCloud_;
    Microsoft::WRL::ComPtr<ID3DBlob> psCloud_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsFull_;
    Microsoft::WRL::ComPtr<ID3DBlob> psFull_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoSky_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoCloud_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoFull_;
    ID3D12Device* device_ = nullptr; // compiling device; non-owned
    bool ready_ = false;
};

} // namespace r5::native

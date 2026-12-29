#pragma once

// r5_native_draw.h — tiny offscreen pipe draw (N1 milestone 3, "C").
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. Single render thread; record-only here (no waits,
// no per-frame Map/Unmap) and no exceptions escape.
//
// One Draw rides the hybrid NativeFrames ring next to the M2 Probe: one
// 4x4 RGBA8 offscreen render target plus one 4x4-copy readback per native
// slot (persistently mapped), one PipelineCache retained across resize
// epochs, exactly one PSO. At init/load the tiny FXC VS/PS pair is
// compiled once per device and requested from the cache twice — the
// second request is the hit check (size 1, hits 1) — and never looked up
// again (no hot lookup, no per-frame heap, compile, map or sync).
//
// Every frame, after the Probe's own exercise on the slot's still-open
// native list, one fullscreen triangle draws into the offscreen target:
// the pixel shader samples the actual M2 13x7 epoch texture through the
// Probe's freshly carved t0/s0 table (no duplicate per-slot SRV) at the
// centre of texel (5,3), and folds the frame serial from a 16-byte b0
// carved out of the slot's FrameArena into the red channel. The 4x4
// result is copied into the slot's readback with the stock viewport and
// scissor covering the whole target and valid default raster, depth,
// stencil and blend state. Nothing here is ever presented: no visible
// change to the game or to any claimed native geometry.
//
// The readback pixel is compared only at normal slot retirement or
// drain — once per verified serial, after the slot's fence retired, so no
// extra wait is ever added. Any identity, content or exhaustion failure
// poisons the draw with a sticky HRESULT: later frames fail closed.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "r5_native_arena.h"
#include "r5_native_frames.h"
#include "r5_native_pipeline.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

// Sampled M2 texel: centre of texel (kDrawTexelX, kDrawTexelY). The
// expected bytes below mirror Probe::fillExpected: R=(x*16)&0xFF,
// G=(y*32)&0xFF, B=((x+y)*8)&0xFF, A=255.
inline constexpr UINT kDrawTexelX = 5;
inline constexpr UINT kDrawTexelY = 3;
inline constexpr UINT kDrawTexWidth = 13;
inline constexpr UINT kDrawTexHeight = 7;
inline constexpr BYTE kDrawBaseR = static_cast<BYTE>((kDrawTexelX * 16u) & 0xFFu); // 80
inline constexpr BYTE kDrawBaseG = static_cast<BYTE>((kDrawTexelY * 32u) & 0xFFu); // 96
inline constexpr BYTE kDrawBaseB =
    static_cast<BYTE>(((kDrawTexelX + kDrawTexelY) * 8u) & 0xFFu); // 64

// Fullscreen triangle from SV_VertexID: no vertex buffers, no input
// layout, no bindings reflected.
inline constexpr char kDrawVsSrc[] = R"(float4 main(uint vid : SV_VertexID) : SV_Position
{
    float2 xy = float2((float)((vid << 1) & 2), (float)(vid & 2));
    return float4(xy * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
}
)";

// Samples the M2 epoch texture at the centre of texel (5,3) and folds
// the low byte of the frame serial into red. Math stays in integers
// after one exact round-trip (every byte value survives c*255+0.5 in
// float32, and the UNORM8 store rounds back), so the CPU expectation
// below matches the GPU pixel exactly.
inline constexpr char kDrawPsSrc[] = R"(Texture2D<float4> tex : register(t0);
SamplerState smp : register(s0);
cbuffer frame : register(b0)
{
    uint serial;
};
float4 main(float4 pos : SV_Position) : SV_Target0
{
    float4 c = tex.Sample(smp, float2((5.5f / 13.0f), (3.5f / 7.0f)));
    uint r = (uint)(c.r * 255.0f + 0.5f);
    uint g = (uint)(c.g * 255.0f + 0.5f);
    uint b = (uint)(c.b * 255.0f + 0.5f);
    r = (r + (serial & 0xFFu)) & 0xFFu;
    return float4(float(r) / 255.0f, float(g) / 255.0f, float(b) / 255.0f, 1.0f);
}
)";

class Draw
{
public:
    // Offscreen target edge (4x4 RGBA8) and the b0 upload size (one
    // 16-byte register; the arena slice is 256-byte zero-padded).
    static constexpr UINT kRTSize = 4;
    static constexpr UINT kCbBytes = 16;

    Draw() = default;
    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;

    // Compiles the VS/PS once, builds the cache (capacity 1), requests
    // the PSO twice (miss then hit check), and creates the shared 4x4
    // target plus one persistently mapped readback per ring slot. Fails
    // closed; a partial build releases itself and zeroes the cumulative
    // counters. Rejects re-init while live (reset() first); a reset()
    // fully destroys the cache object so a later init() starts fresh.
    HRESULT init(ID3D12Device* device)
    {
        reset();
        draws_ = verified_ = 0;
        if (device == nullptr)
            return E_INVALIDARG;

        HRESULT hr = compile(device);
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        D3D12_RESOURCE_DESC rtDesc{};
        rtDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rtDesc.Width = kRTSize;
        rtDesc.Height = kRTSize;
        rtDesc.DepthOrArraySize = 1;
        rtDesc.MipLevels = 1;
        rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rtDesc.SampleDesc.Count = 1;
        rtDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        rtDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rowCount = 0;
        UINT64 rowPitch = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&rtDesc, 0, 1, 0, &layout, &rowCount, &rowPitch, &totalBytes);
        if (rowCount != kRTSize || totalBytes == 0 || totalBytes > 64ull * 1024ull * 1024ull ||
            rowPitch < static_cast<UINT64>(kRTSize) * 4u)
        {
            reset();
            return R5_UNEXPECTED;
        }

        D3D12_HEAP_PROPERTIES defaultHeap{};
        defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
        hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &rtDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&rt_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
        rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvDesc.NumDescriptors = 1;
        hr = device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtv_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        rtvHandle_ = rtv_->GetCPUDescriptorHandleForHeapStart();
        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(rt_.Get(), &rtv, rtvHandle_);

        D3D12_HEAP_PROPERTIES readHeap{};
        readHeap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC readDesc{};
        readDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        readDesc.Width = totalBytes;
        readDesc.Height = 1;
        readDesc.DepthOrArraySize = 1;
        readDesc.MipLevels = 1;
        readDesc.Format = DXGI_FORMAT_UNKNOWN;
        readDesc.SampleDesc.Count = 1;
        readDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            hr = device->CreateCommittedResource(&readHeap, D3D12_HEAP_FLAG_NONE, &readDesc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback_[i]));
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            const D3D12_RANGE read{ 0, static_cast<SIZE_T>(totalBytes) };
            void* cpu = nullptr;
            hr = readback_[i]->Map(0, &read, &cpu);
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            readCpu_[i] = cpu;
        }

        foot_ = layout.Footprint;
        rows_ = rowCount;
        rowPitch_ = layout.Footprint.RowPitch;

        try
        {
            cache_.emplace();
        }
        catch (...)
        {
            reset();
            return E_OUTOFMEMORY;
        }
        hr = cache_->init(device, 1);
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillDesc(desc);
        const std::vector<ShaderBinding> vsBind;
        const std::vector<ShaderBinding> psBind = {
            { "frame", D3D_SIT_CBUFFER, 0, 1, 0, kCbBytes },
            { "tex", D3D_SIT_TEXTURE, 0, 1, D3D_SRV_DIMENSION_TEXTURE2D, 0 },
            { "smp", D3D_SIT_SAMPLER, 0, 1, 0, 0 },
        };
        ID3D12PipelineState* pso = nullptr;
        hr = cache_->get(desc, vsBind, psBind, &pso);
        if (FAILED(hr) || pso == nullptr)
        {
            reset();
            return FAILED(hr) ? hr : E_FAIL;
        }
        // Init re-request: must be the same PSO via the hit path.
        ID3D12PipelineState* again = nullptr;
        hr = cache_->get(desc, vsBind, psBind, &again);
        if (FAILED(hr) || again != pso)
        {
            reset();
            return FAILED(hr) ? hr : E_FAIL;
        }
        pso_ = pso;
        rtState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
        initialized_ = true;
        return S_OK;
    }

    // Releases everything (valid after idle); the borrowed PSO dangles.
    // The cache object itself is destroyed so init() may run again.
    // Cumulative counters survive for shutdown evidence; init() zeroes
    // them. Idempotent.
    void reset() noexcept
    {
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            if (readCpu_[i] != nullptr)
            {
                if (readback_[i])
                {
                    const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes
                    readback_[i]->Unmap(0, &wrote);
                }
                readCpu_[i] = nullptr;
            }
            readback_[i].Reset();
            pending_[i] = false;
            serial_[i] = 0;
        }
        pso_ = nullptr;
        cache_.reset();
        vs_.Reset();
        ps_.Reset();
        rtv_.Reset();
        rt_.Reset();
        foot_ = D3D12_SUBRESOURCE_FOOTPRINT{};
        rows_ = 0;
        rowPitch_ = 0;
        rtState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
        current_ = kNativeFrameSlots;
        currentSerial_ = 0;
        initialized_ = false;
        brokenHr_ = S_OK;
    }

    bool initialized() const { return initialized_; }
    bool healthy() const { return initialized_ && SUCCEEDED(brokenHr_); }
    void poison(HRESULT hr)
    {
        if (SUCCEEDED(brokenHr_) && FAILED(hr))
            brokenHr_ = hr;
    }

    unsigned long long draws() const { return draws_; }
    unsigned long long verified() const { return verified_; }
    UINT psos() const { return cache_.has_value() ? cache_->size() : 0; }
    UINT64 hits() const { return cache_.has_value() ? cache_->hits() : 0; }

    // Records this frame's draw onto the slot's still-open native list
    // after the Probe's own exercise: verifies the slot's retired pixel
    // first (exactly once per serial — the ring wait in NativeFrames
    // already retired it, so no extra wait here), carves the 16-byte b0
    // from the slot arena, then draws and copies the 4x4 result into
    // the slot readback. `srv` is the Probe's freshly carved t0 table
    // (reused, never duplicated). Fails closed with a sticky HRESULT.
    HRESULT beginFrame(ID3D12GraphicsCommandList* list, unsigned slot, unsigned long long serial,
        FrameArena* arena, const Table& srv)
    {
        if (!open(list, slot, arena, srv))
            return openHr(list, slot, arena, srv);
        if (current_ < kNativeFrameSlots)
            return R5_UNEXPECTED; // previous frame never committed nor abandoned
        if (pending_[slot])
        {
            if (const HRESULT hr = verifySlot(slot); FAILED(hr))
            {
                poison(hr);
                return hr;
            }
            ++verified_;
            pending_[slot] = false;
        }
        if (rtState_ != D3D12_RESOURCE_STATE_RENDER_TARGET)
        {
            poison(R5_UNEXPECTED);
            return R5_UNEXPECTED;
        }
        const UINT serial32 = static_cast<UINT>(serial & 0xFFFFFFFFull);
        const UINT cbData[4] = { serial32, 0, 0, 0 };
        UploadSlice cb{};
        HRESULT hr = arena->constants(cbData, sizeof cbData, cb);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        record(list, slot, srv, cb);
        current_ = slot;
        currentSerial_ = serial32;
        return S_OK;
    }

    // Seals the frame with the real submission fence and counts the
    // committed draw. Call once per successful submit.
    HRESULT commit(UINT64 signalled)
    {
        if (!initialized_ || FAILED(brokenHr_))
            return FAILED(brokenHr_) ? brokenHr_ : R5_UNEXPECTED;
        if (current_ >= kNativeFrameSlots)
            return R5_UNEXPECTED;
        if (signalled == 0 || signalled == UINT64_MAX)
        {
            poison(E_INVALIDARG);
            return E_INVALIDARG;
        }
        pending_[current_] = true;
        serial_[current_] = currentSerial_;
        ++draws_;
        current_ = kNativeFrameSlots;
        return S_OK;
    }

    // Rolls back a frame whose lists never executed. The recorded draw
    // never ran, so the shared target state is still valid — but the
    // frame's serial must never verify later: poison unconditionally,
    // mirroring the Probe, instead of silently continuing.
    void abandon()
    {
        if (!initialized_ || current_ >= kNativeFrameSlots)
            return;
        current_ = kNativeFrameSlots;
        currentSerial_ = 0;
        poison(E_ABORT);
    }

    // Verifies every pending slot while the queue is known idle. Keeps
    // verifying after a failure but returns the first HRESULT.
    HRESULT drain(UINT64 /*completed*/)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!initialized_)
            return S_OK;
        HRESULT first = S_OK;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            if (!pending_[i])
                continue;
            const HRESULT hr = verifySlot(i);
            if (FAILED(hr))
            {
                poison(hr);
                if (SUCCEEDED(first))
                    first = hr;
                continue;
            }
            ++verified_;
            pending_[i] = false;
        }
        return first;
    }

private:
    // Compiles the embedded VS/PS pair once per device. FXC failures
    // propagate; nothing is published on failure.
    HRESULT compile(ID3D12Device* device)
    {
        if (device == nullptr)
            return E_INVALIDARG;
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(kDrawVsSrc, sizeof kDrawVsSrc, "r5_draw_vs", nullptr, nullptr,
            "main", "vs_5_0", flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(kDrawPsSrc, sizeof kDrawPsSrc, "r5_draw_ps", nullptr, nullptr, "main",
            "ps_5_0", flags, 0, &ps_, &errors);
        if (FAILED(hr) || !ps_ || ps_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    // One PSO description for the whole process lifetime: stock
    // viewport-sized 4x4 target, no input layout, valid default raster,
    // depth (disabled), stencil (disabled) and blend (all off) state.
    void fillDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        desc.pRootSignature = cache_->root();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.NumElements = 0;
        desc.InputLayout.pInputElementDescs = nullptr;
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (int i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOp = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].SrcBlendAlpha = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlendAlpha = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOpAlpha = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp = D3D12_LOGIC_OP_NOOP;
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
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
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        desc.DepthStencilState.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    bool open(ID3D12GraphicsCommandList* list, unsigned slot, FrameArena* arena,
        const Table& srv) const
    {
        return initialized_ && SUCCEEDED(brokenHr_) && list != nullptr && slot < kNativeFrameSlots &&
            arena != nullptr && srv.heap != nullptr && srv.gpu.ptr != 0 && srv.count >= 1 &&
            pso_ != nullptr && rt_ && rtv_;
    }

    HRESULT openHr(ID3D12GraphicsCommandList*, unsigned, FrameArena*, const Table&) const
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        return E_INVALIDARG;
    }

    // Records the draw: root signature + PSO, b0 + reused t0 table,
    // fullscreen triangle into the 4x4 target, then the target back to a
    // copy and out to the slot readback, ending in RENDER_TARGET again.
    void record(ID3D12GraphicsCommandList* list, unsigned slot, const Table& srv, const UploadSlice& cb)
    {
        ID3D12DescriptorHeap* heaps[] = { srv.heap };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(cache_->root());
        list->SetPipelineState(pso_);
        list->SetGraphicsRootConstantBufferView(0, cb.gpu);
        list->SetGraphicsRootDescriptorTable(1, srv.gpu);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_VIEWPORT vp{};
        vp.Width = static_cast<float>(kRTSize);
        vp.Height = static_cast<float>(kRTSize);
        vp.MaxDepth = 1.0f;
        list->RSSetViewports(1, &vp);
        const D3D12_RECT sc{ 0, 0, static_cast<LONG>(kRTSize), static_cast<LONG>(kRTSize) };
        list->RSSetScissorRects(1, &sc);
        list->OMSetRenderTargets(1, &rtvHandle_, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);
        const D3D12_RESOURCE_BARRIER toCopy =
            transition(rt_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &toCopy);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback_[slot].Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = 0;
        dst.PlacedFootprint.Footprint = foot_;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = rt_.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        const D3D12_RESOURCE_BARRIER toTarget =
            transition(rt_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &toTarget);
    }

    // Compares the slot's retired readback against the exact expected
    // pixel for its serial: every one of the 4x4 pixels must equal the
    // sampled M2 texel with the serial's low byte folded into red. Call
    // only after the slot's fence retired. Never waits, never maps.
    HRESULT verifySlot(unsigned slot) const
    {
        if (slot >= kNativeFrameSlots || readCpu_[slot] == nullptr || rows_ != kRTSize ||
            rowPitch_ < static_cast<UINT64>(kRTSize) * 4u)
            return R5_UNEXPECTED;
        const BYTE want[4] = {
            static_cast<BYTE>((static_cast<UINT>(kDrawBaseR) + (serial_[slot] & 0xFFu)) & 0xFFu),
            kDrawBaseG,
            kDrawBaseB,
            255,
        };
        BYTE row[kRTSize * 4];
        for (UINT x = 0; x < kRTSize; ++x)
            std::memcpy(row + static_cast<size_t>(x) * 4u, want, sizeof want);
        const BYTE* base = static_cast<const BYTE*>(readCpu_[slot]);
        for (UINT r = 0; r < rows_; ++r)
        {
            const BYTE* got = base + static_cast<size_t>(r) * static_cast<size_t>(rowPitch_);
            if (std::memcmp(got, row, sizeof row) != 0)
                return E_FAIL;
        }
        return S_OK;
    }

    // The borrowed PSO stays valid until reset(): the cache object owns
    // it and is destroyed only there. std::optional (not reset()) so a
    // destroyed Draw genuinely releases the cache/device and a later
    // init() starts fresh — while resize epochs never touch it.
    std::optional<PipelineCache> cache_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12PipelineState* pso_ = nullptr; // borrowed from cache_
    Microsoft::WRL::ComPtr<ID3D12Resource> rt_; // shared 4x4 offscreen target
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_;
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle_{};
    D3D12_RESOURCE_STATES rtState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
    D3D12_SUBRESOURCE_FOOTPRINT foot_{};
    UINT rows_ = 0;
    UINT64 rowPitch_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_[kNativeFrameSlots];
    void* readCpu_[kNativeFrameSlots]{};
    bool pending_[kNativeFrameSlots]{};
    UINT serial_[kNativeFrameSlots]{};
    unsigned current_ = kNativeFrameSlots;
    UINT currentSerial_ = 0;
    bool initialized_ = false;
    HRESULT brokenHr_ = S_OK;
    unsigned long long draws_ = 0;
    unsigned long long verified_ = 0;
};

} // namespace r5::native

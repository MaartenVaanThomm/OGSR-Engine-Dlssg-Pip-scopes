// Native rain streaks, splashes and thunderbolt: drawn on the lit scene before the forward
// pass, where R4's render_forward draws them first. Author: Claude Sonnet 5.6.
// The caller holds ParticlePass::GammaScope: scene reads and blends are encoded.
// Splashes are effects\rain_splash (refract a pre-draw scene copy); the rest are
// additive, and effects\flare gradients clip near the camera. Streaks are
// effects\rain: they sample the previous frame's blur_4 and the light accumulator.
#pragma once

#include "r5_native_sampler.h"
#include "../../Include/level_storm.h"
#include "r5_native_arena.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <map>
#include <vector>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kStormShader[] = R"(
cbuffer C : register(b0) { row_major float4x4 vp; float4 setup; float4 hemi; };
Texture2D base : register(t0);
Texture2D position : register(t1);
Texture2D scene : register(t2);
Texture2D accum : register(t3);
Texture2D blur : register(t4);
SamplerState aniso : register(s0);
SamplerState pointClamp : register(s1);
SamplerState linearClamp : register(s2);
struct In { float3 pos : POSITION; float4 color : COLOR; float2 uv : TEXCOORD0; };
struct V { float4 pos : SV_Position; float4 color : COLOR; float2 uv : TEXCOORD0; float w : TEXCOORD1; };
V VSMain(In i)
{
    V o;
    o.pos = mul(float4(i.pos, 1), vp);
    o.color = i.color;
    o.uv = i.uv;
    o.w = o.pos.w;
    return o;
}
float4 PSSplash(V i) : SV_Target
{
    float2 size;
    scene.GetDimensions(size.x, size.y);
    float4 n = base.Sample(aniso, i.uv);
    n.xy = n.xy * 2.0f - 1.0f;
    n.xy = normalize(float3(n.xy * 0.05f * setup.y, 1.0f)).xy;
    float3 screen = scene.Sample(pointClamp, saturate(i.pos.xy / size + n.xy)).rgb;
    return float4(screen, n.w * setup.x);
}
float4 PSStreak(V i) : SV_Target
{
    float2 size;
    position.GetDimensions(size.x, size.y);
    float2 tc = i.pos.xy / size;
    float light = saturate(dot(hemi.rgb, float3(1.0f, 1.0f, 1.0f)));
    float4 n = base.Sample(linearClamp, i.uv);
    n.xy = n.xy * 2.0f - 1.0f;
    float4 offset = float4(n.xy * 0.0125f, n.xy);
    offset.xy = normalize(float3(offset.xy * setup.z, 1.0f)).xy;
    offset.zw = normalize(float3(offset.zw * (0.2f + light * 0.5f), 1.0f)).xy;
    if (hemi.w > 0.5f)
    {
        float depth = position.Sample(pointClamp, saturate(tc + offset.xy)).z;
        offset.xy *= (i.w < depth || depth <= 0.001f) ? 1.0f : 0.0f;
    }
    // R4 blur_4 is RGBA8 of the encoded image; the native blur is linear.
    float3 screen = saturate(pow(max(blur.Sample(pointClamp, saturate(tc + offset.xy)).rgb, 0.0f), 1.0f / 2.2f));
    if (hemi.w > 1.5f)
    {
        float3 reflection = accum.Sample(pointClamp, saturate(tc + offset.zw)).rgb;
        screen += reflection * (3.0f + (1.0f - light) * 15.0f) * setup.w;
    }
    screen += hemi.rgb * setup.y;
    return float4(saturate(screen), n.w * setup.x);
}
float4 PSAdditive(V i) : SV_Target { return base.Sample(aniso, i.uv) * i.color; }
float4 PSFlare(V i) : SV_Target
{
    float depth = position.Load(int3(i.pos.xy, 0)).z;
    if (depth < 0.01f)
        depth = 100000.0f;
    clip(depth - 1.7f);
    return base.Sample(aniso, i.uv) * i.color;
}
)";

class StormPass
{
public:
    // scene is in RENDER_TARGET, position in PIXEL_SHADER_RESOURCE, depth in
    // DEPTH_WRITE (tested, never written). States are restored.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena,
        ID3D12Resource* scene, D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv, ID3D12Resource* position,
        D3D12_CPU_DESCRIPTOR_HANDLE depth, const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        const float viewProjection[16], const level_storm::Frame& frame,
        ID3D12Resource* accum = nullptr, ID3D12Resource* previousBlur = nullptr)
    {
        if (!device || !list || !scene || !position || !sceneRtv.ptr || !depth.ptr ||
            frame.draws.empty() || frame.draws.size() > kMaxDraws || frame.vertices.empty() || frame.indices.empty())
            return R5_UNEXPECTED;
        const auto sceneDesc = scene->GetDesc();
        HRESULT hr = ensure(device, sceneDesc.Format);
        if (FAILED(hr))
            return hr;

        bool splash = false;
        for (const auto& draw : frame.draws)
        {
            if (!draw.texture || draw.firstIndex + draw.indexCount > frame.indices.size() ||
                draw.baseVertex >= frame.vertices.size())
                return E_FAIL; // fail closed: an R4 draw would be silently missing
            hr = upload(device, list, draw.texture);
            if (FAILED(hr))
                return hr;
            splash = splash || draw.kind == level_storm::Kind::Splash;
        }

        const size_t vertexBytes = frame.vertices.size() * sizeof(level_storm::Vertex);
        const size_t indexBytes = frame.indices.size() * sizeof(std::uint16_t);
        UploadSlice vertices{}, indices{};
        hr = arena.upload(vertexBytes, 16, vertices);
        if (FAILED(hr))
            return hr;
        hr = arena.upload(indexBytes, 16, indices);
        if (FAILED(hr))
            return hr;
        std::memcpy(vertices.cpu, frame.vertices.data(), vertexBytes);
        std::memcpy(indices.cpu, frame.indices.data(), indexBytes);

        const unsigned slot = next_++ % kSlots;
        if (splash)
        {
            hr = snapshot(device, list, slot, scene, sceneDesc);
            if (FAILED(hr))
                return hr;
        }

        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        float constants[24]{};
        std::memcpy(constants, viewProjection, 16 * sizeof(float));
        list->SetGraphicsRoot32BitConstants(0, 24, constants, 0);
        list->OMSetRenderTargets(1, &sceneRtv, FALSE, &depth);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D12_VERTEX_BUFFER_VIEW vbv{vertices.gpu, static_cast<UINT>(vertexBytes), sizeof(level_storm::Vertex)};
        const D3D12_INDEX_BUFFER_VIEW ibv{indices.gpu, static_cast<UINT>(indexBytes), DXGI_FORMAT_R16_UINT};
        list->IASetVertexBuffers(0, 1, &vbv);
        list->IASetIndexBuffer(&ibv);

        for (size_t i = 0; i < frame.draws.size(); ++i)
        {
            const auto& draw = frame.draws[i];
            const UINT first = static_cast<UINT>(slot * kMaxDraws + i) * kSrvs;
            auto cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
            cpu.ptr += SIZE_T(first) * srvStride_;
            ID3D12Resource* base = textures_.at(draw.texture).texture.Get();
            // A missing accumulator or first-frame blur reads black.
            for (ID3D12Resource* resource : {base, position, splash ? snapshots_[slot].Get() : nullptr,
                     accum, previousBlur})
            {
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.Texture2D.MipLevels = 1;
                if (resource)
                {
                    const auto source = resource->GetDesc();
                    srv.Format = source.Format;
                    srv.Texture2D.MipLevels = source.MipLevels;
                }
                device->CreateShaderResourceView(resource, &srv, cpu);
                cpu.ptr += srvStride_;
            }
            auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
            table.ptr += UINT64(first) * srvStride_;
            list->SetPipelineState(pso_[static_cast<size_t>(draw.kind)].Get());
            float params[8];
            std::memcpy(params, draw.setup, sizeof(draw.setup));
            std::memcpy(params + 4, draw.hemi, sizeof(draw.hemi));
            list->SetGraphicsRoot32BitConstants(0, 8, params, 16);
            list->SetGraphicsRootDescriptorTable(1, table);
            list->DrawIndexedInstanced(draw.indexCount, 1, draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);
        }
        return S_OK;
    }

    void reset() { *this = StormPass{}; }

    // Also used by PuddlePass for its textures and scene copy.
    static constexpr unsigned kSlots = 8;
    using Image = std::shared_ptr<const level_post_pp::NoiseImage>;
    ID3D12Resource* copyOf(unsigned slot) const noexcept { return snapshots_[slot].Get(); }
    ID3D12Resource* texture(const Image& image) const { return textures_.at(image).texture.Get(); }

private:
    static constexpr size_t kMaxDraws = level_storm::kMaxDraws;
    static constexpr UINT kSrvs = 5;
    static constexpr int kKinds = 4;

    struct Texture
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> texture, upload;
    };

    static D3D12_RESOURCE_BARRIER barrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES from,
        D3D12_RESOURCE_STATES to)
    {
        D3D12_RESOURCE_BARRIER result{};
        result.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        result.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        return result;
    }

public:
    HRESULT snapshot(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slot,
        ID3D12Resource* scene, const D3D12_RESOURCE_DESC& desc)
    {
        auto& copy = snapshots_[slot];
        if (copy && (copy->GetDesc().Width != desc.Width || copy->GetDesc().Height != desc.Height))
            copy.Reset();
        if (!copy)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            auto own = desc;
            own.Flags = D3D12_RESOURCE_FLAG_NONE;
            const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &own,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&copy));
            if (FAILED(hr))
                return hr;
        }
        D3D12_RESOURCE_BARRIER enter[] = {
            barrier(scene, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
            barrier(copy.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST)};
        list->ResourceBarrier(2, enter);
        list->CopyResource(copy.Get(), scene);
        D3D12_RESOURCE_BARRIER leave[] = {
            barrier(scene, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
            barrier(copy.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        list->ResourceBarrier(2, leave);
        return S_OK;
    }

    // A few small effect textures per session; kept with their upload buffers.
    // ponytail: assumes the recording list is submitted; an abandoned first list
    // leaves one texture empty. Share r5_native_live.h's commit tracking if seen.
    HRESULT upload(ID3D12Device* device, ID3D12GraphicsCommandList* list, const Image& image)
    {
        if (textures_.count(image))
            return S_OK;
        constexpr UINT kMaxMips = 15;
        if (image->mips.empty() || image->mips.size() > kMaxMips)
            return R5_UNEXPECTED;
        const auto mips = static_cast<UINT>(image->mips.size());
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = image->width;
        desc.Height = image->height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = static_cast<UINT16>(mips);
        desc.Format = static_cast<DXGI_FORMAT>(image->dxgiFormat);
        desc.SampleDesc.Count = 1;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layouts[kMaxMips]{};
        UINT rows[kMaxMips]{};
        UINT64 rowBytes[kMaxMips]{};
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, mips, 0, layouts, rows, rowBytes, &bytes);
        if (!bytes || bytes == UINT64_MAX)
            return R5_UNEXPECTED;
        for (UINT mip = 0; mip < mips; ++mip)
        {
            const auto& src = image->mips[mip];
            if (!rows[mip] || src.rowPitch < rowBytes[mip] || src.bytes.size() / rows[mip] < src.rowPitch)
                return R5_UNEXPECTED;
        }
        Texture result;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result.texture));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&result.upload));
        if (FAILED(hr))
            return hr;
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        hr = result.upload->Map(0, &noRead, &mapped);
        if (FAILED(hr))
            return hr;
        for (UINT mip = 0; mip < mips; ++mip)
        {
            const auto& src = image->mips[mip];
            auto* dst = static_cast<BYTE*>(mapped) + layouts[mip].Offset;
            for (UINT row = 0; row < rows[mip]; ++row)
                std::memcpy(dst + size_t(row) * layouts[mip].Footprint.RowPitch,
                    src.bytes.data() + size_t(row) * src.rowPitch, static_cast<size_t>(rowBytes[mip]));
        }
        result.upload->Unmap(0, nullptr);
        for (UINT mip = 0; mip < mips; ++mip)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = result.texture.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = mip;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = result.upload.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = layouts[mip];
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        const auto toSrv = barrier(result.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
        textures_.emplace(image, std::move(result));
        return S_OK;
    }

private:
    HRESULT ensure(ID3D12Device* device, DXGI_FORMAT format)
    {
        if (pso_[0])
            return format == psoFormat_ ? S_OK : E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        const auto compile = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
            return r5_shader::compile(kStormShader, sizeof(kStormShader) - 1, "r5_native_storm.h", nullptr, nullptr,
                entry, target, flags, 0, &out, nullptr);
        };
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps[kKinds], blob;
        HRESULT hr = compile("VSMain", "vs_5_0", vs);
        const char* entries[kKinds] = {"PSSplash", "PSAdditive", "PSFlare", "PSStreak"};
        for (int i = 0; i < kKinds && SUCCEEDED(hr); ++i)
            hr = compile(entries[i], "ps_5_0", ps[i]);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 24;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC samplers[3]{};
        samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[0].MaxAnisotropy = 8;
        samplers[0].MipLODBias = r5_sampler::mainMipBias();
        samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[2].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        samplers[2].AddressU = samplers[2].AddressV = samplers[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        for (UINT i = 0; i < 3; ++i)
        {
            samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[i].MaxLOD = i == 2 ? 0.f : D3D12_FLOAT32_MAX; // smp_rtlinear: top mip
            samplers[i].ShaderRegister = i;
            samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 3, samplers,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;

        const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
        for (int i = 0; i < kKinds; ++i)
        {
            const bool splash = i == static_cast<int>(level_storm::Kind::Splash);
            const bool alphaBlend = splash || i == static_cast<int>(level_storm::Kind::Streak);
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
            pipeline.pRootSignature = root_.Get();
            pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
            pipeline.PS = {ps[i]->GetBufferPointer(), ps[i]->GetBufferSize()};
            pipeline.InputLayout = {layout, 3};
            auto& blend = pipeline.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            blend.DestBlend = alphaBlend ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ONE;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
            blend.DestBlendAlpha = blend.DestBlend;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            pipeline.SampleMask = UINT_MAX;
            pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pipeline.RasterizerState.CullMode = splash ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
            pipeline.RasterizerState.DepthClipEnable = TRUE;
            pipeline.DepthStencilState.DepthEnable = TRUE;
            pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pipeline.NumRenderTargets = 1;
            pipeline.RTVFormats[0] = format;
            pipeline.DSVFormat = DXGI_FORMAT_D32_FLOAT;
            pipeline.SampleDesc.Count = 1;
            hr = r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(pso_[i].ReleaseAndGetAddressOf()));
            if (FAILED(hr))
                return hr;
        }

        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            static_cast<UINT>(kSlots * kMaxDraws * kSrvs), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(srvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        psoFormat_ = format;
        return S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[kKinds];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> snapshots_[kSlots];
    std::map<Image, Texture> textures_;
    UINT srvStride_ = 0;
    unsigned next_ = 0;
    DXGI_FORMAT psoFormat_ = DXGI_FORMAT_UNKNOWN;
};
} // namespace r5::native

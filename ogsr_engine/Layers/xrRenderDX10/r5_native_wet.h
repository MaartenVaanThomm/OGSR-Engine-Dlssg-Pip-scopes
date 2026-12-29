// R4 wet surfaces (rain_patch_normal, rain_apply_normal, rain_apply_gloss) on the
// native G-buffer before any lighting. Author: Claude Sonnet 5.6.
// The position plane holds the octahedral view normal in xy, so apply_normal
// writes RG only, as R4 does. Albedo is multiplied and gloss added by blending.
#pragma once

#include "r5_native_sampler.h"
#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_storm.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <initializer_list>
#include <map>
#include <string>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
// Prepended: level_gbuffer::source (EncodeNormal, DecodeNormal, DecodeSurface).
inline constexpr char kWetShader[] = R"(
cbuffer C : register(b0)
{
    row_major float4x4 viewToMap;
    row_major float4x4 viewToWorld;
    row_major float4x4 viewMatrix;
    row_major float4x4 projection;
    float4 rain;      // density, wetness, time, PCF step
    float4 ripples;
    float4 waterfall;
    float4 range;     // near, far, has ripples
};
Texture2D positionData : register(t0);
Texture2D albedoGloss : register(t1);
Texture2D<float> rainMap : register(t2);
Texture2D rippleTex : register(t3);
Texture2D waterfallTex : register(t4);
Texture2D patched : register(t5);
SamplerState linearWrap : register(s0);
SamplerState anisoWrap : register(s1);
SamplerComparisonState compareSampler : register(s2);

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float2 Hash22(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * float3(.1031, .1030, .0973));
    p3 += dot(p3, p3.yzx + 19.19);
    return frac((p3.xx + p3.yz) * p3.zy);
}
float2 ProcessRipples(float4 r, float3 setup)
{
    float2 n = r.yz * 2.0 - 1.0;
    float rfrac = frac(r.w + rain.z * setup.x);
    float timeFrac = rfrac - 1.0f + r.x;
    float freq = clamp(timeFrac * setup.z, 0.0f, 4.0);
    float factor = saturate(0.7f - rfrac) * r.x * sin(freq * 3.141592f);
    factor *= smoothstep(4.0f, 0, freq);
    return n * (factor * setup.y);
}
float2 RainRipples(float2 uvs, float3 setup, float depth)
{
    float dist = 15.0f - depth;
    if (dist < 0 || range.z < 0.5f)
        return 0;
    float4 l0 = rippleTex.Sample(linearWrap, uvs);
    float4 l1 = rippleTex.Sample(linearWrap, uvs * 0.61f + float2(0.5f, 0.25f));
    float4 l2 = rippleTex.Sample(linearWrap, uvs * 0.87f + float2(0.31f, 0.5f));
    float2 result = ProcessRipples(l0, float3(1.05f * setup.x, setup.yz)) +
        ProcessRipples(l1, float3(1.31f * setup.x, setup.yz)) +
        ProcessRipples(l2, float3(1.58f * setup.x, setup.yz));
    result *= dist * 0.0666f;
    return clamp(result, -1.0f, 1.0f);
}
float3 WaterFall(float2 tc)
{
    const float columns = 50;
    const float columnScale = 1.0 / columns;
    float2 original = tc * waterfall.x;
    float2 columnTc = float2(frac(original.x * columns), original.y);
    float id = ceil(original.x * columns);
    float offset = Hash22(float2(id, 1.0)).x;
    offset = offset < waterfall.z ? offset * 3.0f : offset;
    offset += rain.z * offset * waterfall.y;
    float3 water = waterfallTex.Sample(anisoWrap,
        columnTc * float2(columnScale, 1.0f) + float2(columnScale * id, offset)).xyz;
    water = water.xzy * 2.0f - 1.0f;
    return water * (waterfall.w * clamp(rain.x, 0.1f, 1.f));
}
float Cover4(float4 tc)
{
    tc.xyz /= tc.w;
    float sum = 0;
    const float2 offsets[4] = {float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, 1)};
    for (int i = 0; i < 4; ++i)
        sum += rainMap.SampleCmpLevelZero(compareSampler, tc.xy + offsets[i] * rain.w, tc.z);
    return sum / 4.0;
}
// R4 draws at depth = wet far with zfunc greater: sky and farther pixels keep.
float4 Surface(float4 pos, out float2 size)
{
    positionData.GetDimensions(size.x, size.y);
    float4 p = positionData.Load(int3(pos.xy, 0));
    clip(p.z <= 0.0f || p.z >= range.y ? -1 : 1);
    return p;
}

float4 PSPatch(float4 pos : SV_Position) : SV_Target
{
    float2 size;
    float4 data = Surface(pos, size);
    float2 ndc = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2);
    float3 P = float3((ndc.x - projection._31) * data.z / projection._11,
        (ndc.y - projection._32) * data.z / projection._22, data.z);
    float3 N = DecodeNormal(data.xy);
    float2 surface = DecodeSurface(data.w);
    float gloss = albedoGloss.Load(int3(pos.xy, 0)).a;

    float3 world = mul(float4(P, 1), viewToWorld).xyz;
    float3 worldN = mul(N, (float3x3)viewToWorld);
    float cover = Cover4(mul(float4(P, 1), viewToMap)) * saturate(surface.x * 10.0f);

    float len = length(P);
    bool flora = abs(surface.y - 0.15) < 0.04f;
    bool terrain = abs(surface.y - 0.95) < 0.04f;
    float wetness = saturate(rain.y * 2.0f);
    float rainInt = clamp(rain.x * ripples.y, ripples.z * (rain.x > 0), 2.0f);

    float3 splash = 0;
    if (len < 25.0f)
        splash.xy = RainRipples(world.xz * ripples.x, float3(rainInt, ripples.w, 6), P.z);
    float3 weights = worldN * !flora;
    float3 fallX = WaterFall(world.zy);
    float3 fallZ = WaterFall(world.xy);
    float3 water = splash * smoothstep(0.75f, 0.8f, weights.y);
    weights.xz = saturate(abs(weights.xz) - 0.15f);
    weights.xz *= float2(weights.x > weights.z, weights.x < weights.z);
    water += fallX.yxz * weights.x;
    water += fallZ.zxy * weights.z;
    float hud = smoothstep(1.0f, 1.3f, len + (terrain * 1.3f)) * !flora;
    water *= hud * saturate(rainInt) * cover;
    water = mul(water, (float3x3)viewMatrix);
    N = normalize(N + water);

    float outGloss = (0.15f + saturate(rainInt) * 0.05) * wetness;
    cover += smoothstep(range.y - 20, range.y, P.z);
    outGloss *= hud * saturate(cover + (gloss > 0.3f));
    outGloss = (terrain && gloss > 0.3f) ? 0.15f : outGloss;
    outGloss *= saturate(weights.y * 1.5f);
    outGloss *= smoothstep(250, 200, len);
    return float4(N, outGloss);
}
float4 PSNormal(float4 pos : SV_Position) : SV_Target
{
    float2 size;
    Surface(pos, size);
    return float4(EncodeNormal(normalize(patched.Load(int3(pos.xy, 0)).xyz)), 0, 0);
}
float4 PSGloss(float4 pos : SV_Position) : SV_Target
{
    float2 size;
    Surface(pos, size);
    float gloss = patched.Load(int3(pos.xy, 0)).a;
    float intensity = 1 - sqrt(max(gloss, 0.0f)) + rain.x / 2;
    return float4(intensity, intensity, intensity, gloss);
}
)";

class WetPass
{
public:
    // The rain map for this list's casters, in DEPTH_WRITE. apply() consumes it.
    HRESULT prepareMap(ID3D12Device* device, UINT edge, D3D12_CPU_DESCRIPTOR_HANDLE& dsv)
    {
        ready_ = false;
        if (!device || !edge)
            return E_INVALIDARG;
        if (!map_ || edge_ != edge)
        {
            // ponytail: rain map size only changes with r__smap_rain_size at
            // startup; releasing here assumes no list still references it.
            auto desc = texture(edge, edge, DXGI_FORMAT_R24G8_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
            D3D12_CLEAR_VALUE clear{};
            clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            clear.DepthStencil.Depth = 1.f;
            HRESULT hr = create(device, desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, map_);
            if (FAILED(hr))
                return hr;
            const D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1,
                D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
            hr = device->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(dsvHeap_.ReleaseAndGetAddressOf()));
            if (FAILED(hr))
                return hr;
            D3D12_DEPTH_STENCIL_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            device->CreateDepthStencilView(map_.Get(), &view, dsvHeap_->GetCPUDescriptorHandleForHeapStart());
            edge_ = edge;
        }
        dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
        return S_OK;
    }
    void mapRecorded() noexcept { ready_ = true; }

    // position and albedo are in RENDER_TARGET and are left there. S_FALSE: no
    // map was recorded for this list.
    HRESULT apply(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* position,
        D3D12_CPU_DESCRIPTOR_HANDLE positionRtv, ID3D12Resource* albedo,
        D3D12_CPU_DESCRIPTOR_HANDLE albedoRtv, const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        const level_storm::Wet& wet)
    {
        if (!ready_)
            return S_FALSE;
        ready_ = false;
        if (!device || !list || !position || !albedo || !wet.waterfall)
            return R5_UNEXPECTED;
        const auto size = position->GetDesc();
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        ID3D12Resource* ripples = nullptr;
        ID3D12Resource* waterfall = nullptr;
        if (wet.ripples)
        {
            hr = upload(device, list, wet.ripples, ripples);
            if (FAILED(hr))
                return hr;
        }
        hr = upload(device, list, wet.waterfall, waterfall);
        if (FAILED(hr))
            return hr;

        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        constexpr auto kPs = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        constexpr auto kDepth = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        const unsigned slot = next_++ % kSlots;
        // temp: patched normal and gloss. copy: position as it was before the
        // passes, read by all three while the last two rewrite the G-buffer.
        auto& temp = temps_[slot];
        auto& copy = copies_[slot];
        if (temp && (temp->GetDesc().Width != size.Width || temp->GetDesc().Height != size.Height))
        {
            temp.Reset();
            copy.Reset();
        }
        if (!temp || !copy)
        {
            auto desc = texture(static_cast<UINT>(size.Width), size.Height, DXGI_FORMAT_R16G16B16A16_FLOAT,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            D3D12_CLEAR_VALUE clear{};
            clear.Format = desc.Format;
            hr = create(device, desc, kRt, &clear, temp);
            if (FAILED(hr))
                return hr;
            auto copyDesc = size;
            copyDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
            hr = create(device, copyDesc, kPs, nullptr, copy);
            if (FAILED(hr))
                return hr;
        }
        auto rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += SIZE_T(slot) * rtvStride_;
        device->CreateRenderTargetView(temp.Get(), nullptr, rtv);
        std::memcpy(mapped_ + slot * kConstantStride, &wet.constants, sizeof(wet.constants));

        // Table 0 (patch pass) has a null t5: temp is its render target then.
        for (unsigned pass = 0; pass < 2; ++pass)
        {
            auto cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
            cpu.ptr += SIZE_T((slot * 2 + pass) * kSrvs) * srvStride_;
            const auto view = [&](ID3D12Resource* resource, DXGI_FORMAT format) {
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                srv.Format = format;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.Texture2D.MipLevels = resource ? resource->GetDesc().MipLevels : 1;
                device->CreateShaderResourceView(resource, &srv, cpu);
                cpu.ptr += srvStride_;
            };
            const auto of = [&](ID3D12Resource* resource) {
                view(resource, resource ? resource->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM);
            };
            of(copy.Get());
            of(pass == 0 ? albedo : nullptr);
            view(map_.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
            of(ripples);
            of(waterfall);
            of(pass == 0 ? nullptr : temp.Get());
        }
        auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(slot * 2 * kSrvs) * srvStride_;

        transition(list, {{position, kRt, D3D12_RESOURCE_STATE_COPY_SOURCE},
                             {copy.Get(), kPs, D3D12_RESOURCE_STATE_COPY_DEST}});
        list->CopyResource(copy.Get(), position);
        transition(list, {{position, D3D12_RESOURCE_STATE_COPY_SOURCE, kRt},
                             {copy.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kPs}, {albedo, kRt, kPs},
                             {map_.Get(), kDepth, kPs}});

        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + slot * kConstantStride);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        constexpr float black[4]{};
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->ClearRenderTargetView(rtv, black, 0, nullptr);
        list->SetPipelineState(pso_[0].Get());
        list->SetGraphicsRootDescriptorTable(1, table);
        list->DrawInstanced(3, 1, 0, 0);

        transition(list, {{temp.Get(), kRt, kPs}, {albedo, kPs, kRt}});
        table.ptr += UINT64(kSrvs) * srvStride_;
        list->SetGraphicsRootDescriptorTable(1, table);
        list->OMSetRenderTargets(1, &positionRtv, FALSE, nullptr);
        list->SetPipelineState(pso_[1].Get());
        list->DrawInstanced(3, 1, 0, 0);
        list->OMSetRenderTargets(1, &albedoRtv, FALSE, nullptr);
        list->SetPipelineState(pso_[2].Get());
        list->DrawInstanced(3, 1, 0, 0);
        transition(list, {{temp.Get(), kPs, kRt}, {map_.Get(), kPs, kDepth}});
        return S_OK;
    }

    void reset() { *this = WetPass{}; }

private:
    static constexpr unsigned kSlots = 8, kSrvs = 6;
    static constexpr UINT kConstantStride = 512;
    static_assert(sizeof(level_storm::WetConstants) <= kConstantStride);
    using Resource = Microsoft::WRL::ComPtr<ID3D12Resource>;
    using Image = std::shared_ptr<const level_post_pp::NoiseImage>;
    struct Texture
    {
        Resource texture, upload;
    };
    struct Move
    {
        ID3D12Resource* resource;
        D3D12_RESOURCE_STATES from, to;
    };

    static void transition(ID3D12GraphicsCommandList* list, std::initializer_list<Move> moves)
    {
        for (const Move& move : moves)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = {move.resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, move.from, move.to};
            list->ResourceBarrier(1, &barrier);
        }
    }
    static D3D12_RESOURCE_DESC texture(UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = flags;
        return desc;
    }
    static HRESULT create(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state,
        const D3D12_CLEAR_VALUE* clear, Resource& out, D3D12_HEAP_TYPE type = D3D12_HEAP_TYPE_DEFAULT)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, clear,
            IID_PPV_ARGS(out.ReleaseAndGetAddressOf()));
    }
    static HRESULT buffer(ID3D12Device* device, UINT64 bytes, Resource& out)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return create(device, desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, out, D3D12_HEAP_TYPE_UPLOAD);
    }

    // Kept with their upload buffers, like StormPass (same submission ceiling).
    HRESULT upload(ID3D12Device* device, ID3D12GraphicsCommandList* list, const Image& image,
        ID3D12Resource*& out)
    {
        if (const auto found = textures_.find(image); found != textures_.end())
        {
            out = found->second.texture.Get();
            return S_OK;
        }
        constexpr UINT kMaxMips = 15;
        if (image->mips.empty() || image->mips.size() > kMaxMips)
            return R5_UNEXPECTED;
        const auto mips = static_cast<UINT>(image->mips.size());
        auto desc = texture(image->width, image->height, static_cast<DXGI_FORMAT>(image->dxgiFormat),
            D3D12_RESOURCE_FLAG_NONE);
        desc.MipLevels = static_cast<UINT16>(mips);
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
        HRESULT hr = create(device, desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, result.texture);
        if (FAILED(hr))
            return hr;
        hr = buffer(device, bytes, result.upload);
        if (FAILED(hr))
            return hr;
        BYTE* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        hr = result.upload->Map(0, &noRead, reinterpret_cast<void**>(&mapped));
        if (FAILED(hr))
            return hr;
        for (UINT mip = 0; mip < mips; ++mip)
        {
            const auto& src = image->mips[mip];
            auto* dst = mapped + layouts[mip].Offset;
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
        transition(list, {{result.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE}});
        out = result.texture.Get();
        textures_.emplace(image, std::move(result));
        return S_OK;
    }

    HRESULT ensure(ID3D12Device* device)
    {
        if (mapped_)
            return S_OK;
        const std::string source = std::string(level_gbuffer::source) + kWetShader;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        const auto compile = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
            return r5_shader::compile(source.data(), source.size(), "r5_native_wet.h", nullptr, nullptr, entry, target,
                flags, 0, &out, nullptr);
        };
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps[3], blob;
        HRESULT hr = compile("VSMain", "vs_5_0", vs);
        const char* entries[3] = {"PSPatch", "PSNormal", "PSGloss"};
        for (int i = 0; i < 3 && SUCCEEDED(hr); ++i)
            hr = compile(entries[i], "ps_5_0", ps[i]);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        D3D12_STATIC_SAMPLER_DESC samplers[3]{};
        samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplers[1].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[1].MaxAnisotropy = 8;
        samplers[0].MipLODBias = samplers[1].MipLODBias = r5_sampler::mainMipBias();
        samplers[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        for (UINT i = 0; i < 3; ++i)
        {
            const auto address = i == 2 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[i].AddressU = samplers[i].AddressV = samplers[i].AddressW = address;
            samplers[i].ComparisonFunc = i == 2 ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_NEVER;
            samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
            samplers[i].ShaderRegister = i;
            samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 3, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;

        const DXGI_FORMAT formats[3] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
            DXGI_FORMAT_R8G8B8A8_UNORM};
        for (int i = 0; i < 3; ++i)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
            pipeline.pRootSignature = root_.Get();
            pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
            pipeline.PS = {ps[i]->GetBufferPointer(), ps[i]->GetBufferSize()};
            auto& blend = pipeline.BlendState.RenderTarget[0];
            blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
            blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
            blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            if (i == 1) // rain_apply_normal: color_write_enable(true, true, false, false)
                blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN;
            if (i == 2) // rain_apply_gloss: rgb = dst * src (rs 19/20), a = dst + src
            {
                blend.BlendEnable = TRUE;
                blend.SrcBlend = D3D12_BLEND_ZERO;
                blend.DestBlend = D3D12_BLEND_SRC_COLOR;
                blend.DestBlendAlpha = D3D12_BLEND_ONE;
            }
            pipeline.SampleMask = UINT_MAX;
            pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            pipeline.RasterizerState.DepthClipEnable = TRUE;
            pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pipeline.NumRenderTargets = 1;
            pipeline.RTVFormats[0] = formats[i];
            pipeline.SampleDesc.Count = 1;
            hr = r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(pso_[i].ReleaseAndGetAddressOf()));
            if (FAILED(hr))
                return hr;
        }

        const D3D12_DESCRIPTOR_HEAP_DESC srvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSlots * 2 * kSrvs,
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(srvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        const D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kSlots,
            D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        hr = device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(rtvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        rtvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        hr = buffer(device, kSlots * kConstantStride, constants_);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE noRead{0, 0};
        return constants_->Map(0, &noRead, reinterpret_cast<void**>(&mapped_));
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[3];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_, rtvHeap_, dsvHeap_;
    Resource map_, constants_, temps_[kSlots], copies_[kSlots];
    std::map<Image, Texture> textures_;
    BYTE* mapped_ = nullptr;
    UINT srvStride_ = 0, rtvStride_ = 0, edge_ = 0;
    unsigned next_ = 0;
    bool ready_ = false;
};
} // namespace r5::native

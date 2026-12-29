// R4 level puddles (water_puddles.vs/ps) drawn after rain and before static forward,
// inside ParticlePass::GammaScope. Author: Claude Sonnet 5.6.
// s_image is the encoded scene from before the rain (R4 $user$generic_temp); the
// view point comes from the position plane instead of the hardware depth.
#pragma once

#include "r5_native_sampler.h"
#include "r5_native_storm.h"

#include <string>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kPuddleShader[] = R"(
cbuffer C : register(b0)
{
    row_major float4x4 viewProjection;
    row_major float4x4 viewMatrix;
    row_major float4x4 projection;
    float4 eye;      // xyz, time
    float4 skyColor; // rgb, rotation
    float4 hemiColor;// rgb, ambient weight
    float4 sunColor;
    float4 sunDir;
    float4 fogParams;
    float4 fogColor; // rgb, rain density
};
cbuffer D : register(b1) { row_major float4x4 world; float puddleHeight; };
Texture2D baseTex : register(t0);
Texture2D normalTex : register(t1);
Texture2D positionData : register(t2);
Texture2D sceneImage : register(t3);
TextureCube env0Tex : register(t4);
TextureCube env1Tex : register(t5);
TextureCube sky0Tex : register(t6);
TextureCube sky1Tex : register(t7);
SamplerState anisoWrap : register(s0);
SamplerState linearClamp : register(s1);

struct Out { float4 hpos : SV_Position; float3 wpos : TEXCOORD0; };

Out VSMain(uint id : SV_VertexID)
{
    static const float2 quad[6] = {float2(-1, -1), float2(-1, 1), float2(1, -1), float2(-1, 1), float2(1, 1), float2(1, -1)};
    Out o;
    float3 local = float3(quad[id].x, puddleHeight, quad[id].y);
    o.wpos = mul(float4(local, 1.0), world).xyz;
    o.hpos = mul(float4(o.wpos, 1.0), viewProjection);
    return o;
}

float2 Hash22(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * float3(.1031, .1030, .0973));
    p3 += dot(p3, p3.yzx + 19.19);
    return frac((p3.xx + p3.yz) * p3.zy);
}
float Hash12(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * .1031);
    p3 += dot(p3, p3.yzx + 19.19);
    return frac((p3.x + p3.y) * p3.z);
}
float RayAttenBorder(float2 pos, float value)
{
    float borderDist = min(1.0 - max(pos.x, pos.y), min(pos.x, pos.y));
    return saturate(borderDist > value ? 1.0 : borderDist / value);
}
float4 ComputeSsr(float3 position, float3 normal)
{
    float2 size;
    positionData.GetDimensions(size.x, size.y);
    float step = 1.0f / 10.0f;
    int reflection = 1;
    float2 tc = 0;
    float3 reflected = normalize(reflect(normalize(position - eye.xyz), normalize(normal)));
    [unroll(10)] for (int i = 0; i < 10; i++)
    {
        float4 proj = mul(float4(position + reflected * step, 1.f), viewProjection);
        tc = float2(proj.x + proj.w, proj.w - proj.y) * 0.5 / proj.w;
        float hit = positionData.Load(int3(tc * size, 0)).z;
        hit = lerp(hit, 0.f, hit <= 0.001f ? 1.f : 0.f);
        float depth = mul(float4(position, 1.f), viewMatrix).z;
        if ((depth - hit) > 0.0f || (hit > 150.0))
            reflection = 0;
        step = length(hit - depth);
    }
    float3 image = sceneImage.Load(int3(tc * size, 0)).xyz;
    return float4(image, reflection * RayAttenBorder(tc, 0.09));
}
float Ripples(float2 tc, float size)
{
    float2 uv = tc * size;
    float2 p0 = floor(uv);
    float2 circles = 0;
    for (int j = -2; j <= 2; ++j)
    {
        for (int i = -2; i <= 2; ++i)
        {
            float2 pi = p0 + float2(i, j);
            float2 hsh = Hash22(pi);
            float2 p = pi + Hash22(hsh);
            float t = frac(0.35f * eye.w + Hash12(hsh));
            float2 v = p - uv;
            float d = length(v) - (float(2.f) + 1.) * t;
            float h = 1e-3;
            float d1 = d - h;
            float p1 = sin(31. * d1) * smoothstep(-0.6, -0.3, d1) * smoothstep(0., -0.3, d1);
            float d2 = d + h;
            float p2 = sin(31. * d2) * smoothstep(-0.6, -0.3, d2) * smoothstep(0., -0.3, d2);
            circles += 0.5 * normalize(v) * ((p2 - p1) / (2. * h) * (1. - t) * (1. - t));
        }
    }
    circles /= float((2 * 3 + 1) * (2 * 2 + 1));
    float3 n = float3(circles, sqrt(1. - dot(circles, circles)));
    return 10. * pow(clamp(dot(n, normalize(float3(1., 0.7, 0.5))), 0., 1.), 6.);
}
void CotangentFrame(float3 position, float3 normal, float2 uv, out float3 tangent, out float3 binormal)
{
    float4 duv = float4(ddx(uv), ddy(uv));
    float3 dp1perp = cross(normal, ddx(position));
    float3 dp2perp = cross(ddy(position), normal);
    tangent = dp2perp * duv.x + dp1perp * duv.z;
    binormal = dp2perp * duv.y + dp1perp * duv.w;
    float invmax = rsqrt(max(dot(tangent, tangent), dot(binormal, binormal)));
    tangent *= invmax;
    binormal *= invmax;
}

float4 PSMain(Out I) : SV_Target
{
    float2 tcdh = I.wpos.xz * 0.3f;
    float4 base = baseTex.Sample(anisoWrap, tcdh);
    float3 normal = normalTex.Sample(anisoWrap, tcdh).xyz * 2.0 - 1.0;
    if (fogColor.w >= 0.05f)
        normal += Ripples(tcdh, 15.f) * fogColor.w;
    float3x3 TBN = {float3(0.0, 0.0, 0.0), float3(0.0, 0.0, 0.0), float3(0.0, 1.0, 0.0)};
    CotangentFrame(I.wpos, TBN[2], tcdh, TBN[0], TBN[1]);
    float3 Nw = normalize(mul(TBN, normal));

    float3 envd0 = env0Tex.Sample(linearClamp, Nw).xyz;
    float3 envd1 = env1Tex.Sample(linearClamp, Nw).xyz;
    float3 envd = lerp(envd0, envd1, hemiColor.w) * hemiColor.xyz;
    base.xyz *= envd * envd;

    float3 v2point = normalize(I.wpos - eye.xyz);
    float3 vreflect = reflect(v2point, Nw);
    float fresnel = saturate(dot(vreflect, v2point));

    float4 sslr = ComputeSsr(I.wpos, Nw);
    sslr.xyz *= 1.6;

    float2 rotation = 0.0f;
    sincos(skyColor.w, rotation.x, rotation.y);
    vreflect.xz = float2(vreflect.x * rotation.y - vreflect.z * rotation.x, vreflect.x * rotation.x + vreflect.z * rotation.y);
    float3 vreflectabs = abs(vreflect);
    vreflect /= max(vreflectabs.x, max(vreflectabs.y, vreflectabs.z));
    vreflect.y = vreflect.y * 2.0f - 1.0f;

    float3 env = lerp(sky0Tex.Sample(linearClamp, vreflect).xyz, sky1Tex.Sample(linearClamp, vreflect).xyz,
        hemiColor.w) * skyColor.xyz;
    env = lerp(env, sslr.xyz, sslr.www);

    float power = pow(fresnel, 5.0f);
    float amount = 0.25f + 0.25f * power;
    float3 final = env * amount * 0.8f;
    float alpha = 0.25f + 0.65f * power;
    alpha = lerp(alpha, 1.0f, base.w);

    float2 size;
    positionData.GetDimensions(size.x, size.y);
    float depth = positionData.Load(int3(I.hpos.xy, 0)).z;
    if (depth <= 0.001f)
        depth = 100000.0f;
    float2 ndc = float2(I.hpos.x / size.x * 2 - 1, 1 - I.hpos.y / size.y * 2);
    float3 behind = float3((ndc.x - projection._31) * depth / projection._11,
        (ndc.y - projection._32) * depth / projection._22, depth);
    float waterDepth = length(mul(float4(I.wpos, 1.0), viewMatrix).xyz - behind) * 0.75f;
    alpha = min(alpha, saturate(waterDepth));
    alpha = max(1.0f - exp(-4.0f * waterDepth), alpha);

    final += sunColor.rgb * pow(abs(dot(normalize(v2point + sunDir.xyz), Nw)), 256.0) * 2.f;

    float fogging = saturate(length(I.wpos - eye.xyz) * fogParams.w + fogParams.x);
    return lerp(float4(final, alpha), float4(fogColor.rgb, 0), fogging);
}
)";

class PuddlePass
{
public:
    // Call before the rain draws: keeps the encoded scene for the reflections.
    // scene is in RENDER_TARGET and stays there.
    HRESULT snapshot(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* scene)
    {
        if (!device || !list || !scene)
            return R5_UNEXPECTED;
        slot_ = next_++ % StormPass::kSlots;
        return images_.snapshot(device, list, slot_, scene, scene->GetDesc());
    }

    // position and cubes are PIXEL_SHADER_RESOURCE; scene RENDER_TARGET; depth tested only.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv, ID3D12Resource* position, D3D12_CPU_DESCRIPTOR_HANDLE depth,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor, const float viewProjection[16],
        const level_storm::Puddles& puddles, ID3D12Resource* env0, ID3D12Resource* env1, ID3D12Resource* sky0,
        ID3D12Resource* sky1)
    {
        if (!position || !env0 || !env1 || !sky0 || !sky1 || !puddles.base || !puddles.normal ||
            !images_.copyOf(slot_))
            return R5_UNEXPECTED;
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        for (const auto& image : {puddles.base, puddles.normal})
        {
            hr = images_.upload(device, list, image);
            if (FAILED(hr))
                return hr;
        }
        level_storm::PuddleConstants constants = puddles.constants;
        std::memcpy(constants.viewProjection, viewProjection, sizeof(constants.viewProjection));
        UploadSlice cb{};
        hr = arena.upload(sizeof(constants), 256, cb);
        if (FAILED(hr))
            return hr;
        std::memcpy(cb.cpu, &constants, sizeof(constants));

        auto cpu = heap_->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(slot_ * kSrvs) * stride_;
        int index = 0;
        for (ID3D12Resource* resource : {images_.texture(puddles.base), images_.texture(puddles.normal), position,
                 images_.copyOf(slot_), env0, env1, sky0, sky1})
        {
            const auto desc = resource->GetDesc();
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = desc.Format;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if (index++ >= 4)
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                srv.TextureCube.MipLevels = desc.MipLevels;
            }
            else
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Texture2D.MipLevels = desc.MipLevels;
            }
            device->CreateShaderResourceView(resource, &srv, cpu);
            cpu.ptr += stride_;
        }

        ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootConstantBufferView(0, cb.gpu);
        auto table = heap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(slot_ * kSrvs) * stride_;
        list->SetGraphicsRootDescriptorTable(2, table);
        list->SetPipelineState(pso_.Get());
        list->OMSetRenderTargets(1, &sceneRtv, FALSE, &depth);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (const level_storm::Puddle& puddle : puddles.items)
        {
            list->SetGraphicsRoot32BitConstants(1, 17, &puddle, 0);
            list->DrawInstanced(6, 1, 0, 0);
        }
        return S_OK;
    }

    void reset() { *this = PuddlePass{}; }

private:
    static constexpr UINT kSrvs = 8;
    static_assert(sizeof(level_storm::Puddle) == 17 * sizeof(float));

    HRESULT ensure(ID3D12Device* device)
    {
        if (pso_)
            return S_OK;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, blob;
        HRESULT hr = r5_shader::compile(kPuddleShader, sizeof(kPuddleShader) - 1, "r5_native_puddle.h", nullptr, nullptr,
            "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (SUCCEEDED(hr))
            hr = r5_shader::compile(kPuddleShader, sizeof(kPuddleShader) - 1, "r5_native_puddle.h", nullptr, nullptr,
                "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants = {1, 0, 17};
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable = {1, &range};
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[0].MaxAnisotropy = 8;
        samplers[0].MipLODBias = r5_sampler::mainMipBias();
        samplers[1].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        for (UINT i = 0; i < 2; ++i)
        {
            samplers[i].AddressU = samplers[i].AddressV = samplers[i].AddressW =
                i ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[i].MaxLOD = i ? 0.f : D3D12_FLOAT32_MAX; // smp_rtlinear: top mip
            samplers[i].ShaderRegister = i;
            samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        const D3D12_ROOT_SIGNATURE_DESC root{3, params, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, StormPass::kSlots * kSrvs,
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(heap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        stride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pipeline.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        auto& blend = pipeline.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.DepthStencilState.DepthEnable = TRUE;
        pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        pipeline.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        pipeline.SampleDesc.Count = 1;
        return r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(pso_.ReleaseAndGetAddressOf()));
    }

    StormPass images_; // texture uploads and scene copies only
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    UINT stride_ = 0;
    unsigned next_ = 0, slot_ = 0;
};
} // namespace r5::native

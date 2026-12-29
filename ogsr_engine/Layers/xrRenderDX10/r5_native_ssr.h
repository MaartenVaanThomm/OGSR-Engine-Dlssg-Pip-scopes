// R4 screen-space reflections on wet surfaces (ogsr_ssr.ps, ogsr_ssr_combine.ps,
// screenspace_reflections.h, quality 2, SSFX_MODEXE sky), run after the deferred
// resolve and before forward, as R4 phase_combine does. Author: Claude Sonnet 5.6.
// R4 lerps in its gamma-encoded scene; the native scene is linear, so the shader
// encodes on read and decodes on write. Pixels with no reflection are discarded,
// so they keep their exact value. ssr_setup.w (ray noise from the volumetric
// target, default 0) is not ported; level_live_bridge.h logs it when set.
#pragma once
#include "../../Include/r5_diag_gate.h"

#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "../../Include/level_ssr.h"
#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kSsrShader[] = R"(
cbuffer C : register(b0)
{
    row_major float4x4 projection;
    row_major float4x4 view;
    row_major float4x4 previous; // current view space -> previous clip
    float4 setup;    // ssfx_ssr_1: x resolution, z temporal
    float4 ssr2;     // ssfx_ssr_2: intensity, sky, weapon, weapon max
    float4 skyColor; // R4 saturate(sky_color.bgr * 3), rotation
    float4 params;   // sky blend weight, rain density, underground, history valid
    float4 fog;      // fog_params.w, fog_params.x, width, height
};
Texture2D positionData : register(t0);
Texture2D albedoGloss : register(t1);
Texture2D sceneImage : register(t2);  // linear scene copy
Texture2D ssrImage : register(t3);    // pass 1: history; pass 2: pass 1 result
TextureCube sky0Tex : register(t4);
TextureCube sky1Tex : register(t5);
SamplerState pointClamp : register(s0);
SamplerState linearClamp : register(s1);

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
}

float3 Image(float2 tc)
{
    return pow(max(sceneImage.SampleLevel(pointClamp, tc, 0).rgb, 0.0f), 1.0f / 2.2f);
}
float Depth(float2 tc) { return positionData.SampleLevel(pointClamp, tc, 0).z; }
float2 ViewToUv(float3 p)
{
    float4 c = mul(float4(p, 1.0f), projection);
    return (c.xy / c.w) * float2(0.5f, -0.5f) + 0.5f;
}
float3 DecodeNormal(float2 xy)
{
    float2 f = xy * 2.0f - 1.0f;
    float az = 1.0f - abs(f.x) - abs(f.y);
    float t = clamp(-az, 0.0f, 1.0f);
    return normalize(float3(f.x + ((f.x >= 0.0f) ? -t : t), f.y + ((f.y >= 0.0f) ? -t : t), az));
}
float Material(float word)
{
    uint bits = asuint(word);
    return (float)(((bits >> 21) & 15u) + ((bits >> 27) & 16u)) * (1.0f / 31.0f) * 1.333333333f;
}

float4 FastRay(float3 start, float3 dir)
{
    static const int steps = 24;
    static const float thickness = 18.0f;
    float2 skyTc = 0;
    float2 behindHit = 0;

    float3 end = start + dir * 150.0f;
    float2 uvStart = ViewToUv(start);
    float2 diff = ViewToUv(end) - uvStart;
    float2 rayStep = diff / (float)steps;
    float rayLength = length(diff);
    float2 pos = uvStart + rayStep;
    float depthStart = Depth(uvStart);
    float2 check = 0;

    [loop] for (int i = 0; i < steps; i++)
    {
        if (pos.y < 0.0f || pos.y > 1.0f)
            return 0;
        if (pos.x < 0.0f || pos.x > 1.0f)
        {
            pos -= rayStep;
            rayStep.x = -rayStep.x;
            pos += rayStep;
        }
        float alpha = length(pos - uvStart) / rayLength;
        float depthRay = (start.z * end.z) / lerp(end.z, start.z, alpha);
        float depthScene = Depth(pos);
        check = float2(depthRay - depthScene, depthScene);

        bool noWeaponSky = check.y > 1.3f;
        check.x *= noWeaponSky;
        if (check.x > 0)
        {
            if (check.x <= thickness)
                return float4(pos, check.y, 0);
        }
        else
        {
            if (check.y <= 0.001f)
                skyTc = pos;
            behindHit = pos;
            behindHit *= (depthStart - 2.0f < check.y) && noWeaponSky;
        }
        pos += rayStep;
    }
    return float4(behindHit, check.y, skyTc.y);
}

float3 Sky(float3 dir)
{
    float s, c;
    sincos(-skyColor.w, s, c);
    dir = mul(float3x3(c, 0, s, 0, 1, 0, -s, 0, c), dir);
    dir.y = (dir.y - max(cos(dir.x) * 0.65f, cos(dir.z) * 0.65f)) * 2.1f;
    dir.y -= -0.35f;
    float3 sky0 = sky0Tex.SampleLevel(linearClamp, dir, 0).xyz;
    float3 sky1 = sky1Tex.SampleLevel(linearClamp, dir, 0).xyz;
    return skyColor.rgb * lerp(sky0, sky1, params.x);
}

float4 Reflections(float2 tc, float3 P, float mtl, float3 N, float gloss)
{
    bool terrain = abs(mtl - 0.95f) <= 0.02f;
    bool flora = abs(mtl - 0.15f) <= 0.04f;
    float power = gloss;

    float3 inVec = normalize(P);
    float3 reVec = reflect(inVec, N);
    float3 nw = mul((float3x3)view, N);
    float3 v2point = mul((float3x3)view, inVec);
    float3 v2reflect = reflect(v2point, nw);

    float fresnel = saturate(dot(v2reflect, v2point));
    float amount = fresnel * fresnel * fresnel;
    power *= amount;

    float4 hit = 0;
    if (power > 0.02f)
        hit = FastRay(P, reVec);

    float3 reflection = Sky(v2reflect) * ssr2.y * (params.z == 0.0f);
    float2 uvcoor = 0;
    if (all(hit.xy))
    {
        float3 ray = Image(hit.xy);
        uvcoor = hit.xy;
        float rayFog = 1.0f - saturate(length(float3(inVec.x, inVec.y, hit.z)) * fog.x + fog.y);
        float hitFade = saturate(hit.y * rayFog * rayFog * 4.0f);
        reflection = lerp(reflection, ray, hitFade);
    }
    else
    {
        power = gloss * amount;
        uvcoor = float2(0, hit.w);
    }

    float rayFade = saturate(saturate(uvcoor.y * 4.0f) + 1.0f * terrain);
    power *= flora ? 0.2f : 1.0f;
    float weapon = smoothstep(1.3f - 0.2f, 1.3f, length(P));
    weapon = saturate(weapon + 1.0f * terrain);
    float mainClamp = clamp(power * ssr2.x, 0, 1.0f);
    float rainExtra = 0.2f * params.y;
    float weaponClamp = clamp((power + rainExtra) * ssr2.z, 0, ssr2.w + rainExtra);
    power = lerp(weaponClamp, mainClamp, weapon);
    power *= rayFade;
    float f = 1.0f - saturate(length(P) * fog.x + fog.y);
    return float4(reflection, power * f * f);
}

float4 PSTrace(float4 svPos : SV_Position) : SV_Target
{
    float2 uv = svPos.xy / fog.zw;
    float2 tc = uv * setup.x;
    float2 pixel = svPos.xy * setup.x;
    float4 data = positionData.SampleLevel(pointClamp, tc, 0);
    float gloss = albedoGloss.SampleLevel(pointClamp, tc, 0).a;
    float2 ndc = float2(pixel.x / fog.z, 1.0f - pixel.y / fog.w) * 2.0f - 1.0f;
    float z = data.z;
    float3 P = float3((ndc.x * z - z * projection[2][0] - projection[3][0]) / projection[0][0],
        (ndc.y * z - z * projection[2][1] - projection[3][1]) / projection[1][1], z);

    float4 result = Reflections(uv, P, Material(data.w), DecodeNormal(data.xy), gloss);

    if (params.w != 0.0f)
    {
        float3 prev = ssrImage.SampleLevel(pointClamp, uv, 0).rgb;
        float4 now = mul(float4(P, 1.0f), projection);
        float4 before = mul(float4(P, 1.0f), previous);
        float3 current = now.xyz / now.w;
        float3 last = before.xyz / before.w;
        float depth = 1.0f - abs(current.z / last.z) * setup.z;
        float velocity = distance(current.xy, last.xy) * 100.0f;
        float weight = 1.0f - saturate(velocity + depth);
        result.rgb = lerp(result.rgb, prev, weight);
    }
    result.rgb *= result.a > 0;
    return result;
}

float4 PSCombine(float4 svPos : SV_Position) : SV_Target
{
    float2 uv = svPos.xy / fog.zw;
    float4 ssr = ssrImage.SampleLevel(linearClamp, uv * (1.0f / setup.x), 0);
    if (!(ssr.a > 0.0f))
        discard;
    float3 color = lerp(Image(uv), ssr.rgb, ssr.a);
    return float4(pow(color, 2.2f), 1.0f);
}
)";

class SsrPass
{
public:
    struct Constants
    {
        float projection[16]{};
        float view[16]{};
        float previous[16]{};
        float setup[4]{};
        float ssr2[4]{};
        float skyColor[4]{};
        float params[4]{};
        float fog[4]{};
    };
    static_assert(sizeof(Constants) == 68 * sizeof(float));

    // scene is in RENDER_TARGET, position and albedo in PIXEL_SHADER_RESOURCE; all
    // states are restored. The caller rebinds its heap, root signature and state after.
    // history: only the main view; a pip record never reads or writes it.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena, ID3D12Resource* scene,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv, ID3D12Resource* position, ID3D12Resource* albedo,
        ID3D12Resource* sky0, ID3D12Resource* sky1, const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        const level_view::Ssr& input, const float view[16], const float projection[16], bool pip)
    {
        if (!device || !list || !scene || !position || !albedo || !sky0 || !sky1)
            return R5_UNEXPECTED;
        collect();
        const D3D12_RESOURCE_DESC sceneDesc = scene->GetDesc();
        Targets& t = targets_[pip ? 1 : 0];
        HRESULT hr = S_OK;
        if (!t.copy || t.width != sceneDesc.Width || t.height != sceneDesc.Height)
        {
            // A failed allocation turns reflections off for this device; the frame is drawn without them.
            if (off_)
                return S_OK;
            LARGE_INTEGER begin{}, end{}, frequency{};
            QueryPerformanceCounter(&begin);
            hr = ensure(device);
            if (SUCCEEDED(hr))
                hr = create(device, t, sceneDesc, !pip);
            QueryPerformanceCounter(&end);
            QueryPerformanceFrequency(&frequency);
            if (FAILED(hr))
            {
                off_ = true;
                char line[96];
                std::snprintf(line, sizeof(line), "! R5SSR allocation failed 0x%08x: reflections off", static_cast<unsigned>(hr));
                if (input.log)
                    input.log(line);
                return S_OK;
            }
            char line[96];
            std::snprintf(line, sizeof(line), "R5SSR allocated %s %ux%u in %.2f ms", pip ? "pip" : "main",
                static_cast<unsigned>(t.width), t.height,
                1000.0 * static_cast<double>(end.QuadPart - begin.QuadPart) / static_cast<double>(frequency.QuadPart));
            if (input.log)
                input.log(line);
        }

        Constants c{};
        std::memcpy(c.projection, projection, sizeof(c.projection));
        std::memcpy(c.view, view, sizeof(c.view));
        if (!pip && t.historyValid)
        {
            // inverse of the rigid view, then last frame's view * projection (row vectors)
            float inverse[16]{};
            for (int r = 0; r < 3; ++r)
                for (int k = 0; k < 3; ++k)
                    inverse[r * 4 + k] = view[k * 4 + r];
            for (int k = 0; k < 3; ++k)
                inverse[12 + k] = -(view[12] * inverse[k] + view[13] * inverse[4 + k] + view[14] * inverse[8 + k]);
            inverse[15] = 1.f;
            multiply(c.previous, inverse, previousViewProjection_);
        }
        std::memcpy(c.setup, input.setup, sizeof(c.setup));
        std::memcpy(c.ssr2, input.ssr2, sizeof(c.ssr2));
        std::memcpy(c.skyColor, input.skyColor, sizeof(c.skyColor));
        c.params[0] = input.skyWeight;
        c.params[1] = input.rain;
        c.params[2] = input.underground;
        c.params[3] = !pip && t.historyValid ? 1.f : 0.f;
        c.fog[0] = input.fogScale;
        c.fog[1] = input.fogBias;
        c.fog[2] = static_cast<float>(sceneDesc.Width);
        c.fog[3] = static_cast<float>(sceneDesc.Height);
        UploadSlice cb{};
        hr = arena.upload(sizeof(c), 256, cb);
        if (FAILED(hr))
            return hr;
        std::memcpy(cb.cpu, &c, sizeof(c));

        const unsigned slot = next_++ % kSlots;
        ID3D12Resource* history = t.history ? t.history.Get() : t.result.Get();
        // A pip trace has params.w 0: its t3 is never sampled, so bind the copy.
        writeTable(device, slot * 2, {position, albedo, t.copy.Get(), pip ? t.copy.Get() : history, sky0, sky1});
        writeTable(device, slot * 2 + 1, {position, albedo, t.copy.Get(), t.result.Get(), sky0, sky1});

        barrier(list, scene, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        barrier(list, t.copy.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(t.copy.Get(), scene);
        barrier(list, t.copy.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        barrier(list, scene, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        barrier(list, t.result.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);

        ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootConstantBufferView(0, cb.gpu);
        list->RSSetViewports(1, &viewport);
        // R4 scales the scope's scissor to the trace resolution; its main view has none.
        D3D12_RECT traceRect = scissor;
        if (pip)
        {
            const auto r = level_ssr::traceScissor({scissor.left, scissor.top, scissor.right, scissor.bottom},
                input.setup[0], static_cast<long>(sceneDesc.Width), static_cast<long>(sceneDesc.Height));
            traceRect = {r.left, r.top, r.right, r.bottom};
        }
        list->RSSetScissorRects(1, &traceRect);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        const auto resultRtv = rtv_->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(t.result.Get(), nullptr, resultRtv);
        list->SetPipelineState(trace_.Get());
        list->SetGraphicsRootDescriptorTable(1, gpu(slot * 2));
        list->OMSetRenderTargets(1, &resultRtv, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);

        if (!pip)
        {
            barrier(list, t.result.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            barrier(list, t.history.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(t.history.Get(), t.result.Get());
            barrier(list, t.history.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            barrier(list, t.result.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            multiply(previousViewProjection_, view, projection);
            t.historyValid = true;
        }
        else
            barrier(list, t.result.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

        list->RSSetScissorRects(1, &scissor);
        list->SetPipelineState(combine_.Get());
        list->SetGraphicsRootDescriptorTable(1, gpu(slot * 2 + 1));
        list->OMSetRenderTargets(1, &sceneRtv, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);
        return S_OK;
    }

    void reset() { *this = SsrPass{}; }

private:
    static constexpr unsigned kSlots = 8;
    static constexpr UINT kSrvs = 6;

    struct Targets
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> copy, result, history;
        UINT64 width = 0;
        UINT height = 0;
        bool historyValid = false;
    };

    static void multiply(float out[16], const float a[16], const float b[16])
    {
        float r[16];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
        std::memcpy(out, r, sizeof(r));
    }

    static void barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = resource;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = before;
        b.Transition.StateAfter = after;
        list->ResourceBarrier(1, &b);
    }

    // Replaced targets may still be referenced by frames in flight.
    void collect()
    {
        for (size_t i = retired_.size(); i-- > 0;)
            if (++retired_[i].first > 2 * kSlots)
                retired_.erase(retired_.begin() + i);
    }

    HRESULT create(ID3D12Device* device, Targets& t, const D3D12_RESOURCE_DESC& scene, bool withHistory)
    {
        for (auto* old : {std::addressof(t.copy), std::addressof(t.result), std::addressof(t.history)})
            if (*old)
                retired_.emplace_back(0u, std::move(*old));
        t = {};
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        // Test switch: the first allocation reports out of memory.
        static const bool failInjected = r5_diag_gate::has("-level_ssr_fail_alloc");
        const auto make = [&](DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags,
                              Microsoft::WRL::ComPtr<ID3D12Resource>& out) -> HRESULT {
            if (failInjected)
                return E_OUTOFMEMORY;
            D3D12_RESOURCE_DESC desc = scene;
            desc.Format = format;
            desc.Flags = flags;
            return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(out.ReleaseAndGetAddressOf()));
        };
        HRESULT hr = make(scene.Format, D3D12_RESOURCE_FLAG_NONE, t.copy);
        if (SUCCEEDED(hr)) // R4 rt_ssr2 / rt_ssr1 are RGBA8
            hr = make(DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, t.result);
        if (SUCCEEDED(hr) && withHistory)
            hr = make(DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE, t.history);
        if (FAILED(hr))
        {
            t = {};
            return hr;
        }
        t.width = scene.Width;
        t.height = scene.Height;
        return S_OK;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE gpu(unsigned table) const
    {
        auto handle = heap_->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += UINT64(table * kSrvs) * stride_;
        return handle;
    }

    void writeTable(ID3D12Device* device, unsigned table, std::initializer_list<ID3D12Resource*> resources)
    {
        auto cpu = heap_->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(table * kSrvs) * stride_;
        int index = 0;
        for (ID3D12Resource* resource : resources)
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
                srv.Texture2D.MipLevels = 1;
            }
            device->CreateShaderResourceView(resource, &srv, cpu);
            cpu.ptr += stride_;
        }
    }

    HRESULT ensure(ID3D12Device* device)
    {
        if (combine_)
            return S_OK;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, trace, combine, blob;
        const auto compile = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
            return r5_shader::compile(kSsrShader, sizeof(kSsrShader) - 1, "r5_native_ssr.h", nullptr, nullptr, entry, target,
                flags, 0, &out, nullptr);
        };
        HRESULT hr = compile("VSMain", "vs_5_0", vs);
        if (SUCCEEDED(hr))
            hr = compile("PSTrace", "ps_5_0", trace);
        if (SUCCEEDED(hr))
            hr = compile("PSCombine", "ps_5_0", combine);
        if (FAILED(hr))
            return hr;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        samplers[1].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        for (UINT i = 0; i < 2; ++i)
        {
            samplers[i].AddressU = samplers[i].AddressV = samplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            samplers[i].ShaderRegister = i;
            samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSlots * 2 * kSrvs,
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(heap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(rtv_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        stride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pipeline.PS = {trace->GetBufferPointer(), trace->GetBufferSize()};
        pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        pipeline.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(trace_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        pipeline.PS = {combine->GetBufferPointer(), combine->GetBufferSize()};
        pipeline.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        return r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(combine_.ReleaseAndGetAddressOf()));
    }

    Targets targets_[2];
    std::vector<std::pair<unsigned, Microsoft::WRL::ComPtr<ID3D12Resource>>> retired_;
    float previousViewProjection_[16]{};
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> trace_, combine_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_, rtv_;
    UINT stride_ = 0;
    unsigned next_ = 0;
    bool off_ = false;
};
} // namespace r5::native

#pragma once
// PSO and SUSAT 3DSS reticles, native-only: the pixel shader R4 compiled from the
// installed gamedata, bound by reflection. R4 draws it onto the display-referred
// post image, so the pass converts the scene and the PiP view to display values,
// blends there and writes the covered pixels back in linear.
// Included by r5_native_reticle.h after its barrier and descriptor helpers.

#include "r5_native_sampler.h"
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <d3d12shader.h>

#include "../../Include/level_reticle_r4ps.h"
#include "../../Include/level_r4_aces_shader.h"
#include "../../Include/r5_diag_gate.h"
#include "../../Include/r5_shader.h"

namespace r5_reticle {

class R4Reticle {
public:
    static constexpr UINT kMaxDraws = 8;
    static constexpr UINT kCbStride = 1024;
    static constexpr UINT kCbCount = 4;
    static constexpr UINT kSrvs = 16;
    static constexpr const char* kNames[] = {"3dss_reticle.ps", "3dss_reticle_pso.ps", "3dss_reticle_susat.ps"};

    struct Texture {
        ID3D12Resource* resource = nullptr;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT mips = 1;
    };
    using TextureSource = std::function<Texture(const level_reticle::TextureIdentity&)>;

    struct Thermal {
        ID3D12Resource *position = nullptr, *heat = nullptr, *blur = nullptr;
        bool ready() const { return position && heat && blur; }
    } thermal;
    struct Frame {
        ID3D12Device* device = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        unsigned slot = 0;
        UINT width = 0, height = 0;
        ID3D12Resource* mainColor = nullptr; // RENDER_TARGET
        D3D12_CPU_DESCRIPTOR_HANDLE mainRtv{};
        ID3D12Resource* pipScope = nullptr;  // RENDER_TARGET or null
        UINT pipWidth = 0, pipHeight = 0;
        level_reticle::ClampRect clamp{};
        float exposure = 0.f;
        // Main ACES order, as R4: the shader reads the tonemapped image and its
        // output is the final display value. Non-null needs all three layers.
        const level_reticle::ScopeGrade* grade = nullptr;
        ID3D12Resource* layers[3]{}; // grade's lens layers
        D3D12_CPU_DESCRIPTOR_HANDLE layerRtvs[3]{};
    };

    std::function<void(const char*)> log;

    void reset() {
        shaders_.clear();
        slots_ = {};
        convertRoot_.Reset();
        convertPso_.Reset();
        compositePso_.Reset();
        convertAcesPso_.Reset();
        layersPso_.Reset();
        tonePso_.Reset();
        vs_.Reset();
        fullVs_.Reset();
        heap_.Reset();
        revision_ = 0;
        queryHeap_.Reset();
        queryRead_.Reset();
        queryState_ = {};
        frequency_ = 0;
        fallbackLogged_.clear();
    }

    // Builds pipelines for every reticle shader R4 has compiled so far.
    void warmup(ID3D12Device* device) {
        const std::uint32_t revision = level_reticle_r4ps::revision();
        if (!device || revision == revision_)
            return;
        revision_ = revision;
        for (const char* name : kNames) {
            if (level_reticle_r4ps::find(name))
                shader(device, name);
        }
    }

    // Lead 484: the same pipeline from bytecode R4 has not asked for yet. The driver then has it
    // when the renderer's own object builds it.
    HRESULT prepare(ID3D12Device* device, const char* name, const void* code, std::size_t bytes) {
        if (!device || std::none_of(std::begin(kNames), std::end(kNames),
                                    [&](const char* known) { return std::strcmp(known, name) == 0; }))
            return S_FALSE;
        const auto blob = level_reticle_r4ps::makeBlob(code, bytes);
        const auto found = shaders_.find(name);
        if (found != shaders_.end() && found->second.hash == blob->hash && found->second.pso)
            return S_FALSE;
        Shader& s = shaders_[name];
        s = Shader{};
        s.hash = blob->hash;
        return build(device, name, *blob, s);
    }

    // After a successful recording the composed FP16 work target is in PSR.
    ID3D12Resource* workDisplay(unsigned slot) const noexcept {
        return slots_[slot].work.Get();
    }

    // False: the caller draws the generic reticle instead.
    bool usable(ID3D12Device* device, const level_reticle::Stream& stream, const level_reticle::Draw& draw, float exposure, const char* blocked = nullptr) {
        const std::string name = draw.psName + ".ps";
        const Shader* s = blocked ? nullptr : shader(device, name);
        const char* why = nullptr;
        if (!s)
            why = blocked ? blocked : "r4_shader_not_compiled";
        else if (!s->pso)
            why = "pipeline_failed";
        else if (!(exposure > 0.f))
            why = "no_display_exposure";
        else if (stream.exports.param3.x >= 2.f && stream.exports.markNumber.x < 2.f &&
                 (!level_reticle::usesThermalPixelShader(draw, stream.exports) || !thermal.ready()))
            why = "thermal_needs_unbound_gbuffer";
        else {
            for (const Resource& r : s->textures) {
                if (isFile(r.name) && !fileTexture(draw, r.name)) {
                    why = "pass_texture_missing";
                    if (fallbackLogged_.insert({name, r.name}).second)
                        emit("LEVELRETICLER4 missing shader=%s texture=%s", name.c_str(), r.name.c_str());
                }
            }
        }
        if (why && fallbackLogged_.insert({name, why}).second)
            emit("LEVELRETICLER4 fallback=generic shader=%s reason=%s", name.c_str(), why);
        return why == nullptr;
    }

    HRESULT record(const Frame& f, const level_reticle::Stream& stream,
                   const std::vector<const level_reticle::Draw*>& draws,
                   D3D12_GPU_VIRTUAL_ADDRESS vertices, const std::vector<UINT>& offsets,
                   UINT vertexBytes, const TextureSource& textures) {
        if (draws.empty())
            return S_OK;
        if (f.slot >= slots_.size() || !f.device || !f.list || !f.mainColor)
            return E_INVALIDARG;
        HRESULT hr = ensureSlot(f);
        if (FAILED(hr))
            return hr;
        Slot& slot = slots_[f.slot];
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvBase = slot.rtv->GetCPUDescriptorHandleForHeapStart();
        const std::size_t heapBase = static_cast<std::size_t>(f.slot) * kSlotSrvs;
        const auto cpu = [&](std::size_t i) {
            return offsetCpu(heap_->GetCPUDescriptorHandleForHeapStart(), srvStride_, heapBase + i);
        };
        const auto gpu = [&](std::size_t i) {
            return offsetGpu(heap_->GetGPUDescriptorHandleForHeapStart(), srvStride_, heapBase + i);
        };
        const auto view = [&](ID3D12Resource* res, DXGI_FORMAT format, UINT mips, D3D12_CPU_DESCRIPTOR_HANDLE at) {
            D3D12_SHADER_RESOURCE_VIEW_DESC d{};
            d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            d.Format = format;
            d.Texture2D.MipLevels = mips;
            f.device->CreateShaderResourceView(res, &d, at);
        };
        const auto move = [&](ID3D12Resource* res, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            const D3D12_RESOURCE_BARRIER b = barrierTransition(res, from, to);
            f.list->ResourceBarrier(1, &b);
        };
        constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        constexpr D3D12_RESOURCE_STATES kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
        constexpr DXGI_FORMAT kFp16 = DXGI_FORMAT_R16G16B16A16_FLOAT;

        readTiming(f.slot);
        if (queryHeap_)
            f.list->EndQuery(queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, f.slot * 2);

        ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
        f.list->SetDescriptorHeaps(1, heaps);

        // Display copies of the scene and of the PiP view.
        const bool pip = f.pipScope && slot.pipDisplay;
        move(f.mainColor, kTarget, kRead);
        if (pip)
            move(f.pipScope, kTarget, kRead);
        view(f.mainColor, kFp16, 1, cpu(0));
        if (pip)
            view(f.pipScope, kFp16, 1, cpu(1));
        view(slot.work.Get(), kFp16, 1, cpu(2));
        f.list->SetGraphicsRootSignature(convertRoot_.Get());
        f.list->SetPipelineState(f.grade ? convertAcesPso_.Get() : convertPso_.Get());
        f.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        float constants[8] = {f.exposure, 0.f, 0.f, 0.f};
        if (f.grade) {
            constants[1] = f.grade->saturation;
            std::memcpy(constants + 4, f.grade->color, sizeof(f.grade->color));
            constants[7] = f.grade->exposure;
        }
        f.list->SetGraphicsRoot32BitConstants(0, 8, constants, 0);
        const auto full = [&](D3D12_CPU_DESCRIPTOR_HANDLE rtv, UINT w, UINT h, std::size_t srv) {
            const D3D12_VIEWPORT vp{0.f, 0.f, static_cast<float>(w), static_cast<float>(h), 0.f, 1.f};
            const D3D12_RECT sc{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
            f.list->RSSetViewports(1, &vp);
            f.list->RSSetScissorRects(1, &sc);
            f.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            f.list->SetGraphicsRootDescriptorTable(1, gpu(srv));
            f.list->DrawInstanced(3, 1, 0, 0);
        };
        move(slot.sceneDisplay.Get(), kRead, kTarget);
        full(offsetCpu(rtvBase, rtvStride_, 0), f.width, f.height, 0);
        move(slot.sceneDisplay.Get(), kTarget, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (pip) {
            move(slot.pipDisplay.Get(), kRead, kTarget);
            full(offsetCpu(rtvBase, rtvStride_, 1), f.pipWidth, f.pipHeight, 1);
            move(slot.pipDisplay.Get(), kTarget, kRead);
            move(f.pipScope, kRead, kTarget);
        }
        move(slot.work.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST);
        f.list->CopyResource(slot.work.Get(), slot.sceneDisplay.Get());
        move(slot.work.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kTarget);
        move(slot.sceneDisplay.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, kRead);

        // s_tonemap: one texel holding the exposure grade uses this frame.
        // Drawn, not cleared: a clear to a per-frame value raises a debug-layer warning.
        move(slot.tone.Get(), kRead, kTarget);
        f.list->SetPipelineState(tonePso_.Get());
        full(offsetCpu(rtvBase, rtvStride_, 3), 1, 1, 0);
        move(slot.tone.Get(), kTarget, kRead);

        const D3D12_VIEWPORT vp{0.f, 0.f, static_cast<float>(f.width), static_cast<float>(f.height), 0.f, 1.f};
        const D3D12_RECT sc{0, 0, static_cast<LONG>(f.width), static_cast<LONG>(f.height)};
        const D3D12_CPU_DESCRIPTOR_HANDLE workRtv = offsetCpu(rtvBase, rtvStride_, 2);
        f.list->RSSetViewports(1, &vp);
        f.list->RSSetScissorRects(1, &sc);
        f.list->OMSetRenderTargets(1, &workRtv, FALSE, nullptr);
        const D3D12_VERTEX_BUFFER_VIEW vbv{vertices, vertexBytes, sizeof(level_reticle::Vertex)};
        f.list->IASetVertexBuffers(0, 1, &vbv);

        for (std::size_t i = 0; i < draws.size() && i < kMaxDraws; ++i) {
            const level_reticle::Draw& d = *draws[i];
            const Shader* s = shader(f.device, d.psName + ".ps");
            if (!s || !s->pso)
                return E_FAIL;

            std::uint8_t* const cb = slot.cbMapped + i * kCbStride * kCbCount;
            std::memset(cb, 0, kCbStride * kCbCount);
            for (const Variable& v : s->variables) {
                float value[4]{};
                if (!constant(v.name, f, stream, d, value))
                    return E_FAIL; // checked when the pipeline was built
                std::memcpy(cb + v.buffer * kCbStride + v.offset, value, std::min<UINT>(v.size, 16u));
            }

            const std::size_t table = 3 + i * kSrvs;
            for (UINT t = 0; t < kSrvs; ++t)
                view(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, 1, cpu(table + t));
            for (const Resource& r : s->textures) {
                const D3D12_CPU_DESCRIPTOR_HANDLE at = cpu(table + r.slot);
                if (r.name == "s_tonemap") {
                    view(slot.tone.Get(), kFp16, 1, at);
                } else if (r.name == "s_prev_frame") {
                    view(pip ? slot.pipDisplay.Get() : slot.sceneDisplay.Get(), kFp16, 1, at);
                } else if (r.name == "s_main_scene") {
                    view(slot.sceneDisplay.Get(), kFp16, 1, at);
                } else if (r.name == "s_position" && thermal.ready()) {
                    view(thermal.position, kFp16, 1, at);
                } else if (r.name == "s_heat" && thermal.ready()) {
                    view(thermal.heat, DXGI_FORMAT_R8G8B8A8_UNORM, 1, at);
                } else if (r.name == "s_blur_2" && thermal.ready()) {
                    view(thermal.blur, thermal.blur->GetDesc().Format, 1, at);
                } else if (const level_reticle::TextureIdentity* id = fileTexture(d, r.name)) {
                    const Texture tex = textures(*id);
                    if (!tex.resource)
                        return E_FAIL;
                    view(tex.resource, tex.format, tex.mips, at);
                } // Unbound inputs keep the null SRV.
            }

            f.list->SetGraphicsRootSignature(s->root.Get());
            f.list->SetPipelineState(s->pso.Get());
            for (UINT b = 0; b < kCbCount; ++b) {
                f.list->SetGraphicsRootConstantBufferView(
                    b, slot.cb->GetGPUVirtualAddress() + (i * kCbCount + b) * kCbStride);
            }
            f.list->SetGraphicsRootDescriptorTable(kCbCount, gpu(table));
            f.list->DrawInstanced(static_cast<UINT>(d.vertices.size()), 1, offsets[i], 0);
            if (draws.size() > 1 && r5_diag_gate::frameLog())
                emit("LEVELRETICLER4 submit frame=%u ord=%u shader=%s tex=%s verts=%u path=compiled",
                     stream.frame, static_cast<unsigned>(i), d.psName.c_str(), d.sBase.name.c_str(),
                     static_cast<unsigned>(d.vertices.size()));
        }

        // Covered pixels back to linear; grade applies the same map again.
        move(slot.work.Get(), kTarget, kRead);
        move(f.mainColor, kRead, kTarget);
        f.list->SetGraphicsRootSignature(convertRoot_.Get());
        f.list->SetGraphicsRoot32BitConstants(0, 8, constants, 0);
        if (f.grade) {
            // Grade shows these pixels as they are (lensHousing), so ACES is not
            // applied a second time. Main colour still gets the glass (approximate
            // linear) because bloom reads it.
            f.list->SetPipelineState(compositePso_.Get());
            full(f.mainRtv, f.width, f.height, 2);
            constexpr float clear[4]{};
            for (UINT i = 0; i < 3; ++i) {
                move(f.layers[i], kRead, kTarget);
                f.list->ClearRenderTargetView(f.layerRtvs[i], clear, 0, nullptr);
            }
            f.list->SetPipelineState(layersPso_.Get());
            f.list->RSSetViewports(1, &vp);
            f.list->RSSetScissorRects(1, &sc);
            f.list->OMSetRenderTargets(3, f.layerRtvs, FALSE, nullptr);
            f.list->SetGraphicsRootDescriptorTable(1, gpu(2));
            f.list->DrawInstanced(3, 1, 0, 0);
            f.list->OMSetRenderTargets(1, &f.mainRtv, FALSE, nullptr);
            for (UINT i = 0; i < 3; ++i)
                move(f.layers[i], kTarget, kRead);
        } else {
            f.list->SetPipelineState(compositePso_.Get());
            full(f.mainRtv, f.width, f.height, 2);
        }

        if (queryHeap_) {
            f.list->EndQuery(queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, f.slot * 2 + 1);
            f.list->ResolveQueryData(queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, f.slot * 2, 2,
                                     queryRead_.Get(), f.slot * 2 * sizeof(UINT64));
            queryState_[f.slot] = true;
        }
        const std::string key = draws[0]->psName + (pip ? "+pip" : "-pip");
        if (fallbackLogged_.insert({"draw", key}).second) {
            emit("LEVELRETICLER4 draw frame=%u draws=%u shader=%s exposure=%.6f pip=%d aces_order=%d",
                 stream.frame, static_cast<unsigned>(draws.size()), draws[0]->psName.c_str(), f.exposure, pip ? 1 : 0,
                 f.grade ? 1 : 0);
        }
        return S_OK;
    }

private:
    static constexpr UINT kSlotSrvs = 3 + kMaxDraws * kSrvs;

    struct Variable {
        std::string name;
        UINT buffer = 0, offset = 0, size = 0;
    };
    struct Resource {
        std::string name;
        UINT slot = 0;
    };
    struct Shader {
        std::uint64_t hash = 0;
        std::vector<Variable> variables;
        std::vector<Resource> textures;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
    };
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D12Resource> sceneDisplay, pipDisplay, work, tone, cb;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv;
        std::uint8_t* cbMapped = nullptr;
        UINT width = 0, height = 0, pipWidth = 0, pipHeight = 0;
    };

    void emit(const char* fmt, ...) const {
        char buf[768]{};
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(buf, sizeof(buf) - 1, fmt, args);
        va_end(args);
        if (log)
            log(buf);
    }

    static bool isFile(const std::string& n) {
        return n == "s_base" || n == "s_inside" || n == "s_dirt" || n == "s_heat_map" ||
               n == "s_bezel" || n == "s_bezel_bump";
    }

    static const level_reticle::TextureIdentity* fileTexture(const level_reticle::Draw& d, const std::string& name) {
        if (name == "s_base")
            return level_reticle::hasValidTexturePayload(d.sBase) ? &d.sBase : nullptr;
        for (const auto& t : d.r4Textures) {
            if (t.first == name && level_reticle::hasValidTexturePayload(t.second))
                return &t.second;
        }
        return nullptr;
    }

    // Every constant R4 sets for these shaders, with the value R4 uses.
    static bool constant(const std::string& n, const Frame& f, const level_reticle::Stream& s,
                         const level_reticle::Draw& d, float (&out)[4]) {
        const auto set = [&](const level_reticle::Vec4& v) {
            out[0] = v.x; out[1] = v.y; out[2] = v.z; out[3] = v.w;
            return true;
        };
        const level_reticle::ShaderExports& e = s.exports;
        const level_reticle::R4Globals& g = s.r4;
        if (n == "s3ds_param_1") return set(e.param1);
        if (n == "s3ds_param_2") return set(e.param2);
        if (n == "s3ds_param_3") return set(e.param3);
        if (n == "s3ds_param_4") return set(e.param4);
        if (n == "mark_number") return set(e.markNumber);
        if (n == "mark_color") return set(e.markColor);
        if (n == "m_hud_params") return set(e.hudParams);
        if (n == "s3ds_pip_params") return set(d.params.pipParams);
        if (n == "pip_lens_clamp_rect") return set({f.clamp.u0, f.clamp.v0, f.clamp.u1, f.clamp.v1});
        static constexpr const char* kEyecup[] = {"pip_eyecup_c", "pip_eyecup_a", "pip_eyecup_s", "pip_eyecup_t",
                                                  "pip_eyecup_c_old", "pip_eyecup_a_old", "pip_eyecup_b", "pip_eyecup_p"};
        for (std::size_t i = 0; i < 8; ++i) {
            if (n == kEyecup[i]) return set(g.eyecup[i]);
        }
        if (n == "pip_eyecup_d") return set({0.f, 0.f, 0.f, 0.f}); // the lens is not the scope body draw
        if (n == "L_material") return set(d.lMaterial);
        if (n == "timers") return set(g.timers);
        if (n == "fog_params") return set(g.fogParams);
        if (n == "fog_color") return set(g.fogColor);
        if (n == "L_ambient") return set(g.ambient);
        if (n == "L_hemi_color") return set(g.hemiColor);
        if (n == "L_sun_color") return set(g.sunColor);
        if (n == "L_sun_dir_w") return set(g.sunDir);
        if (n == "eye_position") return set(g.eyePosition);
        if (n == "ogse_c_screen") return set(g.screenParams);
        if (n == "screen_res" || n == "render_res") {
            const float w = static_cast<float>(f.width), h = static_cast<float>(f.height);
            return set({w, h, 1.f / w, 1.f / h});
        }
        return false;
    }

    static const char* source(const std::string& n) {
        if (n == "s_tonemap") return "grade_exposure_1x1";
        if (n == "s_prev_frame") return "pip_scope_or_scene_display";
        if (n == "s_main_scene") return "scene_display";
        if (isFile(n)) return "r4_pass_texture";
        if (n == "s_position" || n == "s_heat" || n == "s_blur_2") return "thermal_main";
        if (n == "s_reflection") return "MISSING_cube";
        return nullptr;
    }

    const Shader* shader(ID3D12Device* device, const std::string& name) {
        const auto blob = level_reticle_r4ps::find(name);
        if (!blob)
            return nullptr;
        const auto found = shaders_.find(name);
        if (found != shaders_.end() && found->second.hash == blob->hash)
            return &found->second;
        Shader& s = shaders_[name];
        s = Shader{};
        s.hash = blob->hash;
        const HRESULT hr = build(device, name, *blob, s);
        emit("LEVELRETICLER4 pipeline shader=%s hash=%016llx bytes=%u built=%d hr=0x%08x", name.c_str(),
             static_cast<unsigned long long>(blob->hash), static_cast<unsigned>(blob->bytes.size()),
             s.pso ? 1 : 0, static_cast<unsigned>(hr));
        return &s;
    }

    HRESULT build(ID3D12Device* device, const std::string& name, const level_reticle_r4ps::Blob& blob, Shader& s) {
        HRESULT hr = ensureShared(device);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        hr = D3DReflect(blob.bytes.data(), blob.bytes.size(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC desc{};
        reflection->GetDesc(&desc);
        std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
        bool unknown = false;
        for (UINT i = 0; i < desc.BoundResources; ++i) {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            reflection->GetResourceBindingDesc(i, &bind);
            if (bind.Type == D3D_SIT_SAMPLER) {
                const std::string n = bind.Name;
                if (n != "smp_base" && n != "smp_rtlinear" && n != "smp_nofilter") {
                    unknown = true;
                    emit("LEVELRETICLER4 bind shader=%s sampler=%s UNKNOWN", name.c_str(), bind.Name);
                    continue;
                }
                D3D12_STATIC_SAMPLER_DESC sd{};
                sd.Filter = n == "smp_base" ? D3D12_FILTER_ANISOTROPIC
                    : n == "smp_rtlinear" ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
                sd.MaxAnisotropy = 16;
                sd.MipLODBias = r5_sampler::mainMipBias();
                const auto address = n == "smp_base" ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                sd.AddressU = sd.AddressV = sd.AddressW = address;
                sd.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
                sd.MaxLOD = D3D12_FLOAT32_MAX;
                sd.ShaderRegister = bind.BindPoint;
                sd.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
                samplers.push_back(sd);
                emit("LEVELRETICLER4 bind shader=%s sampler=%s s%u", name.c_str(), bind.Name, bind.BindPoint);
            } else if (bind.Type == D3D_SIT_TEXTURE) {
                const char* from = source(bind.Name);
                if (!from || bind.BindPoint >= kSrvs ||
                    (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D && std::strcmp(bind.Name, "s_reflection") != 0)) {
                    unknown = true;
                    from = "UNKNOWN";
                }
                s.textures.push_back({bind.Name, bind.BindPoint});
                emit("LEVELRETICLER4 bind shader=%s texture=%s t%u source=%s", name.c_str(), bind.Name, bind.BindPoint, from);
            } else if (bind.Type == D3D_SIT_CBUFFER) {
                auto* buffer = reflection->GetConstantBufferByName(bind.Name);
                D3D12_SHADER_BUFFER_DESC bd{};
                if (!buffer || FAILED(buffer->GetDesc(&bd)) || bind.BindPoint >= kCbCount || bd.Size > kCbStride) {
                    unknown = true;
                    emit("LEVELRETICLER4 bind shader=%s cbuffer=%s UNSUPPORTED b%u", name.c_str(), bind.Name, bind.BindPoint);
                    continue;
                }
                for (UINT v = 0; v < bd.Variables; ++v) {
                    D3D12_SHADER_VARIABLE_DESC vd{};
                    buffer->GetVariableByIndex(v)->GetDesc(&vd);
                    if (!(vd.uFlags & D3D_SVF_USED))
                        continue;
                    Frame frame{};
                    frame.width = frame.height = 1;
                    float value[4]{};
                    const bool known = vd.Size <= 16 &&
                        constant(vd.Name, frame, level_reticle::Stream{}, level_reticle::Draw{}, value);
                    unknown |= !known;
                    s.variables.push_back({vd.Name, bind.BindPoint, vd.StartOffset, vd.Size});
                    emit("LEVELRETICLER4 bind shader=%s constant=%s b%u+%u %s", name.c_str(), vd.Name,
                         bind.BindPoint, vd.StartOffset, known ? "bound" : "UNKNOWN");
                }
            } else {
                unknown = true;
                emit("LEVELRETICLER4 bind shader=%s resource=%s UNKNOWN", name.c_str(), bind.Name);
            }
        }
        if (unknown)
            return E_NOTIMPL;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = kSrvs;
        D3D12_ROOT_PARAMETER params[kCbCount + 1]{};
        for (UINT b = 0; b < kCbCount; ++b) {
            params[b].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[b].Descriptor.ShaderRegister = b;
            params[b].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        params[kCbCount].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kCbCount].DescriptorTable = {1, &range};
        params[kCbCount].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        hr = createRoot(device, params, kCbCount + 1, samplers.data(), static_cast<UINT>(samplers.size()),
                        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT, s.root);
        if (FAILED(hr))
            return hr;

        static constexpr D3D12_INPUT_ELEMENT_DESC kLayout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"POSITION", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 60, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"POSITION", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, 72, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TANGENT", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 84, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BINORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 96, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 108, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = baseDesc(s.root.Get());
        pd.InputLayout = {kLayout, 10};
        pd.VS = {vs_->GetBufferPointer(), vs_->GetBufferSize()};
        pd.PS = {blob.bytes.data(), blob.bytes.size()};
        auto& blend = pd.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_ONE;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        return r5_shader::graphicsPipeline(device, &pd, IID_PPV_ARGS(&s.pso));
    }

    static D3D12_GRAPHICS_PIPELINE_STATE_DESC baseDesc(ID3D12RootSignature* root) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root;
        pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pd.SampleMask = UINT_MAX;
        pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        pd.RasterizerState.DepthClipEnable = TRUE;
        pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pd.NumRenderTargets = 1;
        pd.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        pd.SampleDesc.Count = 1;
        return pd;
    }

    static HRESULT createRoot(ID3D12Device* device, const D3D12_ROOT_PARAMETER* params, UINT count,
                              const D3D12_STATIC_SAMPLER_DESC* samplers, UINT samplerCount,
                              D3D12_ROOT_SIGNATURE_FLAGS flags, Microsoft::WRL::ComPtr<ID3D12RootSignature>& out) {
        const D3D12_ROOT_SIGNATURE_DESC rd{count, params, samplerCount, samplers, flags};
        Microsoft::WRL::ComPtr<ID3DBlob> blob, err;
        const HRESULT hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
        if (FAILED(hr))
            return hr;
        return device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&out));
    }

    HRESULT ensureShared(ID3D12Device* device) {
        if (compositePso_)
            return S_OK;
        static constexpr char sourceText[] = R"(
struct vf {
    float4 hpos : SV_Position;
    float2 tc0 : TEXCOORD0;
    float3 w_P : POSITION0;
    float3 w_T : TANGENT0;
    float3 w_B : BINORMAL0;
    float3 w_N : NORMAL0;
    float3 v_P : POSITION1;
    float3 v_T : TANGENT1;
    float3 v_B : BINORMAL1;
    float3 v_N : NORMAL1;
};
struct vsin {
    float4 hpos : POSITION0;
    float2 tc0 : TEXCOORD0;
    float3 w_P : POSITION1;
    float3 w_T : TANGENT0;
    float3 w_B : BINORMAL0;
    float3 w_N : NORMAL0;
    float3 v_P : POSITION2;
    float3 v_T : TANGENT1;
    float3 v_B : BINORMAL1;
    float3 v_N : NORMAL1;
};
vf VSMain(vsin i) {
    vf o;
    o.hpos = i.hpos; o.tc0 = i.tc0;
    o.w_P = i.w_P; o.w_T = i.w_T; o.w_B = i.w_B; o.w_N = i.w_N;
    o.v_P = i.v_P; o.v_T = i.v_T; o.v_B = i.v_B; o.v_N = i.v_N;
    return o;
}
float4 VSFull(uint id : SV_VertexID) : SV_Position {
    return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1);
}
Texture2D t0 : register(t0);
cbuffer c : register(b0) { float4 params; float4 cdl; }; // x = exposure, y = saturation; cdl = colour, exposure
float4 PSDisplay(float4 p : SV_Position) : SV_Target {
    float3 x = max(t0.Load(int3(p.xy, 0)).rgb * params.x, 0.0);
    x /= 1.0 + x;
    return float4(x <= 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1.0 / 2.4) - 0.055, 0.0);
}
float4 PSTone(float4 p : SV_Position) : SV_Target { return params.x; }
// Lens-layer form (level_grade_shader.h lensHousing): back.a 0.5 with a zero
// seam factor makes grade show scope2.rgb, a display value, on this pixel.
void PSLayers(float4 p : SV_Position, out float4 back : SV_Target0,
              out float4 scope1 : SV_Target1, out float4 scope2 : SV_Target2) {
    const float4 v = t0.Load(int3(p.xy, 0));
    if (v.a <= 0.0) discard;
    back = float4(0.0, 0.0, 0.0, 0.5);
    scope1 = 0.0;
    scope2 = float4(saturate(v.rgb), 0.0);
}
float4 PSLinear(float4 p : SV_Position) : SV_Target {
    const float4 v = t0.Load(int3(p.xy, 0));
    if (v.a <= 0.0) discard;
    const float3 d = clamp(v.rgb, 0.0, 0.9999);
    const float3 y = d <= 0.04045 ? d / 12.92 : pow((d + 0.055) / 1.055, 2.4);
    return float4(min(y / (1.0 - y) / params.x, 65504.0), saturate(v.a));
}
)";
        const std::string acesText = std::string(level_r4_aces_shader::source) + R"(
Texture2D t0 : register(t0);
cbuffer c : register(b0) { float4 params; float4 cdl; };
float4 PSDisplayAces(float4 p : SV_Position) : SV_Target {
    const float3 x = max(t0.Load(int3(p.xy, 0)).rgb * params.x, 0.0);
    return float4(r4MainAcesDisplay(x, cdl.rgb, cdl.a, params.y), 0.0);
}
)";
        const auto compile = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            const HRESULT hr = r5_shader::compile(sourceText, sizeof(sourceText) - 1, "r5_native_reticle_r4.h", nullptr, nullptr,
                                          entry, target, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
                                          0, &out, &errors);
            if (FAILED(hr) && errors)
                emit("LEVELRETICLER4 compile_error %s", static_cast<const char*>(errors->GetBufferPointer()));
            return hr;
        };
        Microsoft::WRL::ComPtr<ID3DBlob> display, linear, tone, layers, displayAces;
        HRESULT hr = compile("VSMain", "vs_5_0", vs_);
        if (SUCCEEDED(hr)) hr = compile("VSFull", "vs_5_0", fullVs_);
        if (SUCCEEDED(hr)) hr = compile("PSDisplay", "ps_5_0", display);
        if (SUCCEEDED(hr)) hr = compile("PSLinear", "ps_5_0", linear);
        if (SUCCEEDED(hr)) hr = compile("PSTone", "ps_5_0", tone);
        if (SUCCEEDED(hr)) hr = compile("PSLayers", "ps_5_0", layers);
        if (SUCCEEDED(hr)) {
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            hr = r5_shader::compile(acesText.data(), acesText.size(), "r5_native_reticle_r4_aces", nullptr, nullptr,
                            "PSDisplayAces", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &displayAces, &errors);
            if (FAILED(hr) && errors)
                emit("LEVELRETICLER4 compile_error %s", static_cast<const char*>(errors->GetBufferPointer()));
        }
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, 8};
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        hr = createRoot(device, params, 2, nullptr, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE, convertRoot_);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = baseDesc(convertRoot_.Get());
        pd.VS = {fullVs_->GetBufferPointer(), fullVs_->GetBufferSize()};
        pd.PS = {display->GetBufferPointer(), display->GetBufferSize()};
        hr = r5_shader::graphicsPipeline(device, &pd, IID_PPV_ARGS(&convertPso_));
        if (FAILED(hr))
            return hr;
        pd.PS = {displayAces->GetBufferPointer(), displayAces->GetBufferSize()};
        hr = r5_shader::graphicsPipeline(device, &pd, IID_PPV_ARGS(&convertAcesPso_));
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC lp = pd;
        lp.PS = {layers->GetBufferPointer(), layers->GetBufferSize()};
        lp.NumRenderTargets = 3;
        lp.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        for (UINT i = 0; i < 3; ++i)
            lp.RTVFormats[i] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        lp.BlendState.IndependentBlendEnable = FALSE;
        hr = r5_shader::graphicsPipeline(device, &lp, IID_PPV_ARGS(&layersPso_));
        if (FAILED(hr))
            return hr;
        pd.PS = {tone->GetBufferPointer(), tone->GetBufferSize()};
        hr = r5_shader::graphicsPipeline(device, &pd, IID_PPV_ARGS(&tonePso_));
        if (FAILED(hr))
            return hr;
        pd.PS = {linear->GetBufferPointer(), linear->GetBufferSize()};

        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = static_cast<UINT>(slots_.size()) * kSlotSrvs;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap_));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        rtvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        createTiming(device);
        return r5_shader::graphicsPipeline(device, &pd, IID_PPV_ARGS(&compositePso_));
    }

    static HRESULT createTarget(ID3D12Device* device, UINT w, UINT h, Microsoft::WRL::ComPtr<ID3D12Resource>& out) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = w;
        desc.Height = h;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&out));
    }

    HRESULT ensureSlot(const Frame& f) {
        Slot& s = slots_[f.slot];
        const UINT pw = f.pipScope ? f.pipWidth : 0, ph = f.pipScope ? f.pipHeight : 0;
        if (s.work && s.width == f.width && s.height == f.height && s.pipWidth == pw && s.pipHeight == ph)
            return S_OK;
        if (!s.cb) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = static_cast<UINT64>(kMaxDraws) * kCbStride * kCbCount;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            HRESULT hr = f.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&s.cb));
            if (FAILED(hr))
                return hr;
            const D3D12_RANGE none{0, 0};
            hr = s.cb->Map(0, &none, reinterpret_cast<void**>(&s.cbMapped));
            if (FAILED(hr))
                return hr;
            D3D12_DESCRIPTOR_HEAP_DESC hd{};
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            hd.NumDescriptors = 4;
            hr = f.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&s.rtv));
            if (FAILED(hr))
                return hr;
        }
        s.sceneDisplay.Reset();
        s.pipDisplay.Reset();
        s.work.Reset();
        HRESULT hr = createTarget(f.device, f.width, f.height, s.sceneDisplay);
        if (SUCCEEDED(hr) && !s.tone) hr = createTarget(f.device, 1, 1, s.tone);
        if (SUCCEEDED(hr) && pw && ph) hr = createTarget(f.device, pw, ph, s.pipDisplay);
        if (SUCCEEDED(hr)) hr = createTarget(f.device, f.width, f.height, s.work);
        if (FAILED(hr))
            return hr;
        ID3D12Resource* const targets[4] = {s.sceneDisplay.Get(), s.pipDisplay.Get(), s.work.Get(), s.tone.Get()};
        for (UINT i = 0; i < 4; ++i) {
            if (targets[i])
                f.device->CreateRenderTargetView(targets[i], nullptr,
                    offsetCpu(s.rtv->GetCPUDescriptorHandleForHeapStart(), rtvStride_, i));
        }
        s.width = f.width;
        s.height = f.height;
        s.pipWidth = pw;
        s.pipHeight = ph;
        return S_OK;
    }

    // GPU cost of the whole compiled path, logged once.
    void createTiming(ID3D12Device* device) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
        if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue))) ||
            FAILED(queue->GetTimestampFrequency(&frequency_)))
            return;
        D3D12_QUERY_HEAP_DESC hd{};
        hd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        hd.Count = static_cast<UINT>(slots_.size()) * 2;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = hd.Count * sizeof(UINT64);
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&queryRead_))) ||
            FAILED(device->CreateQueryHeap(&hd, IID_PPV_ARGS(&queryHeap_))))
            queryHeap_.Reset();
    }

    void readTiming(unsigned slot) {
        if (!queryHeap_ || !queryState_[slot] || !frequency_ || timingSamples_ >= 64)
            return;
        const D3D12_RANGE range{slot * 2 * sizeof(UINT64), (slot * 2 + 2) * sizeof(UINT64)};
        UINT64* data = nullptr;
        if (FAILED(queryRead_->Map(0, &range, reinterpret_cast<void**>(&data))))
            return;
        timingTicks_ += data[slot * 2 + 1] - data[slot * 2];
        const D3D12_RANGE none{0, 0};
        queryRead_->Unmap(0, &none);
        if (++timingSamples_ == 64)
            emit("LEVELRETICLER4 gpu_ms=%.4f samples=64",
                 1000.0 * static_cast<double>(timingTicks_) / 64.0 / static_cast<double>(frequency_));
    }

    std::map<std::string, Shader> shaders_;
    std::array<Slot, 4> slots_{};
    Microsoft::WRL::ComPtr<ID3D12RootSignature> convertRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> convertPso_, tonePso_, compositePso_, convertAcesPso_, layersPso_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_, fullVs_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> queryHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> queryRead_;
    std::array<bool, 4> queryState_{};
    UINT64 frequency_ = 0, timingTicks_ = 0;
    UINT timingSamples_ = 0, srvStride_ = 0, rtvStride_ = 0;
    std::uint32_t revision_ = 0;
    std::set<std::pair<std::string, std::string>> fallbackLogged_;
};

} // namespace r5_reticle

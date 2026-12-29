#pragma once

// r5_native_rigid.h — N6 M1 (A): native D3D12 side of the rigid-body
// diagnostic overlay.
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL, the C++ standard library, the shared
// level_rigid_shader.h constants and the sibling arena/pipeline units.
// C++20, NOMINMAX, namespace r5::native. Single render thread; no
// exceptions escape.
//
// The producer's stream type is level_rigid::Stream (frozen N6 M1
// interface, owned by level_rigid.h): active, generation, draws[] with
// object, lifetime, model, child, bone, mesh, first, count, vertices,
// history, world[16], previous[16], vb[] of 24-byte position+normal
// vertices and ib[] of uint16 indices. Compile-time size checks below
// pin the vertex and matrix ABI the input layout relies on.
//
// Placement: the caller issues record() after all its static geometry
// with the same viewport, scissor and MRT bindings still set. record()
// sets its own root signature and PSO, so after a frame that drew at
// least one rigid draw the caller must restore its own root signature
// and PSO. Inactive streams cost no GPU work at all: no pipeline
// compile, no uploads, no state changes.
//
// Deferred G-buffer mode (Worker K): passing a non-null deferredView
// selects a separate three-target pipeline (same ID R32_UINT, same neutral
// base/gloss RGBA8, plus the PackPosition RGBA16F plane) with the same
// position, coverage, ID, depth, real normals (rotated to view space) and
// prior transforms. The caller keeps one RigidPass instance per mode; the
// first non-empty record pins the mode and any later opposite-mode record
// fails with E_UNEXPECTED until reset(). See record() for the pointer
// contract and the neutral-calibration and HUD limitations.
//
// N7 M1 deferred animated models (Worker K): the deferred variant now
// shades the full model (Worker C deferredSource plus the shared model
// fragment, entries VSDeferred/PSDeferred) and every non-empty deferred
// record requires the resident ModelCache and exactly one
// level_model_surface::Binding per draw. PN bindings (isPN) draw through
// the sibling patch PSO (strict O3 HSModel/DSModel, PATCH topology,
// 3-point patch lists) with b3 from tessProjection/tessFactor(tessLod),
// chosen per draw with changes only. See record() and
// r5_native_model_bind.h. The legacy two-target path is untouched.
// Author: Muse Spark (Meta, T3 Code).
//
// Per issued draw (GPU issue order, dense 0-based cursor): the whole
// local VB (vertices * 24 bytes) and IB (indices * 2 bytes) are uploaded
// through the slot-owned frame arena, one b0 constant buffer carrying
// the view projection, the draw world/previous matrices and the MRT id
// (0x80000000u | cursor) is bound by GPU virtual address — no
// descriptors — and the draw is issued indexed with (count, first,
// base 0). Every successfully issued draw appends one IssuedDraw to the
// caller's vector in issue order; receipt() serializes that vector to
// the 46-word-per-draw raw LE file body at retire time.
//
// Failure model: bad pointers report E_POINTER, malformed stream data
// reports E_INVALIDARG, exhausted arena or host allocation reports
// E_OUTOFMEMORY. Shader compile and PSO creation failures propagate.
// Failed calls append nothing further and leave the generation out
// parameter zeroed; the caller poisons its sticky HRESULT.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_cull.h"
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
#include <utility>
#include <vector>

#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_object_velocity_shader.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_rigid_shader.h"
#include "r5_native_arena.h"
#include "r5_native_model_bind.h"
#include "r5_native_pipeline.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class RigidPass
{
public:
    static constexpr std::uint32_t kIdHighBit = 0x80000000u;
    static constexpr std::size_t kMaxDraws = 4096;
    static constexpr std::size_t kMaxVertices = 65536;
    static constexpr std::size_t kVertexBytes = 24;
    static constexpr std::size_t kReceiptWordsPerDraw = 46;

    // One actually issued draw, in GPU issue order. Plain data: the
    // retire path serializes these with no further GPU or stream access.
    struct IssuedDraw
    {
        std::uint32_t object = 0;
        std::uint32_t lifetime = 0;
        std::uint64_t model = 0;
        std::uint32_t child = 0;
        std::uint32_t bone = 0;
        std::uint64_t mesh = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        std::uint32_t vertices = 0;
        bool history = false;
        float world[16]{};
        float previous[16]{};
    };

    // Per-instance pipeline mode. The first non-empty record pins it;
    // a later opposite-mode record fails until reset(). Inactive and
    // empty streams never pin and accept either mode.
    enum class Mode : std::uint8_t
    {
        Unset,
        Legacy,
        Deferred,
    };

    RigidPass() = default;
    RigidPass(const RigidPass&) = delete;
    RigidPass& operator=(const RigidPass&) = delete;

    static_assert(sizeof(level_rigid::Vertex) == kVertexBytes,
        "level_rigid::Vertex must be 24 bytes (position + normal)");
    static_assert(sizeof(level_rigid::Draw::world) == 16 * sizeof(float),
        "level_rigid::Draw::world must be 16 floats");
    static_assert(sizeof(level_rigid::Draw::previous) == 16 * sizeof(float),
        "level_rigid::Draw::previous must be 16 floats");

    // Issues every draw of an active stream in order. Clears issued and
    // zeroes generation first; on success generation carries the stream
    // generation and drew reports whether any draw was issued (false for
    // empty streams, which still carry the generation). Inactive streams
    // return S_OK immediately with empty output: zero GPU cost.
    //
    // The optional LAST argument selects the deferred G-buffer pipeline:
    // null (the default) keeps the original two-target diagnostic exactly;
    // non-null points at view.lighting.view[16] row-major (all 16 floats
    // finite, else E_INVALIDARG) and records the three-target variant
    // instead: SV_Target0 carries the same MRT id, Target1 the neutral
    // base/gloss calibration (RGB 0.5, gloss 0), Target2 the
    // level_gbuffer::PackPosition of the normalized view-space normal, the
    // interpolated clip W as positive view depth, and neutral hemi 0.5 /
    // material 0. Only the lighting-view rotation columns are consumed;
    // translation is never applied to normals. There are no dynamic
    // material inputs in N6, so this first instrumentation hard-codes the
    // neutral calibration (no motion tint); real per-draw material data is
    // still missing and must extend the stream, receipts and uploads
    // together. HUD (hands) pixels reuse the same world rotation columns as
    // an approximation: full HUD reconstruction needs the hands
    // view/projection chain, which this pass does not take.
    //
    // The caller keeps separate RigidPass instances per mode. The first
    // non-empty record pins the instance mode; a later record with the
    // opposite mode fails with E_UNEXPECTED and appends nothing. Inactive
    // and empty streams never pin and accept either mode. reset() unpins.
    //
    // N7 M1 model arguments (appended after deferredView, both default
    // null so legacy calls compile unchanged): a non-empty deferred
    // record requires both a resident ModelCache and exactly one Binding
    // per draw (null models/bindings report E_POINTER, size mismatches
    // E_INVALIDARG); legacy records never consume them and fail closed
    // with E_INVALIDARG when either is non-null. Empty draws stay valid
    // with zero work and no model requirement.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float viewProjection[16],
        const level_rigid::Stream& stream, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew,
        const float* deferredView = nullptr, ModelCache* models = nullptr,
        const std::vector<level_model_surface::Binding>* bindings = nullptr,
        const float* worldLensVP = nullptr)
    {
        issued.clear();
        generation = 0;
        drew = false;
        if (!stream.active)
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr ||
            viewProjection == nullptr)
        {
            return E_POINTER;
        }
        if (stream.generation == 0)
            return E_INVALIDARG;
        if (stream.draws.size() > kMaxDraws)
            return E_INVALIDARG;
        if (stream.draws.empty())
        {
            generation = stream.generation;
            return S_OK;
        }
        const bool deferred = (deferredView != nullptr);
        if (deferred)
        {
            for (unsigned i = 0; i < 16; ++i)
            {
                if (!std::isfinite(deferredView[i]))
                    return E_INVALIDARG;
            }
        }
        if (mode_ == Mode::Unset)
            mode_ = deferred ? Mode::Deferred : Mode::Legacy;
        else if ((mode_ == Mode::Deferred) != deferred)
            return R5_UNEXPECTED;
        if (deferred)
        {
            if (models == nullptr || bindings == nullptr)
                return E_POINTER;
            if (bindings->size() != stream.draws.size())
                return E_INVALIDARG;
        }
        else if (models != nullptr || bindings != nullptr)
        {
            return E_INVALIDARG;
        }
        HRESULT hr = deferred ? ensureModel(device) : ensure(device);
        if (FAILED(hr))
            return hr;
        try
        {
            issued.reserve(stream.draws.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        // One root signature and one heap binding per stream; the
        // PSO/topology follow each draw's PN mode below, changing only
        // when PN and triangle draws alternate.
        bool haveModelPso = false;
        bool useModelPatch = false;
        if (deferred)
        {
            list->SetGraphicsRootSignature(modelRoot_.Get());
            ModelStreamBind streamBind{};
            hr = beginModelStream(list, kRigidModelRoot, models, streamBind);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            list->SetGraphicsRootSignature(cache_->root());
            list->SetPipelineState(pso_);
        }
        std::uint32_t cursor = 0;
        for (const auto& draw : stream.draws)
        {
            const level_model_surface::Binding* binding =
                deferred ? &(*bindings)[cursor] : nullptr;
            const float* rasterVP = viewProjection;
            if (binding && binding->mode == level_model_surface::Mode::WorldLensDepth)
            {
                if (!worldLensVP)
                    return E_INVALIDARG;
                rasterVP = worldLensVP;
                hr = selectWorldLensDepth(device, list);
                if (FAILED(hr))
                    return hr;
                haveModelPso = false;
            }
            else if (deferred)
            {
                hr = selectModelPso(list,
                    level_model_surface::isPN(binding->mode),
                    modelPso_.Get(), modelPatchPso_.Get(), useModelPatch, haveModelPso);
                if (FAILED(hr))
                    return hr;
            }
            hr = drawOnce(list, arena, rasterVP, draw, cursor, issued,
                deferredView, models, binding);
            if (FAILED(hr))
                return hr;
            ++cursor;
        }
        drew = !issued.empty();
        generation = stream.generation;
        return S_OK;
    }

    // Serializes issued draws (GPU issue order) to the raw LE file body:
    // 46 words per draw — ordinal, object, lifetime, modelLo/Hi, child,
    // bone, meshLo/Hi, first, count, vertices, history, generation, then
    // world[16] and previous[16] float bits. Empty input yields empty
    // output. Throws std::length_error on oversized input, may throw
    // std::bad_alloc; the caller converts to HRESULT.
    static std::string receipt(
        const std::vector<IssuedDraw>& draws, std::uint32_t generation)
    {
        if (draws.size() > kMaxDraws)
            throw std::length_error("rigid receipt too large");
        if (draws.size() >
            (std::numeric_limits<std::size_t>::max() / kReceiptWordsPerDraw) /
                sizeof(std::uint32_t))
        {
            throw std::length_error("rigid receipt too large");
        }
        std::string bytes;
        bytes.reserve(draws.size() * kReceiptWordsPerDraw * sizeof(std::uint32_t));
        std::uint32_t ordinal = 0;
        for (const IssuedDraw& draw : draws)
        {
            appendLe32(bytes, ordinal++);
            appendLe32(bytes, draw.object);
            appendLe32(bytes, draw.lifetime);
            appendLe64(bytes, draw.model);
            appendLe32(bytes, draw.child);
            appendLe32(bytes, draw.bone);
            appendLe64(bytes, draw.mesh);
            appendLe32(bytes, draw.first);
            appendLe32(bytes, draw.count);
            appendLe32(bytes, draw.vertices);
            appendLe32(bytes, draw.history ? 1u : 0u);
            appendLe32(bytes, generation);
            for (float value : draw.world)
                appendBits(bytes, value);
            for (float value : draw.previous)
                appendBits(bytes, value);
        }
        return bytes;
    }

    // Rest-of-M1: per-object velocity overlay. Re-issues every draw of
    // an active stream into the caller's velocity target (already
    // bound with the main depth, depth test EQUAL, writes off):
    // only position coverage matters, so the arena vertex/index copies
    // are re-uploaded and the model textures are never bound. The
    // caller binds RTV/DSV and the viewport/scissor.
    HRESULT recordVelocity(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, FrameArena* arena,
        const float viewProjection[16], const float prevViewProjection[16],
        const level_rigid::Stream& stream, const std::vector<level_model_surface::Binding>& bindings)
    {
        if (!bindings.empty() && bindings.size() != stream.draws.size())
            return E_INVALIDARG;
        if (!stream.active || stream.draws.empty())
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr ||
            viewProjection == nullptr || prevViewProjection == nullptr)
            return E_POINTER;
        HRESULT hr = ensureVelocity(device);
        if (FAILED(hr))
            return hr;
        list->SetGraphicsRootSignature(velocityRoot_.Get());
        list->SetPipelineState(velocityPso_.Get());
        std::uint32_t cursor = 0;
        for (const level_rigid::Draw& draw : stream.draws)
        {
            if (!bindings.empty() && bindings[cursor].mode == level_model_surface::Mode::WorldLensDepth)
            {
                ++cursor; // 3dss_base.ps leaves velocity untouched.
                continue;
            }
            const std::size_t vbCount = draw.vb.size();
            const std::size_t ibCount = draw.ib.size();
            if (draw.count == 0 || draw.count % 3 != 0 || vbCount == 0 ||
                ibCount == 0 ||
                static_cast<std::uint64_t>(draw.first) + draw.count > ibCount)
                return E_INVALIDARG;
            level_object_velocity::Constants constants{};
            std::memcpy(constants.vp, viewProjection, sizeof constants.vp);
            std::memcpy(constants.world, draw.world, sizeof constants.world);
            std::memcpy(constants.previous, draw.previous,
                sizeof constants.previous);
            std::memcpy(constants.prevVp, prevViewProjection,
                sizeof constants.prevVp);
            constants.id = kIdHighBit | cursor;
            UploadSlice constantsUpload{};
            hr = arena->constants(&constants, sizeof constants,
                constantsUpload);
            if (FAILED(hr))
                return hr;
            const std::uint64_t vbBytes =
                static_cast<std::uint64_t>(vbCount) * kVertexBytes;
            const std::uint64_t ibBytes =
                static_cast<std::uint64_t>(ibCount) * sizeof(std::uint16_t);
            UploadSlice vertexUpload{};
            hr = arena->upload(vbBytes, 16, vertexUpload);
            if (FAILED(hr))
                return hr;
            std::memcpy(vertexUpload.cpu, draw.vb.data(),
                static_cast<std::size_t>(vbBytes));
            UploadSlice indexUpload{};
            hr = arena->upload(ibBytes, 16, indexUpload);
            if (FAILED(hr))
                return hr;
            std::memcpy(indexUpload.cpu, draw.ib.data(),
                static_cast<std::size_t>(ibBytes));
            list->SetGraphicsRootConstantBufferView(0, constantsUpload.gpu);
            D3D12_VERTEX_BUFFER_VIEW vbView{};
            vbView.BufferLocation = vertexUpload.gpu;
            vbView.SizeInBytes = static_cast<UINT>(vbBytes);
            vbView.StrideInBytes = static_cast<UINT>(kVertexBytes);
            list->IASetVertexBuffers(0, 1, &vbView);
            D3D12_INDEX_BUFFER_VIEW ibView{};
            ibView.BufferLocation = indexUpload.gpu;
            ibView.SizeInBytes = static_cast<UINT>(ibBytes);
            ibView.Format = DXGI_FORMAT_R16_UINT;
            list->IASetIndexBuffer(&ibView);
            list->DrawIndexedInstanced(draw.count, 1, draw.first, 0, 0);
            ++cursor;
        }
        return S_OK;
    }

    void reset()
    {
        cache_.reset();
        pso_ = nullptr;
        vs_.Reset();
        ps_.Reset();
        velocityRoot_.Reset();
        velocityVs_.Reset();
        velocityPs_.Reset();
        velocityPso_.Reset();
        lensDepthPso_.Reset();
        modelRoot_.Reset();
        modelVs_.Reset();
        modelPs_.Reset();
        modelHs_.Reset();
        modelDs_.Reset();
        modelPso_.Reset();
        modelPatchPso_.Reset();
        mode_ = Mode::Unset;
    }

private:
    // Rest-of-M1: velocity overlay pipeline (own root: one VS CBV).
    HRESULT ensureVelocity(ID3D12Device* device)
    {
        if (velocityPso_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_object_velocity::source,
            sizeof(level_object_velocity::source) - 1,
            "level_object_velocity_shader.h", nullptr, nullptr, "VSRigid",
            "vs_5_0", flags, 0, &velocityVs_, &errors);
        if (FAILED(hr) || !velocityVs_)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_object_velocity::source,
            sizeof(level_object_velocity::source) - 1,
            "level_object_velocity_shader.h", nullptr, nullptr, "PSMain",
            "ps_5_0", flags, 0, &velocityPs_, &errors);
        if (FAILED(hr) || !velocityPs_)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_ROOT_PARAMETER params[1]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 1;
        rootDesc.pParameters = params;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(&rootDesc,
            D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&velocityRoot_));
        if (FAILED(hr))
            return hr;
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = velocityRoot_.Get();
        desc.VS.pShaderBytecode = velocityVs_->GetBufferPointer();
        desc.VS.BytecodeLength = velocityVs_->GetBufferSize();
        desc.PS.pShaderBytecode = velocityPs_->GetBufferPointer();
        desc.PS.BytecodeLength = velocityPs_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 1;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        // EQUAL, not LESS_EQUAL: the overlay clip math is identical
        // to the G-buffer draw, so the winner's depth is bit-equal;
        // LESS_EQUAL also admitted alpha-cutout fragments the
        // G-buffer discarded (sky-depth leaks, round 5).
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&velocityPso_));
        return FAILED(hr) ? hr : (velocityPso_ ? S_OK : E_FAIL);
    }

    HRESULT drawOnce(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const float viewProjection[16], const level_rigid::Draw& draw,
        std::uint32_t cursor, std::vector<IssuedDraw>& issued,
        const float* deferredView, ModelCache* models,
        const level_model_surface::Binding* binding)
    {
        if (cursor >= kMaxDraws)
            return E_INVALIDARG;
        const std::size_t vbCount = draw.vb.size();
        const std::size_t ibCount = draw.ib.size();
        const std::uint32_t count = draw.count;
        const std::uint32_t first = draw.first;
        const std::uint32_t vertices = draw.vertices;
        if (count == 0 || count % 3 != 0)
            return E_INVALIDARG;
        if (vbCount == 0 || vbCount > kMaxVertices)
            return E_INVALIDARG;
        if (ibCount == 0 ||
            ibCount > static_cast<std::size_t>((std::numeric_limits<UINT>::max)()) / 2)
            return E_INVALIDARG;
        const std::uint64_t indexEnd =
            static_cast<std::uint64_t>(first) + count;
        if (indexEnd > ibCount)
            return E_INVALIDARG;
        if (vertices == 0 || vertices > vbCount)
            return E_INVALIDARG;
        ModelDrawBind modelBind{};
        if (binding != nullptr)
        {
            // Deferred model draws validate the binding (per-draw, no
            // rehash) and resolve resident handles before any upload.
            const HRESULT modelHr = resolveModelDraw(models, *binding,
                false, deferredView, vbCount, modelBind);
            if (FAILED(modelHr))
                return modelHr;
        }
        const std::uint64_t vbBytes =
            static_cast<std::uint64_t>(vbCount) * kVertexBytes;
        const std::uint64_t ibBytes =
            static_cast<std::uint64_t>(ibCount) * sizeof(std::uint16_t);
        if (vbBytes > (std::numeric_limits<UINT>::max)() ||
            ibBytes > (std::numeric_limits<UINT>::max)())
        {
            return E_INVALIDARG;
        }

        UploadSlice constantsUpload{};
        HRESULT hr;
        if (deferredView != nullptr)
        {
            // Deferred b0: legacy words byte-identical, plus the
            // lighting-view rotation columns (column k xyz; w lanes stay
            // zero padding). Row-vector world position/direction times
            // view dots against view columns, matching VSDeferred.
            // Translation is never uploaded: normals ignore it.
            level_rigid::DeferredConstants deferredConstants{};
            std::memcpy(deferredConstants.vp, viewProjection,
                sizeof deferredConstants.vp);
            std::memcpy(deferredConstants.world, draw.world,
                sizeof deferredConstants.world);
            std::memcpy(deferredConstants.previous, draw.previous,
                sizeof deferredConstants.previous);
            deferredConstants.id = kIdHighBit | cursor;
            if (binding->mode == level_model_surface::Mode::WorldLensDepth)
            {
                deferredConstants.pad[0] = binding->hideMarked ? 1u : 0u;
                std::memcpy(&deferredConstants.pad[1], &binding->lensHoleScale, sizeof(float));
            }
            deferredConstants.viewRotation[0][0] = deferredView[0];
            deferredConstants.viewRotation[0][1] = deferredView[4];
            deferredConstants.viewRotation[0][2] = deferredView[8];
            deferredConstants.viewRotation[1][0] = deferredView[1];
            deferredConstants.viewRotation[1][1] = deferredView[5];
            deferredConstants.viewRotation[1][2] = deferredView[9];
            deferredConstants.viewRotation[2][0] = deferredView[2];
            deferredConstants.viewRotation[2][1] = deferredView[6];
            deferredConstants.viewRotation[2][2] = deferredView[10];
            hr = arena->constants(&deferredConstants, sizeof deferredConstants,
                constantsUpload);
        }
        else
        {
            level_rigid::Constants constants{};
            std::memcpy(constants.vp, viewProjection, sizeof constants.vp);
            std::memcpy(constants.world, draw.world, sizeof constants.world);
            std::memcpy(constants.previous, draw.previous,
                sizeof constants.previous);
            constants.id = kIdHighBit | cursor;
            hr = arena->constants(&constants, sizeof constants,
                constantsUpload);
        }
        if (FAILED(hr))
            return hr;
        UploadSlice vertexUpload{};
        hr = arena->upload(vbBytes, 16, vertexUpload);
        if (FAILED(hr))
            return hr;
        std::memcpy(vertexUpload.cpu, draw.vb.data(),
            static_cast<std::size_t>(vbBytes));
        UploadSlice indexUpload{};
        hr = arena->upload(ibBytes, 16, indexUpload);
        if (FAILED(hr))
            return hr;
        std::memcpy(indexUpload.cpu, draw.ib.data(),
            static_cast<std::size_t>(ibBytes));

        if (binding != nullptr)
        {
            // Model path: b0, the 16 b2 DWORDs, the six SRV tables and
            // the slot-1 model vertex buffer alongside slot 0.
            applyModelDraw(list, kRigidModelRoot, modelBind,
                constantsUpload.gpu, 0);
        }
        else
        {
            list->SetGraphicsRootConstantBufferView(0, constantsUpload.gpu);
        }
        D3D12_VERTEX_BUFFER_VIEW vbView{};
        vbView.BufferLocation = vertexUpload.gpu;
        vbView.SizeInBytes = static_cast<UINT>(vbBytes);
        vbView.StrideInBytes = static_cast<UINT>(kVertexBytes);
        list->IASetVertexBuffers(0, 1, &vbView);
        D3D12_INDEX_BUFFER_VIEW ibView{};
        ibView.BufferLocation = indexUpload.gpu;
        ibView.SizeInBytes = static_cast<UINT>(ibBytes);
        ibView.Format = DXGI_FORMAT_R16_UINT;
        list->IASetIndexBuffer(&ibView);
        list->DrawIndexedInstanced(count, 1, first, 0, 0);

        IssuedDraw record{};
        record.object = draw.object;
        record.lifetime = draw.lifetime;
        record.model = draw.model;
        record.child = draw.child;
        record.bone = draw.bone;
        record.mesh = draw.mesh;
        record.first = first;
        record.count = count;
        record.vertices = vertices;
        record.history = draw.history ? true : false;
        std::memcpy(record.world, draw.world, sizeof record.world);
        std::memcpy(record.previous, draw.previous, sizeof record.previous);
        try
        {
            issued.push_back(record);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    // Legacy two-target pipeline: compiles level_rigid::source alone
    // (VSMain/PSMain, strictness + O3) through the fixed-signature
    // PipelineCache. Deferred records never reach here; they use
    // ensureModel() with their own root signature and PSO instead.
    HRESULT ensure(ID3D12Device* device)
    {
        if (cache_)
            return S_OK;
        if (mode_ != Mode::Legacy)
            return R5_UNEXPECTED;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_rigid::source,
            sizeof(level_rigid::source) - 1, "level_rigid_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_rigid::source,
            sizeof(level_rigid::source) - 1, "level_rigid_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps_, &errors);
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
        const std::vector<ShaderBinding> cbuffer = {
            { "LevelRigidConstants", D3D_SIT_CBUFFER, 0, 1, 0,
                static_cast<UINT>(sizeof(level_rigid::Constants)) },
        };
        hr = cache_->get(desc, cbuffer, cbuffer, &pso_);
        return FAILED(hr) ? hr : (pso_ ? S_OK : E_FAIL);
    }

    // 3dss.s element_0 keeps the destination via ZERO/ONE. World
    // geometry has no mapScopeHUD depth restore or HUD stencil consumer.
    // Preserve all G-buffer targets including the native draw ID.
    HRESULT selectWorldLensDepth(ID3D12Device* device, ID3D12GraphicsCommandList* list)
    {
        if (!lensDepthPso_)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            const auto input = rigidModelInputLayout();
            const auto compile = [](const char* entry, const char* profile, ID3DBlob** code) {
                Microsoft::WRL::ComPtr<ID3DBlob> errors;
                return r5_shader::compile(level_rigid::worldLensSource, sizeof(level_rigid::worldLensSource) - 1,
                    "level_rigid_world_lens", nullptr, nullptr, entry, profile,
                    D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, &errors);
            };
            Microsoft::WRL::ComPtr<ID3DBlob> vs, gs, ps;
            HRESULT hr = compile("VSWorldLens", "vs_5_0", &vs);
            if (SUCCEEDED(hr)) hr = compile("GSWorldLens", "gs_5_0", &gs);
            if (SUCCEEDED(hr)) hr = compile("PSWorldLens", "ps_5_0", &ps);
            if (FAILED(hr)) return hr;
            fillModelPipelineDesc(desc, modelRoot_.Get(), vs.Get(), ps.Get(), input.elements, input.count);
            desc.GS = {gs->GetBufferPointer(), gs->GetBufferSize()};
            for (auto& rt : desc.BlendState.RenderTarget)
                rt.RenderTargetWriteMask = 0;
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&lensDepthPso_));
            if (FAILED(hr) || !lensDepthPso_)
                return FAILED(hr) ? hr : E_FAIL;
        }
        list->SetPipelineState(lensDepthPso_.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        return S_OK;
    }

    // N7 M1 deferred-model pipeline: compiles the shared model variant
    // (Worker C sources, VSDeferred/PSDeferred, strictness + O3, CPU
    // reflection validated), builds the model root signature (now with
    // the trailing b3 PN constants and hull/domain access) and creates
    // the dedicated triangle PSO with the slot-1 model input elements,
    // plus its PATCH twin (same VS/PS, states and buffers, strict O3
    // HSModel/DSModel pair). Bypasses the PipelineCache, whose fixed
    // signature cannot represent b2/b3 or the texture/sampler tables;
    // the legacy cache is untouched.
    HRESULT ensureModel(ID3D12Device* device)
    {
        if (modelRoot_ && modelPso_ && modelPatchPso_ && modelHs_ && modelDs_)
            return S_OK;
        if (device == nullptr)
            return E_POINTER;
        if (mode_ != Mode::Deferred)
            return R5_UNEXPECTED;
        HRESULT hr = compileModelVariant(level_rigid::deferredSource,
            "level_rigid_deferred_model", "LevelRigidConstants",
            static_cast<UINT>(sizeof(level_rigid::DeferredConstants)),
            false, modelVs_, modelPs_);
        if (FAILED(hr))
            return hr;
        hr = compileModelPatchStages(level_rigid::deferredSource,
            "level_rigid_deferred_model", modelHs_, modelDs_);
        if (FAILED(hr))
            return hr;
        hr = createModelRootSignature(device, kRigidModelRoot, &modelRoot_);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        const ModelInputLayout modelInput = rigidModelInputLayout();
        fillModelPipelineDesc(desc, modelRoot_.Get(), modelVs_.Get(),
            modelPs_.Get(), modelInput.elements, modelInput.count);
        hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&modelPso_));
        if (FAILED(hr) || !modelPso_)
        {
            modelRoot_.Reset();
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC patchDesc = desc;
        fillModelPatchDesc(patchDesc, modelHs_.Get(), modelDs_.Get());
        hr = r5_shader::graphicsPipeline(device,
            &patchDesc, IID_PPV_ARGS(&modelPatchPso_));
        if (FAILED(hr) || !modelPatchPso_)
        {
            modelPso_.Reset();
            modelRoot_.Reset();
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }
        return S_OK;
    }

    // Same MRT/depth/rasterizer contract as the static diagnostic pass,
    // plus the NORMAL0 input: id R32_UINT, color RGBA8, D32_FLOAT depth
    // LESS-write, one viewport/scissor, solid fill, no culling. Deferred
    // mode appends the PackPosition RGBA16F plane as the third target;
    // everything else is identical.
    void fillPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        desc.pRootSignature = cache_->root();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 2;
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
        desc.RasterizerState.CullMode = r5::sceneCullMode();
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
        desc.RTVFormats[1] = liveColorFormat();
        if (mode_ == Mode::Deferred)
        {
            desc.NumRenderTargets = 3;
            desc.RTVFormats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        }
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((value >> shift) & 0xffu));
    }

    static void appendLe64(std::string& bytes, std::uint64_t value)
    {
        appendLe32(bytes, static_cast<std::uint32_t>(value & 0xffffffffull));
        appendLe32(bytes, static_cast<std::uint32_t>((value >> 32) & 0xffffffffull));
    }

    static void appendBits(std::string& bytes, float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        appendLe32(bytes, bits);
    }

    Mode mode_ = Mode::Unset;
    std::unique_ptr<PipelineCache> cache_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    // Rest-of-M1 velocity overlay state.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> velocityRoot_;
    Microsoft::WRL::ComPtr<ID3DBlob> velocityVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> velocityPs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> velocityPso_;
    ID3D12PipelineState* pso_ = nullptr;
    // N7 M1 deferred-model state: its own root signature and PSO (the
    // fixed-signature PipelineCache cannot represent b2 or the
    // texture/sampler tables). Released by reset(); call after GPU idle.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> modelRoot_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelPs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelHs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelDs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> modelPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> lensDepthPso_;
    // N7 M1 PN patch twin: same VS/PS, states and buffers as modelPso_,
    // PATCH topology with the HSModel/DSModel pair. Selected per draw on
    // isPN; released with the triangle PSO above. Both are owning
    // (CreateGraphicsPipelineState); the legacy PipelineCache PSO stays
    // a non-owning raw view.
    Microsoft::WRL::ComPtr<ID3D12PipelineState> modelPatchPso_;
};

} // namespace r5::native

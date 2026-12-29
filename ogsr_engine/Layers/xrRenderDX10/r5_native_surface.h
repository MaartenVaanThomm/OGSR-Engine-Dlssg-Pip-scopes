#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include "r5_native_cull.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

#include "../../Include/level_atmosphere.h"
#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_gloss.h"
#include "../../Include/level_hemi.h"
#include "../../Include/level_lighting.h"
#include "../../Include/level_pip_cutout.h"
#include "../../Include/level_static_aref.h"
#include "../../Include/level_surface.h"
#include "../../Include/level_surface_shader.h"
#include "../../Include/level_view.h"
#include "r5_native_arena.h"
#include "r5_native_pipeline.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class LevelSurface
{
public:
    // Deferred G-buffer mode (pinned per instance): a separate LevelSurface
    // instance prepares with deferred=true and keeps it for life. Changing
    // the mode on an initialized object fails until reset(); bind/sky keep
    // their exact signatures and branch on the pinned mode inside.
    HRESULT prepare(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        bool deferred = false)
    {
        if (device == nullptr || list == nullptr)
            return E_POINTER;
        if (initialized_ && deferred != deferred_)
            return R5_UNEXPECTED;
        const HRESULT hr = ensurePipelines(device, deferred);
        if (FAILED(hr))
            return hr;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        const HRESULT tableHr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(tableHr))
            return tableHr;
        if (srvHeap == nullptr || samplerHeap == nullptr ||
            srvHeap->GetDesc().Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
            samplerHeap->GetDesc().Type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
            !(srvHeap->GetDesc().Flags &
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ||
            !(samplerHeap->GetDesc().Flags &
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
        {
            return R5_UNEXPECTED;
        }

        ID3D12DescriptorHeap* heaps[] = { srvHeap, samplerHeap };
        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        return S_OK;
    }

    HRESULT bind(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view,
        const level_view::Draw& draw, const level_view::TreeBatch* tree,
        D3D12_GPU_DESCRIPTOR_HANDLE pipWindTable = {})
    {
        if (list == nullptr || arena == nullptr)
            return E_POINTER;
        const level_surface::Binding* binding = nullptr;
        std::uint32_t uvOffset = 0;
        if (!level_surface::resolve(draw, binding, uvOffset) ||
            binding == nullptr ||
            ((tree == nullptr && uvOffset != 24u && uvOffset != 28u) ||
                (tree != nullptr && uvOffset != 24u)) ||
            !std::isfinite(binding->scale) || binding->scale <= 0.0f ||
            !std::isfinite(binding->alphaRef))
        {
            return E_INVALIDARG;
        }
        const std::uint32_t bindingKind =
            static_cast<std::uint32_t>(binding->kind);
        if (bindingKind >
            static_cast<std::uint32_t>(level_surface::Kind::Cutout))
        {
            return E_INVALIDARG;
        }
        bool staticCutout = false;
        if (view.staticAref)
        {
            const auto& materials = level_texture::instance().materials;
            if (draw.material >= materials.size() ||
                !level_static_aref::select(view, draw, deferred_, tree != nullptr,
                    materials[draw.material].family, binding->kind, staticCutout))
                return E_INVALIDARG;
        }
        if (view.lit && !level_atmosphere::validate(view.atmosphere))
            return E_INVALIDARG;
        // Deferred geometry always needs the lighting view matrix for the
        // 256-byte b0 (byte 176): lit plus an active stream. The full
        // level_lighting scan already ran once per view in
        // recordDeferredView, so bind keeps only the cheap lit/active
        // flags here instead of rescanning every light per draw.
        if (deferred_ && (!view.lit || !view.lighting.active))
        {
            return E_INVALIDARG;
        }
        // Sourced gloss: one level_gloss::Binding per draw on a deferred
        // view, none anywhere else (the unarmed legacy path stays empty).
        if (deferred_)
        {
            if (view.staticGloss.size() != view.draws.size())
                return E_INVALIDARG;
        }
        else if (!view.staticGloss.empty())
        {
            return E_INVALIDARG;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE sampler{};
        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        HRESULT hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr) || srvHeap == nullptr || samplerHeap == nullptr)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        sampler = samplerHeap->GetGPUDescriptorHandleForHeapStart();
        if (sampler.ptr == 0)
            return R5_UNEXPECTED;

        D3D12_GPU_DESCRIPTOR_HANDLE textures[6]{};
        for (std::size_t i = 0; i < 6; ++i)
        {
            ID3D12Resource* resource = nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            hr = textureLookup(binding->images[i], &resource,
                &descriptor, &cpu, &textures[i]);
            if (FAILED(hr))
                return hr;
            if (resource == nullptr || cpu.ptr == 0 || textures[i].ptr == 0 ||
                descriptor.Format == DXGI_FORMAT_UNKNOWN ||
                descriptor.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
            {
                return R5_UNEXPECTED;
            }
            const D3D12_RESOURCE_DESC resourceDesc = resource->GetDesc();
            if (resourceDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                resourceDesc.DepthOrArraySize != 1 ||
                resourceDesc.MipLevels == 0 ||
                resourceDesc.Format != descriptor.Format)
            {
                return R5_UNEXPECTED;
            }
        }

        D3D12_GPU_DESCRIPTOR_HANDLE hemiTable{};
        level_hemi::Binding hemi{};
        if (deferred_)
        {
            // Sourced hemisphere: level_hemi::resolve selects Vertex (0),
            // Lightmap (1), Terrain (2) or Tree (3) per draw; fail closed.
            // The hemi image id indexes the existing textureLookup even
            // when the selected source does not sample it.
            if (!level_hemi::resolve(draw, hemi))
                return E_INVALIDARG;
            if (static_cast<std::uint32_t>(hemi.source) >
                static_cast<std::uint32_t>(level_hemi::Source::Tree))
            {
                return E_INVALIDARG;
            }
            ID3D12Resource* hemiResource = nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC hemiDesc{};
            D3D12_CPU_DESCRIPTOR_HANDLE hemiCpu{};
            hr = textureLookup(hemi.image, &hemiResource,
                &hemiDesc, &hemiCpu, &hemiTable);
            if (FAILED(hr))
                return hr;
            if (hemiResource == nullptr || hemiCpu.ptr == 0 ||
                hemiTable.ptr == 0 ||
                hemiDesc.Format == DXGI_FORMAT_UNKNOWN ||
                hemiDesc.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
            {
                return R5_UNEXPECTED;
            }
            const D3D12_RESOURCE_DESC hemiResourceDesc =
                hemiResource->GetDesc();
            if (hemiResourceDesc.Dimension !=
                    D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                hemiResourceDesc.DepthOrArraySize != 1 ||
                hemiResourceDesc.MipLevels == 0 ||
                hemiResourceDesc.Format != hemiDesc.Format)
            {
                return R5_UNEXPECTED;
            }
        }

        // Sourced gloss textures (deferred only): one O(1) detail
        // validate per draw against the resolved image count (gloss stages
        // plus the foliageNormal surface contract plus the static-detail
        // image and scale contract), then a direct catalog lookup per
        // consumed slot only. Consumed slots are exactly the images the
        // validated binding names (unused slots stay the
        // level_gloss::unused sentinel), plus t7 on Foliage which carries
        // the genuine foliageNormal image (t7 is otherwise unused in that
        // mode), plus t9 on DetailBump and Flat-detail which carries the
        // detailImage (stages 3 and 1) and t10 on DetailBump which carries
        // the detailCorrection (stage 5); every other unused t7..t10 table
        // binds the valid base texture so no slot is ever left null. No
        // catalog scan and no per-draw linear search anywhere on this path.
        D3D12_GPU_DESCRIPTOR_HANDLE glossTables[4]{};
        D3D12_GPU_DESCRIPTOR_HANDLE heightTable{};
        // t13 perlin, t14 normal, t15 rain splashes, t16 terrain puddle mask.
        D3D12_GPU_DESCRIPTOR_HANDLE puddleTables[4]{textures[0], textures[0], textures[0], textures[0]};
        float puddleConstants[4]{};
        const std::uint32_t puddleMask = deferred_ && draw.ordinal < view.staticGloss.size() ?
            view.staticGloss[draw.ordinal].puddleMask : ~0u;
        // Only a terrain binding carries a mask; no other draw reads the four.
        if (deferred_ && puddleMask != ~0u && view.terrainPuddles.perlin != ~0u &&
            view.terrainPuddles.normal != ~0u && view.terrainPuddles.splash != ~0u)
        {
            const std::uint32_t ids[4]{view.terrainPuddles.perlin, view.terrainPuddles.normal,
                view.terrainPuddles.splash, puddleMask};
            for (UINT i = 0; i < 4; ++i)
            {
                ID3D12Resource* resource = nullptr;
                D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
                D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
                hr = textureLookup(ids[i], &resource, &descriptor, &cpu, &puddleTables[i]);
                if (FAILED(hr))
                    return hr;
                if (resource == nullptr || puddleTables[i].ptr == 0 ||
                    descriptor.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
                    return R5_UNEXPECTED;
            }
            puddleConstants[0] = view.terrainPuddles.rain;
            puddleConstants[1] = view.terrainPuddles.time;
            puddleConstants[2] = 1.0f;
        }
        std::uint32_t glossModeWord = 0u;
        float glossScale = 1.0f;
        float floraGloss = 0.0f;
        if (deferred_)
        {
            if (draw.ordinal >= view.staticGloss.size())
                return E_INVALIDARG;
            const level_gloss::Binding& gloss =
                view.staticGloss[draw.ordinal];
            const std::size_t glossImageCount =
                level_texture::instance().names.size();
            // The HQ terrain pass must never shade the base as its own blend mask.
            // A valid gloss table alone does not prove a surface binding (GPT-6.3 Astra).
            if (gloss.mode == level_gloss::Mode::Terrain &&
                (binding->kind != level_surface::Kind::Terrain ||
                 binding->images[1] == binding->images[0] || binding->scale != gloss.scale))
                return E_INVALIDARG;
            if (!level_gloss::validateDetail(gloss, glossImageCount))
                return E_INVALIDARG;
            // Static parallax (N7 M1 static parallax v1): validateParallax
            // covers the detail contract above plus the parallax class,
            // height image and Classic/Steep words; fail closed per draw.
            if (!level_gloss::validateParallax(gloss, glossImageCount))
                return E_INVALIDARG;
            glossModeWord = static_cast<std::uint32_t>(gloss.mode);
            // N7 M1 static detail v1: Flat carries the real stage-1
            // m_detail_scale in flatDetailScale (0 when plain); every
            // other mode keeps the existing stage-0 scale.
            glossScale = gloss.mode == level_gloss::Mode::Flat
                ? gloss.flatDetailScale
                : gloss.scale;
            for (std::size_t i = 0; i < 4; ++i)
            {
                std::uint32_t glossImage = gloss.images[i];
                // Foliage surface normal: t7 samples the validated
                // foliageNormal image with the same lookup discipline as
                // every gloss stage; t8..t10 stay the base texture.
                if (i == 0 && gloss.mode == level_gloss::Mode::Foliage)
                    glossImage = gloss.foliageNormal;
                // Static detail images: t9 samples the validated
                // detailImage on DetailBump and on Flat-detail only, t10
                // the validated detailCorrection on DetailBump only;
                // terrain keeps images[0..3] on t7..t10 here.
                if (i == 2 && (gloss.mode == level_gloss::Mode::DetailBump ||
                    (gloss.mode == level_gloss::Mode::Flat &&
                        gloss.detailImage != level_gloss::unused)))
                    glossImage = gloss.detailImage;
                else if (i == 3 &&
                    gloss.mode == level_gloss::Mode::DetailBump)
                    glossImage = gloss.detailCorrection;
                if (glossImage == level_gloss::unused)
                {
                    glossTables[i] = textures[0];
                    continue;
                }
                ID3D12Resource* glossResource = nullptr;
                D3D12_SHADER_RESOURCE_VIEW_DESC glossDesc{};
                D3D12_CPU_DESCRIPTOR_HANDLE glossCpu{};
                hr = textureLookup(glossImage, &glossResource,
                    &glossDesc, &glossCpu, &glossTables[i]);
                if (FAILED(hr))
                    return hr;
                if (glossResource == nullptr || glossCpu.ptr == 0 ||
                    glossTables[i].ptr == 0 ||
                    glossDesc.Format == DXGI_FORMAT_UNKNOWN ||
                    glossDesc.ViewDimension !=
                        D3D12_SRV_DIMENSION_TEXTURE2D)
                {
                    return R5_UNEXPECTED;
                }
                const D3D12_RESOURCE_DESC glossResourceDesc =
                    glossResource->GetDesc();
                if (glossResourceDesc.Dimension !=
                        D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                    glossResourceDesc.DepthOrArraySize != 1 ||
                    glossResourceDesc.MipLevels == 0 ||
                    glossResourceDesc.Format != glossDesc.Format)
                {
                    return R5_UNEXPECTED;
                }
            }
            // Foliage flora gloss is the CPU lerp of the binding dry/wet
            // (the real ps_ssfx_florafixes_1 z/w) with the actual view
            // wetness: no clamping, no gamma. Other modes carry 0, their
            // dry/wet already validated exactly zero.
            if (gloss.mode == level_gloss::Mode::Foliage)
            {
                if (!std::isfinite(view.lighting.wetness))
                    return E_INVALIDARG;
                floraGloss = gloss.dry +
                    (gloss.wet - gloss.dry) * view.lighting.wetness;
            }
            // Static parallax height texture (N7 M1 static parallax v1):
            // the validated heightImage on Classic/Steep, the valid base
            // texture when the draw needs no height (None always validates
            // heightImage as the unused sentinel).
            if (gloss.parallax == level_gloss::Parallax::None)
            {
                heightTable = textures[0];
            }
            else
            {
                ID3D12Resource* heightResource = nullptr;
                D3D12_SHADER_RESOURCE_VIEW_DESC heightDesc{};
                D3D12_CPU_DESCRIPTOR_HANDLE heightCpu{};
                hr = textureLookup(gloss.heightImage, &heightResource,
                    &heightDesc, &heightCpu, &heightTable);
                if (FAILED(hr))
                    return hr;
                if (heightResource == nullptr || heightCpu.ptr == 0 ||
                    heightTable.ptr == 0 ||
                    heightDesc.Format == DXGI_FORMAT_UNKNOWN ||
                    heightDesc.ViewDimension !=
                        D3D12_SRV_DIMENSION_TEXTURE2D)
                {
                    return R5_UNEXPECTED;
                }
                const D3D12_RESOURCE_DESC heightResourceDesc =
                    heightResource->GetDesc();
                if (heightResourceDesc.Dimension !=
                        D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                    heightResourceDesc.DepthOrArraySize != 1 ||
                    heightResourceDesc.MipLevels == 0 ||
                    heightResourceDesc.Format != heightDesc.Format)
                {
                    return R5_UNEXPECTED;
                }
            }
        }

        float alphaRef = binding->alphaRef;
        UploadSlice upload{};
        if (deferred_)
        {
            // Sourced material for PackPosition: one float per static/tree
            // draw at View.staticMaterial[draw.ordinal], fail closed on an
            // ordinal the view does not name or a value outside the
            // enqueue-validated finite [0, 4/3] range. No allocation.
            if (draw.ordinal >= view.staticMaterial.size())
                return E_INVALIDARG;
            const float materialValue = view.staticMaterial[draw.ordinal];
            if (!std::isfinite(materialValue) || materialValue < 0.0f ||
                materialValue > 4.0f / 3.0f)
            {
                return E_INVALIDARG;
            }
            level_surface::DeferredConstants constants{};
            std::memcpy(constants.viewProjection, view.viewProjection,
                sizeof constants.viewProjection);
            constants.visual = draw.visual;
            constants.material = draw.material;
            constants.materialValue = materialValue;
            constants.hemiSource =
                static_cast<std::uint32_t>(hemi.source);
            constants.kind = staticCutout ?
                static_cast<std::uint32_t>(level_surface::Kind::Cutout) : bindingKind;
            constants.scale = binding->scale;
            const auto selectedAlphaRef = level_pip_cutout::selectAlphaRef(view, draw, tree, *binding);
            if (!selectedAlphaRef)
            {
                char trace[192]{};
                std::snprintf(trace, sizeof trace,
                    "%s invalid live threshold frame=%u play=%u visual=%u material=%u alphaRef=%.9g\n",
                    view.pip ? "R5PIPCUTOUT" : "R5MAINCUTOUT", view.frame, view.play,
                    draw.visual, draw.material, *level_view::treeAlphaRef(view));
                OutputDebugStringA(trace);
                return E_INVALIDARG;
            }
            alphaRef = staticCutout ? view.staticAref->threshold : *selectedAlphaRef;
            constants.alphaRef = alphaRef;
            constants.lit = 1;
            constants.atmosphere = view.atmosphere;
            constants.atmosphere.padSun = staticCutout ? 1.0f : 0.0f; // staticArefFinalUv
            std::memcpy(constants.view, view.lighting.view,
                sizeof constants.view);
            constants.glossMode = glossModeWord;
            constants.glossScale = glossScale;
            constants.floraGloss = floraGloss;
            // Static parallax words into the geometry-only atmosphere
            // mirror (documented byte layout in level_surface_shader.h):
            // sky.rgb + fogNear carry pom xyzw, fog.r the Classic
            // parallaxHeight (else 0) and fog.g the parallax mode as
            // float. Sky binds the real atmosphere; this path never does.
            {
                const level_gloss::Binding& gloss =
                    view.staticGloss[draw.ordinal];
                constants.atmosphere.sky[0] = gloss.pom[0];
                constants.atmosphere.sky[1] = gloss.pom[1];
                constants.atmosphere.sky[2] = gloss.pom[2];
                constants.atmosphere.fogNear = gloss.pom[3];
                constants.atmosphere.fog[0] = gloss.parallaxHeight;
                constants.atmosphere.fog[1] =
                    static_cast<float>(static_cast<std::uint32_t>(
                        gloss.parallax));
            }
            // Depth offset words (level_surface_shader.h cbuffer): terrain
            // draws take sky+fogNear for the terrain POM, direction+pad for its
            // height offsets, padAmbient for the switch. Parallax draws keep theirs.
            // 0 off; 1 old terrain path; 2 terrain_high; 3 terrain_high without the UV shift.
            constants.atmosphere.padAmbient = !view.virtualHeight.on ? 0.0f
                : !view.virtualHeight.terrainParallax ? 1.0f
                : view.virtualHeight.shiftUv ? 2.0f : 3.0f;
            if (view.virtualHeight.on && view.virtualHeight.terrainParallax &&
                glossModeWord == static_cast<std::uint32_t>(level_gloss::Mode::Terrain))
            {
                const level_view::VirtualHeight& vh = view.virtualHeight;
                for (float word : vh.terrainPom)
                    if (!std::isfinite(word))
                        return E_INVALIDARG;
                for (float word : vh.terrainOffset)
                    if (!std::isfinite(word))
                        return E_INVALIDARG;
                std::memcpy(constants.atmosphere.sky, vh.terrainPom, sizeof constants.atmosphere.sky);
                constants.atmosphere.fogNear = vh.terrainPom[3];
                std::memcpy(constants.atmosphere.direction, vh.terrainOffset, 3 * sizeof(float));
                constants.atmosphere.padDirection = vh.terrainOffset[3];
            }
            // Byte-252 wetness: the raw view wetness for the Foliage
            // normal strength. The active lighting stream is already
            // validated finite, fail closed again here.
            if (!std::isfinite(view.lighting.wetness))
                return E_INVALIDARG;
            constants.wetness = view.lighting.wetness;
            hr = arena->constants(&constants, sizeof constants, upload);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            level_surface::Constants constants{};
            std::memcpy(constants.viewProjection, view.viewProjection,
                sizeof constants.viewProjection);
            constants.visual = draw.visual;
            constants.material = draw.material;
            constants.kind = bindingKind;
            constants.scale = binding->scale;
            constants.alphaRef = binding->alphaRef;
            if (view.lit)
            {
                constants.lit = 1;
                constants.atmosphere = view.atmosphere;
            }
            hr = arena->constants(&constants, sizeof constants, upload);
            if (FAILED(hr))
                return hr;
        }

        ID3D12PipelineState* pso = tree != nullptr ? psos_[2].Get() :
            (uvOffset == 24u ? psos_[0].Get() : psos_[1].Get());
        ID3D12RootSignature* root = root_.Get();
        const auto windVariant = level_view::treeWindEnabled(view) && tree != nullptr ?
            tree->wind.variant : level_pip_wind::Variant::Still;
        const bool movingTree = level_pip_wind::moving(windVariant);
        const bool branch = windVariant == level_pip_wind::Variant::Branch;
        if (movingTree)
        {
            pso = pipWindPsos_[branch ? 1 : 0].Get();
            root = pipWindRoot_.Get();
            if (branch && pipWindTable.ptr == 0)
                return R5_UNEXPECTED;
        }
        if (pso == nullptr || root == nullptr)
            return R5_UNEXPECTED;
        if (level_view::treeWindEnabled(view))
            list->SetGraphicsRootSignature(root);
        list->SetPipelineState(pso);
        list->SetGraphicsRootConstantBufferView(0, upload.gpu);
        for (UINT i = 0; i < 6; ++i)
            list->SetGraphicsRootDescriptorTable(1 + i, textures[i]);
        list->SetGraphicsRootDescriptorTable(7, sampler);
        if (deferred_)
        {
            if (hemiTable.ptr == 0)
                return R5_UNEXPECTED;
            list->SetGraphicsRootDescriptorTable(8, hemiTable);
            for (UINT i = 0; i < 4; ++i)
            {
                if (glossTables[i].ptr == 0)
                    return R5_UNEXPECTED;
                list->SetGraphicsRootDescriptorTable(9 + i, glossTables[i]);
            }
            if (heightTable.ptr == 0)
                return R5_UNEXPECTED;
            list->SetGraphicsRootDescriptorTable(13, heightTable);
            const UINT puddleRoot = movingTree ? 16u : 14u;
            list->SetGraphicsRoot32BitConstants(puddleRoot, 4, puddleConstants, 0);
            list->SetGraphicsRootDescriptorTable(puddleRoot + 1, puddleTables[0]);
            list->SetGraphicsRootDescriptorTable(puddleRoot + 2, puddleTables[1]);
            list->SetGraphicsRootDescriptorTable(puddleRoot + 3, puddleTables[2]);
            list->SetGraphicsRootDescriptorTable(puddleRoot + 4, puddleTables[3]);
            if (movingTree)
            {
                const auto& wind = view.shadows.wind;
                const level_shadow_tree::WindConstants constants{
                    {wind.direction, wind.velocity, 0.0f, 0.0f},
                    {wind.anim[0], wind.anim[1], wind.anim[2], 0.0f},
                    {wind.setup[0], wind.setup[1], wind.setup[2], wind.setup[3]},
                };
                list->SetGraphicsRoot32BitConstants(14, 12, &constants, 0);
                // The trunk VS only uses b1. Keep the shared root's table
                // populated with a valid SRV without looking up wind for it.
                list->SetGraphicsRootDescriptorTable(15, branch ? pipWindTable : textures[0]);
            }
            if (view.pip && alphaRef != binding->alphaRef && !view.directory.empty() &&
                lastPipCutoutTraceFrame_ != view.frame)
            {
                lastPipCutoutTraceFrame_ = view.frame;
                char trace[192]{};
                std::snprintf(trace, sizeof trace,
                    "R5PIPCUTOUT frame=%u play=%u visual=%u material=%u alphaRef=%.9g->%.9g\n",
                    view.frame, view.play, draw.visual, draw.material,
                    binding->alphaRef, alphaRef);
                OutputDebugStringA(trace);
            }
        }
        return S_OK;
    }

    HRESULT sky(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view)
    {
        if (list == nullptr || arena == nullptr)
            return E_POINTER;
        if (!view.lit || !level_atmosphere::validate(view.atmosphere))
            return E_INVALIDARG;
        // Deferred sky keeps the same 240-byte b0 as geometry, so it needs
        // the same active validated lighting view even though the sky math
        // itself only reads the live atmosphere.
        if (deferred_ && (!view.lighting.active ||
            !level_lighting::validate(view.lighting)))
        {
            return E_INVALIDARG;
        }
        if (!psos_[3] || !root_)
            return R5_UNEXPECTED;

        UploadSlice upload{};
        HRESULT hr = S_OK;
        if (deferred_)
        {
            level_surface::DeferredConstants constants{};
            std::memcpy(constants.viewProjection, view.viewProjection,
                sizeof constants.viewProjection);
            constants.lit = 1;
            constants.atmosphere = view.atmosphere;
            std::memcpy(constants.view, view.lighting.view,
                sizeof constants.view);
            hr = arena->constants(&constants, sizeof constants, upload);
        }
        else
        {
            level_surface::Constants constants{};
            std::memcpy(constants.viewProjection, view.viewProjection,
                sizeof constants.viewProjection);
            constants.lit = 1;
            constants.atmosphere = view.atmosphere;
            hr = arena->constants(
                &constants, sizeof constants, upload);
        }
        if (FAILED(hr))
            return hr;

        list->SetPipelineState(psos_[3].Get());
        list->SetGraphicsRootConstantBufferView(0, upload.gpu);
        return S_OK;
    }

    HRESULT prepareTreeWind(ID3D12Device* device, const level_view::View& view,
        D3D12_GPU_DESCRIPTOR_HANDLE& windTable)
    {
        windTable = {};
        if (!level_view::treeWindEnabled(view))
            return S_OK;
        if (!view.deferred || !view.foliage || !initialized_ || !deferred_)
            return R5_UNEXPECTED;

        const auto imageCount = static_cast<std::uint32_t>(level_texture::instance().names.size());
        const bool currentWind = view.shadows.active &&
            level_shadow::validWind(view.shadows.wind, imageCount);
        bool moving = false;
        bool branch = false;
        for (const auto& tree : view.trees)
        {
            const auto& binding = tree.wind;
            if (const char* error = level_pip_wind::bindingError(binding, currentWind,
                    view.shadows.wind.image))
            {
                OutputDebugStringA(error);
                return E_INVALIDARG;
            }
            moving |= level_pip_wind::moving(binding.variant);
            branch |= binding.variant == level_pip_wind::Variant::Branch;
        }
        if (!moving)
            return S_OK;

        if (branch)
        {
            ID3D12Resource* resource = nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            const HRESULT hr = textureLookup(view.shadows.wind.image, &resource,
                &descriptor, &cpu, &windTable);
            if (FAILED(hr) || resource == nullptr || cpu.ptr == 0 || windTable.ptr == 0 ||
                descriptor.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D ||
                descriptor.Format == DXGI_FORMAT_UNKNOWN)
            {
                OutputDebugStringA(view.pip ? "R5PIPWIND invalid s_waves SRV\n" :
                    "R5MAINWIND invalid s_waves SRV\n");
                return FAILED(hr) ? hr : R5_UNEXPECTED;
            }
        }
        const HRESULT hr = ensurePipWindPipelines(device);
        if (FAILED(hr))
            OutputDebugStringA(view.pip ? "R5PIPWIND pipeline setup failed\n" :
                "R5MAINWIND pipeline setup failed\n");
        return hr;
    }

    void reset() noexcept
    {
        psos_[0].Reset();
        psos_[1].Reset();
        psos_[2].Reset();
        psos_[3].Reset();
        root_.Reset();
        pipWindPsos_[0].Reset();
        pipWindPsos_[1].Reset();
        pipWindRoot_.Reset();
        vs_.Reset();
        vsUv28_.Reset();
        vsTree_.Reset();
        vsSky_.Reset();
        ps_.Reset();
        psSky_.Reset();
        deferred_ = false;
        initialized_ = false;
        lastPipCutoutTraceFrame_ = UINT64_MAX;
    }

private:
    static HRESULT compileEntry(const char* text, SIZE_T bytes,
        const char* entry, const char* target,
        const D3D_SHADER_MACRO* defines,
        Microsoft::WRL::ComPtr<ID3DBlob>& out, bool pipWind = false)
    {
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(text, bytes,
            "level_surface_shader.h", defines, nullptr, entry, target,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
        {
            if (pipWind && errors)
                OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
            return FAILED(hr) ? hr : E_FAIL;
        }
        return S_OK;
    }

    HRESULT ensurePipWindPipelines(ID3D12Device* device)
    {
        if (pipWindRoot_)
            return S_OK;

        using namespace level_surface::pip_wind_shader;
        std::string text(level_gbuffer::source);
        text.append(constants);
        text.append(resources);
        text.append(math);
        text.append(level_surface::source);

        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        HRESULT hr = createRootSignature(device, true, true, root);
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12PipelineState> psos[2];
        const char* variants[] = { "LEVEL_SURFACE_PIP_WIND_TRUNK", "LEVEL_SURFACE_PIP_WIND_BRANCH" };
        for (std::size_t i = 0; i < 2; ++i)
        {
            const D3D_SHADER_MACRO defines[] = {
                { "LEVEL_SURFACE_DEFERRED", "1" },
                { variants[i], "1" },
                { nullptr, nullptr },
            };
            Microsoft::WRL::ComPtr<ID3DBlob> vs;
            hr = compileEntry(text.data(), text.size(), "VSTree", "vs_5_0", defines, vs, true);
            if (FAILED(hr))
                return hr;
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            fillPipelineDesc(desc, root.Get(), vs.Get(), ps_.Get(), 24u, true, false, true);
            hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&psos[i]));
            if (FAILED(hr) || !psos[i])
                return FAILED(hr) ? hr : E_FAIL;
        }
        pipWindPsos_[0] = std::move(psos[0]);
        pipWindPsos_[1] = std::move(psos[1]);
        pipWindRoot_ = std::move(root);
        return S_OK;
    }

    // Verified idle only: the next prepare() rebuilds them with the current
    // level sampler; uploaded textures stay.
public:
    void dropPipelines() noexcept
    {
        root_.Reset();
        for (auto& pso : psos_)
            pso.Reset();
        pipWindRoot_.Reset();
        for (auto& pso : pipWindPsos_)
            pso.Reset();
        initialized_ = false;
    }

private:
    HRESULT ensurePipelines(ID3D12Device* device, bool deferred)
    {
        if (initialized_)
            return S_OK;

        // Deferred compiles prepend the shared level_gbuffer packing math
        // and select the new variants with LEVEL_SURFACE_DEFERRED; the
        // forward compile is the untouched N6 source.
        std::string deferredText;
        const char* text = level_surface::source;
        SIZE_T bytes = sizeof(level_surface::source) - 1;
        const D3D_SHADER_MACRO* defines = nullptr;
        const D3D_SHADER_MACRO deferredDefines[] = {
            { "LEVEL_SURFACE_DEFERRED", "1" },
            { nullptr, nullptr },
        };
        const D3D_SHADER_MACRO deferredUv28Defines[] = {
            { "LEVEL_SURFACE_DEFERRED", "1" },
            { "LEVEL_SURFACE_UV28", "1" },
            { nullptr, nullptr },
        };
        if (deferred)
        {
            deferredText.reserve(sizeof(level_gbuffer::source) +
                sizeof(level_surface::source));
            deferredText.append(level_gbuffer::source,
                sizeof(level_gbuffer::source) - 1);
            deferredText.push_back('\n');
            deferredText.append(level_surface::source,
                sizeof(level_surface::source) - 1);
            text = deferredText.data();
            bytes = deferredText.size();
            defines = deferredDefines;
        }
        Microsoft::WRL::ComPtr<ID3DBlob> vs;
        Microsoft::WRL::ComPtr<ID3DBlob> vsUv28;
        Microsoft::WRL::ComPtr<ID3DBlob> vsTree;
        Microsoft::WRL::ComPtr<ID3DBlob> vsSky;
        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        Microsoft::WRL::ComPtr<ID3DBlob> psSky;
        HRESULT hr = compileEntry(text, bytes, "VSMain", "vs_5_0",
            defines, vs);
        if (FAILED(hr))
            return hr;
        if (deferred)
        {
            // Separate UV28 vertex compile: same VSMain entry without the
            // TEXCOORD1 hemi fetch at byte 28, so the 28-offset layout
            // binds a legal zero UV with no out-of-bounds read and no
            // extra memory fetch.
            hr = compileEntry(text, bytes, "VSMain", "vs_5_0",
                deferredUv28Defines, vsUv28);
            if (FAILED(hr))
                return hr;
        }
        hr = compileEntry(text, bytes, "VSTree", "vs_5_0", defines, vsTree);
        if (FAILED(hr))
            return hr;
        hr = compileEntry(text, bytes, "VSSky", "vs_5_0", defines, vsSky);
        if (FAILED(hr))
            return hr;
        hr = compileEntry(text, bytes, "PSMain", "ps_5_0", defines, ps);
        if (FAILED(hr))
            return hr;
        hr = compileEntry(text, bytes, "PSSky", "ps_5_0", defines, psSky);
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = createRootSignature(device, deferred, false, root);
        if (FAILED(hr))
            return hr;

        Microsoft::WRL::ComPtr<ID3D12PipelineState> psos[4];
        for (std::size_t i = 0; i < 4; ++i)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            const bool sky = i == 3;
            ID3DBlob* vsBlob = sky ? vsSky.Get() : vs.Get();
            if (!sky && i == 1 && deferred)
                vsBlob = vsUv28.Get();
            else if (!sky && i == 2)
                vsBlob = vsTree.Get();
            fillPipelineDesc(desc, root.Get(), vsBlob,
                sky ? psSky.Get() : ps.Get(), i == 0 ? 24u : 28u,
                i == 2, sky, deferred);
            hr = r5_shader::graphicsPipeline(device,
                &desc, IID_PPV_ARGS(&psos[i]));
            if (FAILED(hr) || !psos[i])
                return FAILED(hr) ? hr : E_FAIL;
        }

        vs_ = std::move(vs);
        vsUv28_ = std::move(vsUv28);
        vsTree_ = std::move(vsTree);
        vsSky_ = std::move(vsSky);
        ps_ = std::move(ps);
        psSky_ = std::move(psSky);
        root_ = std::move(root);
        psos_[0] = std::move(psos[0]);
        psos_[1] = std::move(psos[1]);
        psos_[2] = std::move(psos[2]);
        psos_[3] = std::move(psos[3]);
        deferred_ = deferred;
        initialized_ = true;
        return S_OK;
    }

    static HRESULT createRootSignature(ID3D12Device* device, bool deferred, bool pipWind,
        Microsoft::WRL::ComPtr<ID3D12RootSignature>& root)
    {
        D3D12_DESCRIPTOR_RANGE srvRanges[17]{};
        D3D12_ROOT_PARAMETER params[21]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        for (UINT i = 0; i < 6; ++i)
        {
            srvRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRanges[i].NumDescriptors = 1;
            srvRanges[i].BaseShaderRegister = i;
            srvRanges[i].RegisterSpace = 0;
            srvRanges[i].OffsetInDescriptorsFromTableStart = 0;
            params[1 + i].ParameterType =
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1 + i].DescriptorTable.NumDescriptorRanges = 1;
            params[1 + i].DescriptorTable.pDescriptorRanges = &srvRanges[i];
            params[1 + i].ShaderVisibility =
                D3D12_SHADER_VISIBILITY_PIXEL;
        }
        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;
        params[7].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[7].DescriptorTable.NumDescriptorRanges = 1;
        params[7].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        if (deferred)
        {
            // Deferred-only t6 hemi SRV table at preserved slot 8; slots
            // 0-7 keep their existing b0/t0-t5/s0 meanings and the
            // forward signature stays 8 parameters.
            srvRanges[6].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRanges[6].NumDescriptors = 1;
            srvRanges[6].BaseShaderRegister = 6;
            srvRanges[6].RegisterSpace = 0;
            srvRanges[6].OffsetInDescriptorsFromTableStart = 0;
            params[8].ParameterType =
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[8].DescriptorTable.NumDescriptorRanges = 1;
            params[8].DescriptorTable.pDescriptorRanges = &srvRanges[6];
            params[8].ShaderVisibility =
                D3D12_SHADER_VISIBILITY_PIXEL;
            // Deferred-only t7..t10 gloss SRV tables at slots 9..12, one
            // per glossTexture register, all sampled with the existing s0.
            for (UINT i = 0; i < 4; ++i)
            {
                srvRanges[7 + i].RangeType =
                    D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
                srvRanges[7 + i].NumDescriptors = 1;
                srvRanges[7 + i].BaseShaderRegister = 7 + i;
                srvRanges[7 + i].RegisterSpace = 0;
                srvRanges[7 + i].OffsetInDescriptorsFromTableStart = 0;
                params[9 + i].ParameterType =
                    D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                params[9 + i].DescriptorTable.NumDescriptorRanges = 1;
                params[9 + i].DescriptorTable.pDescriptorRanges =
                    &srvRanges[7 + i];
                params[9 + i].ShaderVisibility =
                    D3D12_SHADER_VISIBILITY_PIXEL;
            }
            // Deferred-only t11 height SRV table at slot 13: the resolved
            // heightImage on Classic/Steep, the valid base texture when the
            // draw needs no height, sampled with the existing s0.
            srvRanges[11].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRanges[11].NumDescriptors = 1;
            srvRanges[11].BaseShaderRegister = 11;
            srvRanges[11].RegisterSpace = 0;
            srvRanges[11].OffsetInDescriptorsFromTableStart = 0;
            params[13].ParameterType =
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[13].DescriptorTable.NumDescriptorRanges = 1;
            params[13].DescriptorTable.pDescriptorRanges = &srvRanges[11];
            params[13].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        // Deferred-only s1 static sampler: min/mag linear, clamp, mip 0.
        D3D12_STATIC_SAMPLER_DESC hemiSampler{};
        hemiSampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        hemiSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        hemiSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        hemiSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        hemiSampler.MipLODBias = 0.0f;
        hemiSampler.MaxAnisotropy = 1;
        hemiSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        hemiSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        hemiSampler.MinLOD = 0.0f;
        hemiSampler.MaxLOD = 0.0f;
        hemiSampler.ShaderRegister = 1;
        hemiSampler.RegisterSpace = 0;
        hemiSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC staticSamplers[] = { hemiSampler, hemiSampler, hemiSampler };
        if (pipWind)
        {
            params[14].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[14].Constants.ShaderRegister = 1;
            params[14].Constants.Num32BitValues = 12;
            params[14].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
            srvRanges[12].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRanges[12].NumDescriptors = 1;
            srvRanges[12].BaseShaderRegister = 12;
            params[15].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[15].DescriptorTable.NumDescriptorRanges = 1;
            params[15].DescriptorTable.pDescriptorRanges = &srvRanges[12];
            params[15].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

            auto& windSampler = staticSamplers[1];
            windSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            windSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            windSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            windSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            windSampler.MaxLOD = D3D12_FLOAT32_MAX;
            windSampler.ShaderRegister = 2;
            windSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }

        if (deferred)
        {
            // Terrain puddles: b3 and t13..t16, after the last existing slot.
            const UINT base = pipWind ? 16u : 14u;
            params[base].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[base].Constants.ShaderRegister = 3;
            params[base].Constants.Num32BitValues = 4;
            params[base].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            for (UINT i = 0; i < 4; ++i)
            {
                srvRanges[13 + i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
                srvRanges[13 + i].NumDescriptors = 1;
                srvRanges[13 + i].BaseShaderRegister = 13 + i;
                params[base + 1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                params[base + 1 + i].DescriptorTable.NumDescriptorRanges = 1;
                params[base + 1 + i].DescriptorTable.pDescriptorRanges = &srvRanges[13 + i];
                params[base + 1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            }
        }

        if (deferred)
        {
            // s3 smp_linear for the rain splashes.
            auto& splash = staticSamplers[pipWind ? 2u : 1u];
            splash.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            splash.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            splash.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            splash.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            splash.MaxLOD = D3D12_FLOAT32_MAX;
            splash.MipLODBias = r5_sampler::mainMipBias();
            splash.ShaderRegister = 3;
            splash.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = pipWind ? 21u : (deferred ? 19u : 8u);
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = pipWind ? 3u : (deferred ? 2u : 0u);
        rootDesc.pStaticSamplers = deferred ? staticSamplers : nullptr;
        rootDesc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(
            &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr) || !rootBlob || rootBlob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&root));
        if (FAILED(hr) || !root)
            return FAILED(hr) ? hr : E_FAIL;

        return S_OK;
    }

    static void fillPipelineDesc(
        D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps,
        UINT uvOffset, bool tree, bool sky, bool deferred)
    {
        static const D3D12_INPUT_ELEMENT_DESC input24[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        static const D3D12_INPUT_ELEMENT_DESC input28[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        static const D3D12_INPUT_ELEMENT_DESC inputTree[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
        };
        // Deferred-only tree layout: the legacy 16..24 gap carries the
        // TANGENT/BINORMAL the deferred VSTreeInput declares, so the tree
        // TBN reaches modes 3-5. The forward tree layout above is
        // untouched: no TBN on the legacy path.
        static const D3D12_INPUT_ELEMENT_DESC inputTreeDeferred[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
        };
        // Deferred uvOffset24 layout carries the lightmap second coordinate
        // as TEXCOORD1 at byte 28 (base at 24, stride 32): the only layout
        // that fetches the source-1 hemi UV, with no out-of-bounds read
        // and no extra fetch beyond the vertex stride. All other layouts
        // bind a legal zero UV through the separate UV28/tree compiles.
        static const D3D12_INPUT_ELEMENT_DESC input24Deferred[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        const bool uv24Hemi = deferred && !tree && !sky && uvOffset == 24u;
        const bool treeTbn = deferred && tree && !sky;
        const D3D12_INPUT_ELEMENT_DESC* const input = tree ?
            (treeTbn ? inputTreeDeferred : inputTree) :
            (uv24Hemi ? input24Deferred :
            (uvOffset == 24u ? input24 : input28));
        const UINT inputCount = sky ? 0u : (treeTbn ?
            static_cast<UINT>(sizeof inputTreeDeferred /
                sizeof inputTreeDeferred[0]) : (tree ?
            static_cast<UINT>(
                sizeof inputTree / sizeof inputTree[0]) : (uv24Hemi ?
            static_cast<UINT>(sizeof input24Deferred /
                sizeof input24Deferred[0]) :
            static_cast<UINT>(
                sizeof input24 / sizeof input24[0]))));
        desc.pRootSignature = root;
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = sky ? nullptr : input;
        desc.InputLayout.NumElements = inputCount;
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
        desc.RasterizerState.CullMode = sky ? D3D12_CULL_MODE_NONE : r5::sceneCullMode();
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = sky ? FALSE : TRUE;
        desc.DepthStencilState.DepthWriteMask =
            sky ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        for (D3D12_DEPTH_STENCILOP_DESC* face : {
                &desc.DepthStencilState.FrontFace,
                &desc.DepthStencilState.BackFace })
        {
            face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
            face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        }
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if (deferred)
        {
            if (sky)
            {
                // Deferred sky: the Scene plane only (RGBA16F, no ID),
                // depth off; the caller binds that single RT.
                desc.NumRenderTargets = 1;
                desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
                desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
            }
            else
            {
                // Deferred geometry MRT: visual+1 ID, encoded base RGB +
                // gloss A, packed normal/depth/hemi/material.
                desc.NumRenderTargets = 3;
                desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
                desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
                desc.RTVFormats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
                desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
            }
        }
        else
        {
            desc.NumRenderTargets = 2;
            desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
            desc.RTVFormats[1] = liveColorFormat();
            desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        }
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[4];
    Microsoft::WRL::ComPtr<ID3D12RootSignature> pipWindRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipWindPsos_[2];
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsUv28_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsTree_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsSky_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3DBlob> psSky_;
    std::uint64_t lastPipCutoutTraceFrame_ = UINT64_MAX;
    bool deferred_ = false;
    bool initialized_ = false;
};

} // namespace r5::native

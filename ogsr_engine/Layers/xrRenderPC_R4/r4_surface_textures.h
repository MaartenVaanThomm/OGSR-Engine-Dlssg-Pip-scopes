#pragma once
// N4 M2 R4 control texture factory. Included from level_texture_loader.h
// (and r4_level_diagnostic.h) in R4 translation units after stdafx.h / r4.h,
// so the engine HW global (xrRender/HW.h) must already be visible; the
// factory borrows its D3D11 device from HW.pDevice at begin() time and never
// reopens files. In the R4 live_control surface variant the loader decodes
// every LEVELTEX image exactly like the native path and hands each decoded
// image to r4surface::upload() inside the same loop; the factory builds one
// independent immutable 2D texture per image (ArraySize 1, the decoded full
// or single mip chain, initial data taken straight from the decoded Mip
// pointers, copied synchronously by CreateTexture2D) plus its full-chain SRV,
// and one wrap anisotropic sampler carrying the actual r__tf_mipbias. Native
// runs keep the existing r5 API for every image and never touch this factory.
// begin()/upload() return false on any invalid state; the loader names the
// failure and stops the load. reset() releases everything on level unload and
// is idempotent, so control resources never outlive the level nor leak into
// the normal path. Format mapping is the exact DXGI map of the native upload
// backend (r5_native_textures.h), validated on the local adapter.
// Author: Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code)
// N71StaticHook3 D3D11 subblock BC parent-mip promotion & bounded upload diagnostics by Gemini 4 Hydrogen (Medium) (Google Antigravity, T3 Code), 14 December 2026.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "../../Include/level_texture.h"
#include "../../Include/vk_startup_options.h"
#include "r4_surface_texture_layout.h"

namespace r4surface {

namespace detail {

using Microsoft::WRL::ComPtr;

struct Factory {
    ID3D11Device* device = nullptr; // borrowed; HW owns the device for the level lifetime
    std::vector<ComPtr<ID3D11Texture2D>> textures;
    std::vector<ComPtr<ID3D11ShaderResourceView>> views;
    ComPtr<ID3D11SamplerState> sampler;
    uint32_t count = 0;
    uint32_t uploaded = 0;
    uint32_t diagnosticCount = 0;
    static constexpr uint32_t maxDiagnostics = 16u;
    bool active = false;
};

inline void logUploadFailure(Factory& f, const level_texture::Image& image, uint32_t leadingMips,
                             const char* stage, HRESULT hr) {
    if (f.diagnosticCount >= Factory::maxDiagnostics)
        return;
    ++f.diagnosticCount;
    Msg("R4SURF error upload id=%u fmt=%s w=%u h=%u mips=%zu lead=%u stage=%s hr=0x%08x",
        image.id, level_texture::formatName(image.format), image.width, image.height,
        image.mips.size(), leadingMips, stage, static_cast<unsigned>(hr));
}

inline Factory& factory() {
    static Factory s_factory;
    return s_factory;
}

// Portable format enum onto DXGI, identical to the native backend map;
// anything outside the contract (Invalid) maps to UNKNOWN and is rejected.
inline DXGI_FORMAT toDxgi(level_texture::Format format) {
    using level_texture::Format;
    switch (format) {
    case Format::BC1: return DXGI_FORMAT_BC1_UNORM;
    case Format::BC1_SRGB: return DXGI_FORMAT_BC1_UNORM_SRGB;
    case Format::BC2: return DXGI_FORMAT_BC2_UNORM;
    case Format::BC2_SRGB: return DXGI_FORMAT_BC2_UNORM_SRGB;
    case Format::BC3: return DXGI_FORMAT_BC3_UNORM;
    case Format::BC3_SRGB: return DXGI_FORMAT_BC3_UNORM_SRGB;
    case Format::BC4: return DXGI_FORMAT_BC4_UNORM;
    case Format::BC4_SNORM: return DXGI_FORMAT_BC4_SNORM;
    case Format::BC5: return DXGI_FORMAT_BC5_UNORM;
    case Format::BC5_SNORM: return DXGI_FORMAT_BC5_SNORM;
    case Format::BC6H_UF16: return DXGI_FORMAT_BC6H_UF16;
    case Format::BC6H_SF16: return DXGI_FORMAT_BC6H_SF16;
    case Format::BC7: return DXGI_FORMAT_BC7_UNORM;
    case Format::BC7_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
    case Format::RGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case Format::BGRA8: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::BGRA8_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case Format::BGRX8: return DXGI_FORMAT_B8G8R8X8_UNORM;
    case Format::BGRX8_SRGB: return DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
    case Format::R8: return DXGI_FORMAT_R8_UNORM;
    case Format::RG8: return DXGI_FORMAT_R8G8_UNORM;
    case Format::A8: return DXGI_FORMAT_A8_UNORM;
    case Format::RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::Invalid: break;
    }
    return DXGI_FORMAT_UNKNOWN;
}

} // namespace detail

// Reserves count image slots and creates the shared control sampler: fixed
// wrap xyz, anisotropic min/mag/mip with the actual anisotropy and mip bias,
// matching the native backend sampler descriptor. Fails on a second begin
// before reset, an out-of-range sampler, or a missing/broken device.
inline bool begin(uint32_t count, const level_texture::Sampler& samplerParams) {
    detail::Factory& f = detail::factory();
    if (f.active)
        return false;
    if (samplerParams.anisotropy < 1u || samplerParams.anisotropy > 16u)
        return false;
    if (!std::isfinite(samplerParams.mipBias) || samplerParams.mipBias < -3.0f || samplerParams.mipBias > 3.0f)
        return false;

    ID3D11Device* device = HW.pDevice;
    if (!device)
        return false;

    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_ANISOTROPIC;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.MipLODBias = samplerParams.mipBias;
    samplerDesc.MaxAnisotropy = samplerParams.anisotropy;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    samplerDesc.MinLOD = -(std::numeric_limits<float>::max)();
    samplerDesc.MaxLOD = (std::numeric_limits<float>::max)();
    samplerDesc.BorderColor[0] = 1.0f;
    samplerDesc.BorderColor[1] = 1.0f;
    samplerDesc.BorderColor[2] = 1.0f;
    samplerDesc.BorderColor[3] = 1.0f;
    const HRESULT hr = device->CreateSamplerState(&samplerDesc, &f.sampler);
    if (FAILED(hr) || !f.sampler)
        return false;

    f.textures.clear();
    f.views.clear();
    f.textures.resize(static_cast<size_t>(count));
    f.views.resize(static_cast<size_t>(count));
    f.count = count;
    f.uploaded = 0;
    f.diagnosticCount = 0;
    f.device = device;
    f.active = true;
    return true;
}

// Builds the control texture and full-chain SRV for one decoded image inside
// the loader's decode loop; the decoded Mip pointers only need to stay valid
// across this call. Rejects unknown slots, duplicate ids, out-of-contract
// formats, mips outside 1..16 and formats the local adapter cannot sample as
// a 2D texture. Partial chains keep exactly the decoded mip levels; sampling
// beyond the smallest decoded mip clamps, matching the native backend.
inline bool upload(const level_texture::Image& image) {
    detail::Factory& f = detail::factory();
    if (!f.active || !f.device)
        return false;
    if (image.id >= f.count || f.views[image.id]) {
        detail::logUploadFailure(f, image, 0u, "slot", E_INVALIDARG);
        return false;
    }

    // D3D11 only on armed static path: promote subblock BC textures (e.g. 1x1,
    // 2x2) to a legal 4x4-aligned parent with extra leading mip subresources
    // and expose only the original logical mip(s) via MostDetailedMip.
    UploadLayoutPlan plan{};
    if (!planUploadLayout(image, vk_startup::options.staticInputs, plan)) {
        detail::logUploadFailure(f, image, 0u, "layout", E_INVALIDARG);
        return false;
    }

    const DXGI_FORMAT format = detail::toDxgi(image.format);
    if (format == DXGI_FORMAT_UNKNOWN) {
        detail::logUploadFailure(f, image, plan.leadingMips, "format", E_INVALIDARG);
        return false;
    }

    // Correct DXGI map in the local adapter: the format must exist as a 2D
    // texture and be loadable/sampleable from a shader, never guessed.
    UINT support = 0u;
    HRESULT hr = f.device->CheckFormatSupport(format, &support);
    constexpr UINT required =
        D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
    if (FAILED(hr) || (support & required) != required) {
        detail::logUploadFailure(f, image, plan.leadingMips, "support", hr);
        return false;
    }

    std::vector<LeadingMipDimensions> leadingDims;
    std::vector<std::vector<uint8_t>> leadingBuffers;
    std::vector<D3D11_SUBRESOURCE_DATA> initialData(plan.totalMips);

    if (plan.leadingMips > 0u) {
        if (!buildLeadingMipDescriptors(image.format, plan, leadingDims)) {
            detail::logUploadFailure(f, image, plan.leadingMips, "leading_layout", E_INVALIDARG);
            return false;
        }
        const uint32_t blkBytes = blockBytes(image.format);
        leadingBuffers.resize(plan.leadingMips);
        for (uint32_t i = 0; i < plan.leadingMips; ++i) {
            fillLeadingMipFromFirstBlock(image.mips[0].data, blkBytes, leadingDims[i], leadingBuffers[i]);
            initialData[i].pSysMem = leadingBuffers[i].data();
            initialData[i].SysMemPitch = static_cast<UINT>(leadingDims[i].rowBytes);
            initialData[i].SysMemSlicePitch =
                static_cast<UINT>(leadingDims[i].rowBytes * leadingDims[i].rows);
        }
    }

    for (size_t i = 0; i < image.mips.size(); ++i) {
        const level_texture::Mip& mip = image.mips[i];
        const size_t dst = static_cast<size_t>(plan.leadingMips) + i;
        initialData[dst].pSysMem = mip.data;
        initialData[dst].SysMemPitch = static_cast<UINT>(mip.rowPitch);
        initialData[dst].SysMemSlicePitch = static_cast<UINT>(mip.slicePitch);
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = plan.textureWidth;
    desc.Height = plan.textureHeight;
    desc.MipLevels = plan.totalMips;
    desc.ArraySize = 1u;
    desc.Format = format;
    desc.SampleDesc.Count = 1u;
    desc.SampleDesc.Quality = 0u;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0u;
    desc.MiscFlags = 0u;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    hr = f.device->CreateTexture2D(&desc, initialData.data(), &texture);
    if (FAILED(hr) || !texture) {
        detail::logUploadFailure(f, image, plan.leadingMips, "create_tex", hr);
        return false;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    if (plan.leadingMips > 0u) {
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = plan.leadingMips;
        srvDesc.Texture2D.MipLevels = plan.logicalMips;
        hr = f.device->CreateShaderResourceView(texture.Get(), &srvDesc, &view);
    } else {
        hr = f.device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    }
    if (FAILED(hr) || !view) {
        detail::logUploadFailure(f, image, plan.leadingMips, "create_srv", hr);
        return false;
    }

    f.textures[image.id] = std::move(texture);
    f.views[image.id] = std::move(view);
    ++f.uploaded;
    return true;
}

// Releases every control texture, view and the sampler. Safe before begin
// and after a failed load; the loader calls it on level unload.
inline void reset() {
    detail::Factory& f = detail::factory();
    f.views.clear(); // views reference their textures; release them first
    f.textures.clear();
    f.sampler.Reset();
    f.count = 0u;
    f.uploaded = 0u;
    f.diagnosticCount = 0u;
    f.device = nullptr;
    f.active = false;
}

// Control-draw access (r4_level_diagnostic.h surface mode): the factory must
// be active and every reserved image uploaded before any draw binds from it.
inline bool active() {
    return detail::factory().active;
}

inline bool complete() {
    const detail::Factory& f = detail::factory();
    return f.active && f.uploaded == f.count;
}

inline ID3D11ShaderResourceView* srv(uint32_t id) {
    const detail::Factory& f = detail::factory();
    if (!f.active || id >= f.count)
        return nullptr;
    return f.views[id].Get();
}

inline ID3D11SamplerState* sampler() {
    const detail::Factory& f = detail::factory();
    return f.active ? f.sampler.Get() : nullptr;
}

} // namespace r4surface
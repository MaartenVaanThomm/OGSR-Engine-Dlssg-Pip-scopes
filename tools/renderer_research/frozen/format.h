#pragma once

#include "metadata.h"

namespace frozen
{
using Bytes = std::vector<unsigned char>;
struct Texture { D3D11_TEXTURE2D_DESC desc{}; std::vector<Bytes> data; };
struct Resource { UINT slot{}; D3D11_SHADER_RESOURCE_VIEW_DESC view{}; Texture texture; };
struct Constant { UINT slot{}; Bytes data; };
struct Sampler { UINT slot{}; D3D11_SAMPLER_DESC desc{}; };
struct Stage { Bytes code; std::vector<Constant> constants; std::vector<Resource> resources; std::vector<Sampler> samplers; };
struct Target { D3D11_RENDER_TARGET_VIEW_DESC view{}; Texture before, after; };
struct Draw
{
    UINT frame{}, view{}, ordinal{};
    UINT count{}, start{}; INT base{};
    UINT stride{}, vbOffset{}, ibOffset{};
    DXGI_FORMAT indexFormat{}; D3D11_PRIMITIVE_TOPOLOGY topology{};
    Bytes vb, ib; std::vector<Element> elements;
    Stage vs, ps, gs;
    D3D11_RASTERIZER_DESC raster{}; D3D11_BLEND_DESC blend{};
    FLOAT factor[4]{}; UINT mask{};
    D3D11_DEPTH_STENCIL_DESC depth{}; UINT reference{};
    D3D11_VIEWPORT viewport{}; D3D11_RECT scissor{};
    std::vector<Target> targets;
    D3D11_DEPTH_STENCIL_VIEW_DESC dsv{}; Texture depthBefore, depthAfter;
};
Draw read(const wchar_t* path);
void write(const wchar_t* path, const Draw& draw);
}

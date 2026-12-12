#pragma once
// Checked D3D11 -> Vulkan state conversion for the pinned linked PiP draws
// (producer tonemap triangle and lens draw). Reuses opaque_state.h for raster,
// viewport, scissor and sampler state.
// Author: Claude Sonnet 5.5.
#include "opaque_state.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace linked {
enum class Role { Producer, Lens };

// One vertex shader input as reflected from the translated SPIR-V (DXC names
// "in.var.<SEMANTIC><index>"; an absent index means 0).
struct Input {
  const char *semantic;
  UINT index;
  uint32_t location;
  uint32_t components;
};

inline const std::vector<Input> &inputs(Role role) {
  // Pinned: translation-linked/{producer,lens}/vs.json.
  static const std::vector<Input> producer = {{"TEXCOORD", 0, 0, 2},
                                              {"POSITIONT", 0, 1, 4}};
  static const std::vector<Input> lens = {{"POSITION", 0, 0, 4},
                                          {"NORMAL", 0, 1, 3},
                                          {"TANGENT", 0, 2, 3},
                                          {"BINORMAL", 0, 3, 3},
                                          {"TEXCOORD", 0, 4, 2}};
  return role == Role::Producer ? producer : lens;
}

namespace detail {
using opaque::detail::require;
struct VertexFormat {
  vk::Format format;
  uint32_t bytes, components;
};
inline VertexFormat vertexFormat(UINT f) {
  switch (f) {
  case DXGI_FORMAT_R32G32B32A32_FLOAT:
    return {vk::Format::eR32G32B32A32Sfloat, 16, 4};
  case DXGI_FORMAT_R32G32B32_FLOAT:
    return {vk::Format::eR32G32B32Sfloat, 12, 3};
  case DXGI_FORMAT_R32G32_FLOAT:
    return {vk::Format::eR32G32Sfloat, 8, 2};
  case DXGI_FORMAT_R32_FLOAT:
    return {vk::Format::eR32Sfloat, 4, 1};
  case DXGI_FORMAT_R16G16B16A16_FLOAT:
    return {vk::Format::eR16G16B16A16Sfloat, 8, 4};
  case DXGI_FORMAT_R16G16_FLOAT:
    return {vk::Format::eR16G16Sfloat, 4, 2};
  case DXGI_FORMAT_R8G8B8A8_UNORM:
    return {vk::Format::eR8G8B8A8Unorm, 4, 4};
  default:
    throw std::runtime_error("unsupported vertex format");
  }
}
inline bool sameName(const char *a, const char *b) {
  return _stricmp(a, b) == 0;
}
inline vk::BlendFactor factor(D3D11_BLEND x, bool alpha) {
  switch (x) {
  case D3D11_BLEND_ZERO:
    return vk::BlendFactor::eZero;
  case D3D11_BLEND_ONE:
    return vk::BlendFactor::eOne;
  case D3D11_BLEND_SRC_ALPHA:
    return vk::BlendFactor::eSrcAlpha;
  case D3D11_BLEND_INV_SRC_ALPHA:
    return vk::BlendFactor::eOneMinusSrcAlpha;
  case D3D11_BLEND_DEST_ALPHA:
    return vk::BlendFactor::eDstAlpha;
  case D3D11_BLEND_INV_DEST_ALPHA:
    return vk::BlendFactor::eOneMinusDstAlpha;
  case D3D11_BLEND_SRC_ALPHA_SAT:
    return vk::BlendFactor::eSrcAlphaSaturate;
  case D3D11_BLEND_SRC_COLOR:
    require(!alpha, "colour blend factor in alpha channel");
    return vk::BlendFactor::eSrcColor;
  case D3D11_BLEND_INV_SRC_COLOR:
    require(!alpha, "colour blend factor in alpha channel");
    return vk::BlendFactor::eOneMinusSrcColor;
  case D3D11_BLEND_DEST_COLOR:
    require(!alpha, "colour blend factor in alpha channel");
    return vk::BlendFactor::eDstColor;
  case D3D11_BLEND_INV_DEST_COLOR:
    require(!alpha, "colour blend factor in alpha channel");
    return vk::BlendFactor::eOneMinusDstColor;
  default: // BLEND_FACTOR, INV_BLEND_FACTOR, SRC1_*
    throw std::runtime_error("unsupported blend factor");
  }
}
inline vk::BlendOp op(D3D11_BLEND_OP x) {
  switch (x) {
  case D3D11_BLEND_OP_ADD:
    return vk::BlendOp::eAdd;
  case D3D11_BLEND_OP_SUBTRACT:
    return vk::BlendOp::eSubtract;
  case D3D11_BLEND_OP_REV_SUBTRACT:
    return vk::BlendOp::eReverseSubtract;
  case D3D11_BLEND_OP_MIN:
    return vk::BlendOp::eMin;
  case D3D11_BLEND_OP_MAX:
    return vk::BlendOp::eMax;
  default:
    throw std::runtime_error("unsupported blend operation");
  }
}
} // namespace detail

// Texture/view formats used by the two pinned draws.
inline vk::Format format(DXGI_FORMAT f) {
  switch (f) {
  case DXGI_FORMAT_R16G16B16A16_FLOAT:
    return vk::Format::eR16G16B16A16Sfloat;
  case DXGI_FORMAT_R8G8B8A8_UNORM:
    return vk::Format::eR8G8B8A8Unorm;
  case DXGI_FORMAT_B8G8R8A8_UNORM:
    return vk::Format::eB8G8R8A8Unorm;
  case DXGI_FORMAT_R32_FLOAT:
    return vk::Format::eR32Sfloat;
  case DXGI_FORMAT_R16G16_FLOAT:
    return vk::Format::eR16G16Sfloat;
  case DXGI_FORMAT_BC1_UNORM:
    return vk::Format::eBc1RgbaUnormBlock;
  case DXGI_FORMAT_BC3_UNORM:
    return vk::Format::eBc3UnormBlock;
  default:
    throw std::runtime_error("unsupported texture format");
  }
}

struct View {
  vk::Format format;
  uint32_t baseMip, mipLevels, width, height;
};
// Checked 2D shader-resource view; the view format must equal the texture's.
inline View view(const frozen::Resource &r) {
  const auto &t = r.texture.desc;
  const auto &v = r.view;
  detail::require(v.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                      t.ArraySize == 1 && t.SampleDesc.Count == 1 &&
                      v.Format == t.Format && t.MipLevels > 0 &&
                      r.texture.data.size() == t.MipLevels,
                  "unsupported shader resource view");
  const uint32_t count = v.Texture2D.MipLevels == UINT(-1)
                             ? t.MipLevels - (std::min)(v.Texture2D.MostDetailedMip, t.MipLevels)
                             : v.Texture2D.MipLevels;
  detail::require(count > 0 && v.Texture2D.MostDetailedMip < t.MipLevels &&
                      count <= t.MipLevels - v.Texture2D.MostDetailedMip,
                  "view mip range outside texture");
  return {format(v.Format), v.Texture2D.MostDetailedMip, count, t.Width,
          t.Height};
}

struct VertexInput {
  vk::VertexInputBindingDescription binding;
  std::vector<vk::VertexInputAttributeDescription> attributes;
  std::vector<std::string> unused; // layout elements the VS does not read
  vk::PrimitiveTopology topology = vk::PrimitiveTopology::eTriangleList;
  vk::IndexType indexType = vk::IndexType::eUint16;
  vk::DeviceSize vertexOffset = 0, indexOffset = 0;
  uint32_t vertexCount = 0, indexCount = 0, firstIndex = 0;
  int32_t baseVertex = 0;
  // Pointers refer into this object: call on the instance that is kept alive.
  vk::PipelineVertexInputStateCreateInfo info() const {
    vk::PipelineVertexInputStateCreateInfo v{};
    v.vertexBindingDescriptionCount = 1;
    v.pVertexBindingDescriptions = &binding;
    v.vertexAttributeDescriptionCount =
        static_cast<uint32_t>(attributes.size());
    v.pVertexAttributeDescriptions = attributes.data();
    return v;
  }
  vk::PipelineInputAssemblyStateCreateInfo assembly() const {
    vk::PipelineInputAssemblyStateCreateInfo v{};
    v.topology = topology;
    return v; // primitive restart off: D3D11 restart applies to strips only
  }
};

// Converts the draw's input layout against the shader signature and checks
// buffer ranges. Every shader input must be fed by exactly one layout element.
inline VertexInput vertexInput(const frozen::Draw &d, Role role) {
  using detail::require;
  require(d.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
          "unsupported topology");
  require(d.indexFormat == DXGI_FORMAT_R16_UINT ||
              d.indexFormat == DXGI_FORMAT_R32_UINT,
          "unsupported index format");
  require(d.stride != 0 && d.stride <= 2048 && d.stride % 4 == 0,
          "invalid vertex stride");
  require(d.vbOffset < d.vb.size() && d.vb.size() <= UINT32_MAX,
          "vertex offset outside buffer");
  VertexInput out;
  out.binding = {0, d.stride, vk::VertexInputRate::eVertex};
  std::vector<bool> fed(inputs(role).size());
  for (const auto &e : d.elements) {
    require(std::memchr(e.name, '\0', sizeof(e.name)) != nullptr,
            "unterminated semantic");
    require(e.slot == 0 && e.classification == D3D11_INPUT_PER_VERTEX_DATA &&
                e.step == 0,
            "unsupported input slot or class");
    const auto f = detail::vertexFormat(e.format);
    require(e.offset % 4 == 0 && e.offset <= d.stride &&
                f.bytes <= d.stride - e.offset,
            "element outside stride");
    bool used = false;
    for (size_t i = 0; i < fed.size(); ++i) {
      const auto &in = inputs(role)[i];
      if (in.index != e.semanticIndex || !detail::sameName(in.semantic, e.name))
        continue;
      require(!fed[i], "duplicate input element");
      require(f.components >= in.components, "element narrower than input");
      fed[i] = used = true;
      out.attributes.push_back({in.location, 0, f.format, e.offset});
    }
    if (!used)
      out.unused.push_back(std::string(e.name) + std::to_string(e.semanticIndex));
  }
  require(std::all_of(fed.begin(), fed.end(), [](bool b) { return b; }),
          "shader input without layout element");
  std::sort(out.attributes.begin(), out.attributes.end(),
            [](auto &a, auto &b) { return a.location < b.location; });

  const uint32_t unit = d.indexFormat == DXGI_FORMAT_R16_UINT ? 2 : 4;
  out.indexType = unit == 2 ? vk::IndexType::eUint16 : vk::IndexType::eUint32;
  require(d.ibOffset % unit == 0 && d.ibOffset <= d.ib.size() &&
              d.start <= (d.ib.size() - d.ibOffset) / unit &&
              d.count <= (d.ib.size() - d.ibOffset) / unit - d.start &&
              d.count > 0 && d.count % 3 == 0,
          "index range invalid");
  out.vertexCount =
      static_cast<uint32_t>((d.vb.size() - d.vbOffset) / d.stride);
  for (uint32_t i = 0; i < d.count; ++i) {
    uint32_t index = 0;
    std::memcpy(&index, d.ib.data() + d.ibOffset + size_t(d.start + i) * unit,
                unit);
    const int64_t v = int64_t(index) + d.base;
    require(v >= 0 && v < out.vertexCount, "vertex index out of range");
  }
  out.vertexOffset = d.vbOffset;
  out.indexOffset = d.ibOffset;
  out.indexCount = d.count;
  out.firstIndex = d.start;
  out.baseVertex = d.base;
  return out;
}

// Single colour target, no multisampling, blend factor and sample mask unused.
inline std::vector<vk::PipelineColorBlendAttachmentState>
blend(const frozen::Draw &d) {
  using detail::require;
  require(d.targets.size() == 1 && !d.blend.AlphaToCoverageEnable &&
              d.mask == ~0u,
          "unsupported blend state");
  const auto &a = d.blend.RenderTarget[0];
  require(!(a.RenderTargetWriteMask & ~15u), "invalid write mask");
  vk::PipelineColorBlendAttachmentState v{};
  v.colorWriteMask = vk::ColorComponentFlags(a.RenderTargetWriteMask);
  if (a.BlendEnable) {
    v.blendEnable = VK_TRUE;
    v.srcColorBlendFactor = detail::factor(a.SrcBlend, false);
    v.dstColorBlendFactor = detail::factor(a.DestBlend, false);
    v.colorBlendOp = detail::op(a.BlendOp);
    v.srcAlphaBlendFactor = detail::factor(a.SrcBlendAlpha, true);
    v.dstAlphaBlendFactor = detail::factor(a.DestBlendAlpha, true);
    v.alphaBlendOp = detail::op(a.BlendOpAlpha);
  }
  return {v};
}

// D3D11 disables depth and stencil when no DSV is bound, whatever the
// depth-stencil desc says; the pinned draws bind none. Build the pipeline
// without a depth/stencil attachment format in that case.
inline bool hasDepth(const frozen::Draw &d) {
  return d.dsv.Format != DXGI_FORMAT_UNKNOWN ||
         d.depthBefore.desc.Format != DXGI_FORMAT_UNKNOWN ||
         !d.depthBefore.data.empty();
}
inline vk::PipelineDepthStencilStateCreateInfo depth(const frozen::Draw &d) {
  if (hasDepth(d))
    return opaque::depth(d);
  vk::PipelineDepthStencilStateCreateInfo v{};
  v.maxDepthBounds = 1;
  return v;
}

inline vk::SamplerCreateInfo sampler(const D3D11_SAMPLER_DESC &d) {
  if (d.Filter != D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT)
    return opaque::sampler(d);
  auto linear = d;
  linear.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  auto v = opaque::sampler(linear);
  v.mipmapMode = vk::SamplerMipmapMode::eNearest;
  return v;
}

// Everything except the shaders for one draw, with the checks applied.
struct Pipeline {
  VertexInput input;
  vk::PipelineRasterizationStateCreateInfo raster;
  vk::PipelineDepthStencilStateCreateInfo depth;
  std::vector<vk::PipelineColorBlendAttachmentState> blend;
  vk::Viewport viewport;
  vk::Rect2D scissor;
  vk::Format colour;
};
inline Pipeline pipeline(const frozen::Draw &d, Role role) {
  detail::require(d.targets.size() == 1 && d.gs.code.empty() == (role == Role::Producer),
                  "unexpected targets or geometry stage");
  const auto &t = d.targets[0];
  detail::require(t.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
                      t.view.Texture2D.MipSlice == 0 &&
                      t.view.Format == t.before.desc.Format &&
                      t.before.desc.Width == d.viewport.Width + d.viewport.TopLeftX &&
                      t.before.desc.Height == d.viewport.Height + d.viewport.TopLeftY,
                  "unsupported render target view");
  return {vertexInput(d, role), opaque::raster(d), depth(d), blend(d),
          opaque::viewport(d),  opaque::scissor(d), format(t.view.Format)};
}
} // namespace linked

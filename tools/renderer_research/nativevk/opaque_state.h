#pragma once
#include "../frozen/format.h"
#include <cmath>
#include <stdexcept>
#include <vulkan/vulkan.hpp>

namespace opaque {
namespace detail {
inline void require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
inline vk::CompareOp compare(D3D11_COMPARISON_FUNC x) {
  switch (x) {
  case D3D11_COMPARISON_NEVER:
    return vk::CompareOp::eNever;
  case D3D11_COMPARISON_LESS:
    return vk::CompareOp::eLess;
  case D3D11_COMPARISON_EQUAL:
    return vk::CompareOp::eEqual;
  case D3D11_COMPARISON_LESS_EQUAL:
    return vk::CompareOp::eLessOrEqual;
  case D3D11_COMPARISON_GREATER:
    return vk::CompareOp::eGreater;
  case D3D11_COMPARISON_NOT_EQUAL:
    return vk::CompareOp::eNotEqual;
  case D3D11_COMPARISON_GREATER_EQUAL:
    return vk::CompareOp::eGreaterOrEqual;
  case D3D11_COMPARISON_ALWAYS:
    return vk::CompareOp::eAlways;
  default:
    throw std::runtime_error("unsupported comparison function");
  }
}
inline vk::StencilOp stencil(D3D11_STENCIL_OP x) {
  switch (x) {
  case D3D11_STENCIL_OP_KEEP:
    return vk::StencilOp::eKeep;
  case D3D11_STENCIL_OP_ZERO:
    return vk::StencilOp::eZero;
  case D3D11_STENCIL_OP_REPLACE:
    return vk::StencilOp::eReplace;
  case D3D11_STENCIL_OP_INCR_SAT:
    return vk::StencilOp::eIncrementAndClamp;
  case D3D11_STENCIL_OP_DECR_SAT:
    return vk::StencilOp::eDecrementAndClamp;
  case D3D11_STENCIL_OP_INVERT:
    return vk::StencilOp::eInvert;
  case D3D11_STENCIL_OP_INCR:
    return vk::StencilOp::eIncrementAndWrap;
  case D3D11_STENCIL_OP_DECR:
    return vk::StencilOp::eDecrementAndWrap;
  default:
    throw std::runtime_error("unsupported stencil operation");
  }
}
inline vk::StencilOpState face(const D3D11_DEPTH_STENCILOP_DESC &f,
                               const frozen::Draw &d) {
  vk::StencilOpState s{};
  s.failOp = stencil(f.StencilFailOp);
  s.passOp = stencil(f.StencilPassOp);
  s.depthFailOp = stencil(f.StencilDepthFailOp);
  s.compareOp = compare(f.StencilFunc);
  s.compareMask = d.depth.StencilReadMask;
  s.writeMask = d.depth.StencilWriteMask;
  s.reference = d.reference;
  return s;
}
inline vk::SamplerAddressMode address(D3D11_TEXTURE_ADDRESS_MODE x) {
  switch (x) {
  case D3D11_TEXTURE_ADDRESS_WRAP:
    return vk::SamplerAddressMode::eRepeat;
  case D3D11_TEXTURE_ADDRESS_MIRROR:
    return vk::SamplerAddressMode::eMirroredRepeat;
  case D3D11_TEXTURE_ADDRESS_CLAMP:
    return vk::SamplerAddressMode::eClampToEdge;
  default:
    throw std::runtime_error("unsupported sampler address mode");
  }
}
} // namespace detail
inline vk::PipelineRasterizationStateCreateInfo raster(const frozen::Draw &d) {
  auto &r = d.raster;
  detail::require(r.FillMode == D3D11_FILL_SOLID, "unsupported fill mode");
  detail::require(r.DepthClipEnable && !r.AntialiasedLineEnable &&
                      !r.MultisampleEnable,
                  "unsupported rasterization mode");
  detail::require(r.DepthBias == 0 && r.DepthBiasClamp == 0 &&
                      r.SlopeScaledDepthBias == 0,
                  "depth bias conversion unsupported");
  vk::PipelineRasterizationStateCreateInfo v{};
  v.polygonMode = vk::PolygonMode::eFill;
  switch (r.CullMode) {
  case D3D11_CULL_NONE:
    v.cullMode = vk::CullModeFlagBits::eNone;
    break;
  case D3D11_CULL_FRONT:
    v.cullMode = vk::CullModeFlagBits::eFront;
    break;
  case D3D11_CULL_BACK:
    v.cullMode = vk::CullModeFlagBits::eBack;
    break;
  default:
    throw std::runtime_error("unsupported cull mode");
  }
  v.frontFace = r.FrontCounterClockwise ? vk::FrontFace::eCounterClockwise
                                        : vk::FrontFace::eClockwise;
  v.depthBiasEnable = r.DepthBias != 0 || r.SlopeScaledDepthBias != 0;
  v.depthBiasConstantFactor = static_cast<float>(r.DepthBias);
  v.depthBiasClamp = r.DepthBiasClamp;
  v.depthBiasSlopeFactor = r.SlopeScaledDepthBias;
  v.lineWidth = 1;
  return v;
}
inline vk::PipelineDepthStencilStateCreateInfo depth(const frozen::Draw &d) {
  const auto &z = d.depth;
  detail::require(z.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO ||
                      z.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL,
                  "invalid depth write mask");
  vk::PipelineDepthStencilStateCreateInfo v{};
  v.depthTestEnable = z.DepthEnable;
  v.depthWriteEnable =
      z.DepthEnable && z.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
  v.depthCompareOp = detail::compare(z.DepthFunc);
  v.stencilTestEnable = z.StencilEnable;
  v.front = detail::face(z.FrontFace, d);
  v.back = detail::face(z.BackFace, d);
  v.minDepthBounds = 0;
  v.maxDepthBounds = 1;
  return v;
}
inline std::vector<vk::PipelineColorBlendAttachmentState>
blend(const frozen::Draw &d) {
  detail::require(d.targets.size() <= 8 && !d.blend.AlphaToCoverageEnable,
                  "unsupported blend state");
  std::vector<vk::PipelineColorBlendAttachmentState> out;
  for (size_t i = 0; i < d.targets.size(); ++i) {
    const auto &a =
        d.blend.RenderTarget[d.blend.IndependentBlendEnable ? i : 0];
    detail::require(!a.BlendEnable && !(a.RenderTargetWriteMask & ~15u),
                    "unsupported blend attachment");
    vk::PipelineColorBlendAttachmentState v{};
    v.colorWriteMask = vk::ColorComponentFlags(a.RenderTargetWriteMask);
    out.push_back(v);
  }
  return out;
}
inline vk::Viewport viewport(const frozen::Draw &d) {
  const auto &v = d.viewport;
  detail::require(std::isfinite(v.TopLeftX) && std::isfinite(v.TopLeftY) &&
                      std::isfinite(v.Width) && std::isfinite(v.Height) &&
                      std::isfinite(v.MinDepth) && std::isfinite(v.MaxDepth) &&
                      v.Width > 0 && v.Height > 0 && v.MinDepth >= 0 &&
                      v.MaxDepth <= 1 && v.MinDepth <= v.MaxDepth &&
                      std::isfinite(v.TopLeftY + v.Height),
                  "invalid viewport");
  return vk::Viewport(v.TopLeftX, v.TopLeftY + v.Height, v.Width, -v.Height,
                      v.MinDepth, v.MaxDepth);
}
inline vk::Rect2D scissor(const frozen::Draw &d) {
  if (!d.raster.ScissorEnable)
    return vk::Rect2D({0, 0}, {D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION,
                               D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION});
  const auto &r = d.scissor;
  detail::require(r.left >= 0 && r.top >= 0 && r.right >= r.left &&
                      r.bottom >= r.top,
                  "invalid scissor");
  return vk::Rect2D(
      {r.left, r.top},
      {static_cast<uint32_t>(static_cast<int64_t>(r.right) - r.left),
       static_cast<uint32_t>(static_cast<int64_t>(r.bottom) - r.top)});
}
inline vk::SamplerCreateInfo sampler(const D3D11_SAMPLER_DESC &d) {
  vk::SamplerCreateInfo v{};
  switch (d.Filter) {
  case D3D11_FILTER_MIN_MAG_MIP_POINT:
    v.minFilter = v.magFilter = vk::Filter::eNearest;
    v.mipmapMode = vk::SamplerMipmapMode::eNearest;
    break;
  case D3D11_FILTER_MIN_MAG_MIP_LINEAR:
    v.minFilter = v.magFilter = vk::Filter::eLinear;
    v.mipmapMode = vk::SamplerMipmapMode::eLinear;
    break;
  case D3D11_FILTER_ANISOTROPIC:
    detail::require(d.MaxAnisotropy >= 1 && d.MaxAnisotropy <= 16,
                    "invalid anisotropy");
    v.minFilter = v.magFilter = vk::Filter::eLinear;
    v.mipmapMode = vk::SamplerMipmapMode::eLinear;
    v.anisotropyEnable = VK_TRUE;
    v.maxAnisotropy = static_cast<float>(d.MaxAnisotropy);
    break;
  default:
    throw std::runtime_error("unsupported sampler filter");
  }
  detail::require(std::isfinite(d.MipLODBias) && std::isfinite(d.MinLOD) &&
                      std::isfinite(d.MaxLOD) && d.MinLOD <= d.MaxLOD &&
                      d.MaxLOD >= 0,
                  "invalid sampler LOD");
  v.addressModeU = detail::address(d.AddressU);
  v.addressModeV = detail::address(d.AddressV);
  v.addressModeW = detail::address(d.AddressW);
  v.mipLodBias = d.MipLODBias;
  v.minLod = (std::max)(0.0f, d.MinLOD);
  v.maxLod = d.MaxLOD;
  return v;
}
} // namespace opaque

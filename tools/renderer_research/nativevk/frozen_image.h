#pragma once
#include "../frozen/depth_planes.h"
#include "device.h"
#include "opaque_state.h"
#include <filesystem>
namespace {
void require(bool ok, const char *why) {
  if (!ok)
    throw std::runtime_error(why);
}
Format formatOf(DXGI_FORMAT f) {
  switch (f) {
  case DXGI_FORMAT_R16G16B16A16_FLOAT:
    return Format::eR16G16B16A16Sfloat;
  case DXGI_FORMAT_R8G8B8A8_UNORM:
    return Format::eR8G8B8A8Unorm;
  case DXGI_FORMAT_R32_FLOAT:
    return Format::eR32Sfloat;
  case DXGI_FORMAT_R16G16_FLOAT:
    return Format::eR16G16Sfloat;
  case DXGI_FORMAT_BC1_UNORM:
    return Format::eBc1RgbaUnormBlock;
  case DXGI_FORMAT_BC3_UNORM:
    return Format::eBc3UnormBlock;
  case DXGI_FORMAT_B8G8R8A8_UNORM:
    return Format::eB8G8R8A8Unorm;
  case DXGI_FORMAT_D24_UNORM_S8_UINT:
    return Format::eD24UnormS8Uint;
  default:
    throw std::runtime_error("unknown image format");
  }
}
constexpr auto color = ImageAspectFlagBits::eColor;
constexpr auto depth = ImageAspectFlagBits::eDepth;
constexpr auto stencil = ImageAspectFlagBits::eStencil;
constexpr auto packed = depth | stencil;
constexpr auto readOnly = ImageLayout::eShaderReadOnlyOptimal;
constexpr auto transfer = ImageLayout::eTransferDstOptimal;

void transition(CommandBuffer cmd, Target &t, ImageAspectFlags aspect,
                ImageLayout next) {
  ImageMemoryBarrier b;
  b.oldLayout = t.layout;
  b.newLayout = next;
  b.image = *t.image;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0,
                        VK_REMAINING_ARRAY_LAYERS};
  b.srcAccessMask = b.dstAccessMask =
      AccessFlagBits::eMemoryRead | AccessFlagBits::eMemoryWrite;
  cmd.pipelineBarrier(PipelineStageFlagBits::eAllCommands,
                      PipelineStageFlagBits::eAllCommands, {}, nullptr, nullptr,
                      b);
  t.layout = next;
}
BufferImageCopy region(ImageAspectFlags aspect, uint32_t mip, uint32_t w,
                       uint32_t h, uint32_t layer = 0) {
  return {0, 0, 0, {aspect, mip, layer, 1}, {0, 0, 0}, {w, h, 1}};
}
using Bytes = frozen::Bytes;

template <class Allocate, class Upload>
Target uploadImage(Device d, CommandBuffer cmd, Allocate &allocate,
                   Upload &upload, uint32_t w, uint32_t h,
                   const frozen::Texture &t, DXGI_FORMAT fmt, bool sampled,
                   bool reusable = false) {
  const size_t pixels = size_t(w) * h;
  auto &x = t.desc;
  bool ds = fmt == DXGI_FORMAT_D24_UNORM_S8_UINT;
  auto aspect = ds ? packed : ImageAspectFlags(color);
  // A cube is six square 2D layers, subresource order layer * mips + mip
  // (D3D11), sampled only.
  const bool cube = x.ArraySize == 6 && sampled && x.Width == x.Height &&
                    (x.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE);
  require(x.MipLevels > 0 && x.ArraySize > 0 && (x.ArraySize == 1 || cube) &&
              t.data.size() == size_t(x.MipLevels) * x.ArraySize &&
              x.SampleDesc.Count == 1 &&
              (ds ? x.Format == DXGI_FORMAT_R24G8_TYPELESS : x.Format == fmt),
          "texture shape or format");
  require(sampled || (x.Width == w && x.Height == h && x.MipLevels == 1),
          "attachment size");
  Target out;
  ImageUsageFlags usage =
      sampled ? ImageUsageFlags(ImageUsageFlagBits::eSampled)
              : ImageUsageFlagBits::eTransferSrc |
                    (ds ? ImageUsageFlagBits::eDepthStencilAttachment
                        : ImageUsageFlagBits::eColorAttachment);
  if (reusable)
    usage |= ImageUsageFlagBits::eSampled;
  auto f = formatOf(fmt);
  out.image = d.createImageUnique({cube ? ImageCreateFlags(ImageCreateFlagBits::eCubeCompatible)
                                        : ImageCreateFlags{},
                                   ImageType::e2D,
                                   f,
                                   {x.Width, x.Height, 1},
                                   x.MipLevels,
                                   x.ArraySize,
                                   SampleCountFlagBits::e1,
                                   ImageTiling::eOptimal,
                                   usage | ImageUsageFlagBits::eTransferDst});
  out.memory = allocate(d.getImageMemoryRequirements(*out.image),
                        MemoryPropertyFlagBits::eDeviceLocal);
  d.bindImageMemory(*out.image, *out.memory, 0);
  out.view = d.createImageViewUnique({{},
                                      *out.image,
                                      cube ? ImageViewType::eCube
                                           : ImageViewType::e2D,
                                      f,
                                      {},
                                      {aspect, 0, x.MipLevels, 0,
                                       x.ArraySize}});
  transition(cmd, out, aspect, transfer);
  for (unsigned layer = 0; layer < x.ArraySize; ++layer)
  for (unsigned i = 0; i < x.MipLevels; ++i) {
    const auto &data = t.data[size_t(layer) * x.MipLevels + i];
    auto width = std::max(1u, x.Width >> i),
         height = std::max(1u, x.Height >> i);
    bool bc = fmt == DXGI_FORMAT_BC1_UNORM || fmt == DXGI_FORMAT_BC3_UNORM;
    size_t bytes = bc ? size_t((width + 3) / 4) * ((height + 3) / 4) *
                            (fmt == DXGI_FORMAT_BC1_UNORM ? 8 : 16)
                      : size_t(width) * height *
                            (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4);
    require(data.size() == bytes, "mip size");
    auto copy = [&](const Bytes &b, ImageAspectFlags plane) {
      cmd.copyBufferToImage(upload(b, BufferUsageFlagBits::eTransferSrc),
                            *out.image, transfer,
                            region(plane, i, width, height, layer));
    };
    if (ds) {
      for (bool s : {false, true}) {
        Bytes plane(pixels * (s ? 1 : 4));
        frozen::splitDepthStencilRow(data.data(), plane.data(), pixels, s);
        copy(plane, s ? stencil : depth);
      }
    } else
      copy(data, color);
  }
  transition(cmd, out, aspect,
             sampled ? readOnly
             : ds    ? ImageLayout::eDepthStencilAttachmentOptimal
                     : ImageLayout::eColorAttachmentOptimal);
  return out;
}
} // namespace

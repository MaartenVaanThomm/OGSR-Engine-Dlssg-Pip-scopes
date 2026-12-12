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
  b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
  b.srcAccessMask = b.dstAccessMask =
      AccessFlagBits::eMemoryRead | AccessFlagBits::eMemoryWrite;
  cmd.pipelineBarrier(PipelineStageFlagBits::eAllCommands,
                      PipelineStageFlagBits::eAllCommands, {}, nullptr, nullptr,
                      b);
  t.layout = next;
}
BufferImageCopy region(ImageAspectFlags aspect, uint32_t mip, uint32_t w,
                       uint32_t h) {
  return {0, 0, 0, {aspect, mip, 0, 1}, {0, 0, 0}, {w, h, 1}};
}
using Bytes = frozen::Bytes;
void replay(const frozen::Draw &a, const std::string &dir, bool skip,
            const std::filesystem::path &dump) {
  require(a.targets.size() == 4 &&
              a.dsv.Format == DXGI_FORMAT_D24_UNORM_S8_UINT && !a.dsv.Flags &&
              a.gs.code.empty(),
          "unsupported attachments/stages");
  require(a.stride == 32 && a.indexFormat == DXGI_FORMAT_R16_UINT &&
              a.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST &&
              a.mask == ~0u,
          "IA or sample state");
  require(a.vs.constants.size() == 1 && a.vs.resources.empty() &&
              a.vs.samplers.empty() && a.ps.constants.size() == 2 &&
              a.ps.resources.size() == 14 && a.ps.samplers.size() == 2,
          "resource count");
  const auto w = a.depthBefore.desc.Width, h = a.depthBefore.desc.Height;
  const size_t pixels = size_t(w) * h;
  require(w == 2560 && h == 1440, "unexpected extent");
  withDevice(
      "", true,
      [&](Device d, Queue queue, uint32_t family, auto allocate, auto buffer) {
        auto pool = d.createCommandPoolUnique({{}, family});
        auto cmd =
            d.allocateCommandBuffers({*pool, CommandBufferLevel::ePrimary, 1})
                .front();
        cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
        std::vector<Buffer> uploads;
        auto upload = [&](const Bytes &bytes, BufferUsageFlags usage) {
          require(!bytes.empty(), "empty input");
          auto &b = uploads.emplace_back(buffer(bytes.size(), usage));
          std::memcpy(d.mapMemory(*b.memory, 0, bytes.size()), bytes.data(),
                      bytes.size());
          d.unmapMemory(*b.memory);
          return *b.buffer;
        };
        auto image = [&](const frozen::Texture &t, DXGI_FORMAT fmt,
                         bool sampled) {
          auto &x = t.desc;
          bool ds = fmt == DXGI_FORMAT_D24_UNORM_S8_UINT;
          auto aspect = ds ? packed : ImageAspectFlags(color);
          require(x.MipLevels == t.data.size() && x.MipLevels > 0 &&
                      x.ArraySize == 1 && x.SampleDesc.Count == 1 &&
                      (ds ? x.Format == DXGI_FORMAT_R24G8_TYPELESS
                          : x.Format == fmt),
                  "texture shape or format");
          require(sampled ||
                      (x.Width == w && x.Height == h && x.MipLevels == 1),
                  "attachment size");
          Target out;
          ImageUsageFlags usage =
              sampled ? ImageUsageFlags(ImageUsageFlagBits::eSampled)
                      : ImageUsageFlagBits::eTransferSrc |
                            (ds ? ImageUsageFlagBits::eDepthStencilAttachment
                                : ImageUsageFlagBits::eColorAttachment);
          auto f = formatOf(fmt);
          out.image =
              d.createImageUnique({{},
                                   ImageType::e2D,
                                   f,
                                   {x.Width, x.Height, 1},
                                   x.MipLevels,
                                   1,
                                   SampleCountFlagBits::e1,
                                   ImageTiling::eOptimal,
                                   usage | ImageUsageFlagBits::eTransferDst});
          out.memory = allocate(d.getImageMemoryRequirements(*out.image),
                                MemoryPropertyFlagBits::eDeviceLocal);
          d.bindImageMemory(*out.image, *out.memory, 0);
          out.view = d.createImageViewUnique({{},
                                              *out.image,
                                              ImageViewType::e2D,
                                              f,
                                              {},
                                              {aspect, 0, x.MipLevels, 0, 1}});
          transition(cmd, out, aspect, transfer);
          for (unsigned i = 0; i < x.MipLevels; ++i) {
            auto width = std::max(1u, x.Width >> i),
                 height = std::max(1u, x.Height >> i);
            bool bc =
                fmt == DXGI_FORMAT_BC1_UNORM || fmt == DXGI_FORMAT_BC3_UNORM;
            size_t bytes =
                bc ? size_t((width + 3) / 4) * ((height + 3) / 4) *
                         (fmt == DXGI_FORMAT_BC1_UNORM ? 8 : 16)
                   : size_t(width) * height *
                         (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4);
            require(t.data[i].size() == bytes, "mip size");
            auto copy = [&](const Bytes &b, ImageAspectFlags plane) {
              cmd.copyBufferToImage(
                  upload(b, BufferUsageFlagBits::eTransferSrc), *out.image,
                  transfer, region(plane, i, width, height));
            };
            if (ds) {
              for (bool s : {false, true}) {
                Bytes plane(pixels * (s ? 1 : 4));
                frozen::splitDepthStencilRow(t.data[i].data(), plane.data(),
                                             pixels, s);
                copy(plane, s ? stencil : depth);
              }
            } else
              copy(t.data[i], color);
          }
          transition(cmd, out, aspect,
                     sampled ? readOnly
                     : ds    ? ImageLayout::eDepthStencilAttachmentOptimal
                             : ImageLayout::eColorAttachmentOptimal);
          return out;
        };

        std::array<Target, 5> targets;
        std::vector<RenderingAttachmentInfo> colors;
        std::vector<Format> formats;
        auto attachment = [](const Target &t) {
          return RenderingAttachmentInfo(
              *t.view, t.layout, ResolveModeFlagBits::eNone, {},
              ImageLayout::eUndefined, AttachmentLoadOp::eLoad,
              AttachmentStoreOp::eStore);
        };
        for (unsigned i = 0; i < 4; i++) {
          auto &rt = a.targets[i];
          require(rt.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
                      !rt.view.Texture2D.MipSlice,
                  "RTV");
          targets[i] = image(rt.before, rt.view.Format, false);
          colors.push_back(attachment(targets[i]));
          formats.push_back(formatOf(rt.view.Format));
        }
        targets[4] = image(a.depthBefore, a.dsv.Format, false);
        auto z = attachment(targets[4]);
        RenderingInfo info({}, {{0, 0}, {w, h}}, 1, 0, colors, &z, &z);

        // Reflected name correspondence for the two pinned modules. See
        // TRANSLATION.md.
        constexpr unsigned textures[] = {32, 40, 41, 42, 43, 44, 45,
                                         46, 47, 48, 60, 61, 62, 63};
        constexpr auto ub = DescriptorType::eUniformBuffer,
                       tex = DescriptorType::eSampledImage,
                       samp = DescriptorType::eSampler;
        constexpr auto vert = ShaderStageFlagBits::eVertex,
                       frag = ShaderStageFlagBits::eFragment;
        std::vector<DescriptorSetLayoutBinding> bindings = {
            {0, ub, 1, vert},
            {16, ub, 1, frag},
            {18, ub, 1, frag},
            {66, samp, 1, frag},
            {67, samp, 1, frag}};
        for (auto slot : textures)
          bindings.emplace_back(slot, tex, 1, frag);
        auto sl = d.createDescriptorSetLayoutUnique({{}, bindings});
        auto layout = d.createPipelineLayoutUnique({{}, *sl});
        std::array<DescriptorPoolSize, 3> sizes = {
            {{ub, 3}, {tex, 14}, {samp, 2}}};
        auto dp = d.createDescriptorPoolUnique({{}, 1, sizes});
        auto set = d.allocateDescriptorSets({*dp, *sl}).front();
        auto constant = [&](const frozen::Constant &c, unsigned slot,
                            unsigned binding, size_t size) {
          require(c.slot == slot && c.data.size() == size, "constant buffer");
          DescriptorBufferInfo bi(
              upload(c.data, BufferUsageFlagBits::eUniformBuffer), 0, size);
          d.updateDescriptorSets(
              WriteDescriptorSet(set, binding, 0, 1, ub, nullptr, &bi), {});
        };
        constant(a.vs.constants[0], 0, 0, 464);
        constant(a.ps.constants[0], 0, 16, 464);
        constant(a.ps.constants[1], 1, 18, 608);
        std::vector<Target> inputs;
        for (unsigned i = 0; i < 14; i++) {
          auto &r = a.ps.resources[i];
          require(r.slot == i &&
                      r.view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                      !r.view.Texture2D.MostDetailedMip &&
                      r.view.Texture2D.MipLevels == r.texture.desc.MipLevels,
                  "SRV");
          auto &t = inputs.emplace_back(image(r.texture, r.view.Format, true));
          DescriptorImageInfo ii({}, *t.view, readOnly);
          d.updateDescriptorSets(
              WriteDescriptorSet(set, textures[i], 0, 1, tex, &ii), {});
        }
        std::vector<UniqueSampler> samplers;
        for (unsigned i = 0; i < 2; i++) {
          auto &s = a.ps.samplers[i];
          require(s.slot == i, "sampler slot");
          auto &sampler = samplers.emplace_back(
              d.createSamplerUnique(opaque::sampler(s.desc)));
          DescriptorImageInfo ii(*sampler);
          d.updateDescriptorSets(
              WriteDescriptorSet(set, 66 + i, 0, 1, samp, &ii), {});
        }
        auto vs = shader(d, dir + "/vs.spv"), ps = shader(d, dir + "/ps.spv");
        std::array<PipelineShaderStageCreateInfo, 2> stages = {
            {{{}, vert, *vs, "main"}, {{}, frag, *ps, "main"}}};
        VertexInputBindingDescription binding(0, a.stride);
        std::vector<VertexInputAttributeDescription> attrs;
        auto attribute = [&](unsigned loc, unsigned i, const char *name,
                             unsigned dxgi, Format format) {
          const auto &e = a.elements.at(i);
          require(!std::strncmp(e.name, name, sizeof e.name) &&
                      !e.semanticIndex && e.format == dxgi && !e.slot &&
                      !e.classification && !e.step,
                  "vertex element");
          attrs.emplace_back(loc, 0, format, e.offset);
        };
        attribute(0, 1, "NORMAL", 28, Format::eR8G8B8A8Unorm);
        attribute(1, 2, "TANGENT", 28, Format::eR8G8B8A8Unorm);
        attribute(2, 3, "BINORMAL", 28, Format::eR8G8B8A8Unorm);
        attribute(3, 4, "TEXCOORD", 38, Format::eR16G16Sint);
        attribute(4, 0, "POSITION", 6, Format::eR32G32B32Sfloat);
        PipelineVertexInputStateCreateInfo vi({}, binding, attrs);
        PipelineInputAssemblyStateCreateInfo ia(
            {}, PrimitiveTopology::eTriangleList);
        auto view = opaque::viewport(a);
        auto sc = opaque::scissor(a);
        PipelineViewportStateCreateInfo vp({}, view, sc);
        auto rs = opaque::raster(a);
        auto ds = opaque::depth(a);
        auto blend = opaque::blend(a);
        PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy, blend);
        PipelineMultisampleStateCreateInfo ms({}, SampleCountFlagBits::e1);
        PipelineRenderingCreateInfo rendering(
            {}, formats, Format::eD24UnormS8Uint, Format::eD24UnormS8Uint);
        GraphicsPipelineCreateInfo pc({}, stages, &vi, &ia, nullptr, &vp, &rs,
                                      &ms, &ds, &cb, nullptr, *layout);
        pc.pNext = &rendering;
        auto pipeline = d.createGraphicsPipelineUnique({}, pc).value;
        auto vb = upload(a.vb, BufferUsageFlagBits::eVertexBuffer);
        auto ib = upload(a.ib, BufferUsageFlagBits::eIndexBuffer);
        DeviceSize offset = a.vbOffset;
        cmd.beginRendering(info);
        cmd.bindPipeline(PipelineBindPoint::eGraphics, *pipeline);
        cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0, set,
                               {});
        cmd.bindVertexBuffers(0, vb, offset);
        cmd.bindIndexBuffer(ib, a.ibOffset, IndexType::eUint16);
        if (!skip)
          cmd.drawIndexed(a.count, 1, a.start, a.base, 0);
        cmd.endRendering();
        std::array<Buffer, 6> reads;
        for (unsigned i = 0; i < 6; i++) {
          auto &t = targets[std::min(i, 4u)];
          if (i < 5)
            transition(cmd, t, i == 4 ? packed : ImageAspectFlags(color),
                       ImageLayout::eTransferSrcOptimal);
          reads[i] = buffer(pixels * (i == 0   ? 8
                                      : i == 5 ? 1
                                               : 4),
                            BufferUsageFlagBits::eTransferDst);
          cmd.copyImageToBuffer(*t.image, t.layout, *reads[i].buffer,
                                region(i < 4    ? color
                                       : i == 4 ? depth
                                                : stencil,
                                       0, w, h));
        }
        cmd.end();
        queue.submit(SubmitInfo({}, {}, cmd));
        queue.waitIdle();
        auto read = [&](unsigned i, size_t n) {
          Bytes data(n);
          std::memcpy(data.data(), d.mapMemory(*reads[i].memory, 0, n), n);
          d.unmapMemory(*reads[i].memory);
          return data;
        };
        size_t total = 0;
        for (unsigned i = 0; i < 5; i++) {
          const auto &before =
              (i == 4 ? a.depthBefore : a.targets[i].before).data.at(0);
          const auto &after =
              (i == 4 ? a.depthAfter : a.targets[i].after).data.at(0);
          size_t stride = i == 0 ? 8 : 4;
          require(before.size() == pixels * stride &&
                      after.size() == before.size(),
                  "reference size");
          auto data = read(i, before.size());
          if (i == 4) {
            auto s = read(5, pixels);
            for (size_t p = 0; p < pixels; p++)
              data[4 * p + 3] = s[p];
          }
          size_t changed = 0, bytes = 0, different = 0, outside = 0;
          for (size_t j = 0; j < data.size(); j += stride) {
            bool mismatch = false;
            for (size_t k = j; k < j + stride; k++)
              if (after[k] != data[k]) {
                ++bytes;
                mismatch = true;
              }
            changed +=
                std::memcmp(data.data() + j, before.data() + j, stride) != 0;
            different += mismatch;
            outside += mismatch && !std::memcmp(before.data() + j,
                                                after.data() + j, stride);
          }
          std::printf("output %u changed %zu differing pixels %zu mismatched "
                      "bytes %zu on unchanged pixels %zu\n",
                      i, changed, different, bytes, outside);
          total += bytes;
          if (!dump.empty()) {
            auto save = [&](const char *tag, const Bytes &b) {
              std::ofstream f(dump / (std::to_string(i) + tag),
                              std::ios::binary);
              f.exceptions(std::ios::failbit | std::ios::badbit);
              f.write(reinterpret_cast<const char *>(b.data()), b.size());
              f.close();
            };
            save(".vk", data);
            save(".ref", after);
            save(".initial", before);
          }
        }
        require(!total && !skip, "pixel comparison failed");
      });
}
} // namespace
int wmain(int argc, wchar_t **argv) {
  try {
    require(argc == 5,
            "usage: nativevk_opaque draw.bin shaderDir normal|skip|probe-bias dumpDir|-");
    std::wstring mode = argv[3];
    const bool bias = mode == L"probe-bias";
    require(mode == L"normal" || mode == L"skip" || bias, "bad mode");
    auto draw = frozen::read(argv[1]);
    if (bias) {
      auto &s = draw.ps.samplers.at(1);
      require(s.slot == 1 && s.desc.Filter == D3D11_FILTER_ANISOTROPIC &&
                  s.desc.MaxAnisotropy == 16 && s.desc.MipLODBias == -0.5f,
              "unexpected sampler for bias control");
      s.desc.MipLODBias = -0.75f;
      std::puts("Diagnostic only: s1 bias -0.75");
    }
    replay(draw, std::filesystem::path(argv[2]).string(),
           mode == L"skip", std::wstring(argv[4]) == L"-" ? L"" : argv[4]);
    require(!errors, "validation errors");
    std::puts(bias ? "PASS: bias control" : "PASS: exact opaque replay");
    return 0;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
  }
}

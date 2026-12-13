#include "frozen_image.h"
#include "linked_state.h"
namespace {
namespace fs = std::filesystem;
constexpr uint32_t w = 2560, h = 1440;
constexpr size_t bytes = size_t(w) * h * 8;
void save(const fs::path &path, const Bytes &data) {
  require(data.size() == bytes, "attachment extent");
  std::ofstream out(path, std::ios::binary);
  out.exceptions(std::ios::badbit | std::ios::failbit);
  out.write(reinterpret_cast<const char *>(data.data()), bytes);
  out.close();
}
void replay(const frozen::Draw &source, const frozen::Draw &lens,
            const fs::path &shaders, std::wstring mode, const fs::path &dump,
            const fs::path &probe) {
  require(source.frame == lens.frame && source.view == 0 && lens.view == 1 &&
              source.ordinal == UINT_MAX - 2 && lens.ordinal == UINT_MAX - 1 &&
              source.gs.code.empty() && !lens.gs.code.empty(),
          "linked identity");
  withDevice(
      "", true,
      [&](Device d, Queue queue, uint32_t family, auto allocate, auto buffer) {
        Target produced;
        size_t mismatches = 0;
        auto render = [&](const frozen::Draw &a, bool consumer) {
          const std::string name = consumer ? "lens" : "producer";
          auto dir = (shaders / name).string();
          require(a.targets.size() == 1 && !linked::hasDepth(a) &&
                      a.depthAfter.data.empty() && a.mask == ~0u &&
                      a.indexFormat == DXGI_FORMAT_R16_UINT &&
                      a.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                  "unsupported draw");
          auto &rt = a.targets.front();
          require(rt.view.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
                      rt.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
                      !rt.view.Texture2D.MipSlice,
                  "RTV");
          auto pool = d.createCommandPoolUnique({{}, family});
          auto cmd =
              d.allocateCommandBuffers({*pool, CommandBufferLevel::ePrimary, 1})
                  .front();
          cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
          std::vector<Buffer> uploads;
          auto upload = [&](const Bytes &data, BufferUsageFlags usage) {
            require(!data.empty(), "empty input");
            auto &b = uploads.emplace_back(buffer(data.size(), usage));
            std::memcpy(d.mapMemory(*b.memory, 0, data.size()), data.data(),
                        data.size());
            d.unmapMemory(*b.memory);
            return *b.buffer;
          };
          auto target = uploadImage(d, cmd, allocate, upload, w, h, rt.before,
                                    rt.view.Format, false, !consumer);
          constexpr auto ub = DescriptorType::eUniformBuffer,
                         tex = DescriptorType::eSampledImage,
                         samp = DescriptorType::eSampler;
          constexpr auto vert = ShaderStageFlagBits::eVertex,
                         geom = ShaderStageFlagBits::eGeometry,
                         frag = ShaderStageFlagBits::eFragment;
          // DXBC slots in ascending order, mapped by name in
          // linked_bindings.json.
          std::vector<unsigned> textures =
              consumer ? std::vector<unsigned>{32, 49, 56, 57, 60,
                                               61, 62, 63, 69, 70}
                       : std::vector<unsigned>{52, 53, 55, 56};
          std::vector<unsigned> constants =
              consumer ? std::vector<unsigned>{20, 16, 18}
                       : std::vector<unsigned>{20, 18};
          std::vector<unsigned> filters =
              consumer ? std::vector<unsigned>{64, 65, 67}
                       : std::vector<unsigned>{64};
          std::vector<DescriptorSetLayoutBinding> bindings;
          if (consumer) {
            bindings.emplace_back(0, ub, 1, vert);
            bindings.emplace_back(132, ub, 1, geom);
          }
          for (auto n : constants)
            bindings.emplace_back(n, ub, 1, frag);
          for (auto n : textures)
            bindings.emplace_back(n, tex, 1, frag);
          for (auto n : filters)
            bindings.emplace_back(n, samp, 1, frag);
          auto sl = d.createDescriptorSetLayoutUnique({{}, bindings});
          auto layout = d.createPipelineLayoutUnique({{}, *sl});
          std::array<DescriptorPoolSize, 3> sizes = {
              {{ub, 5}, {tex, 10}, {samp, 3}}};
          auto dp = d.createDescriptorPoolUnique({{}, 1, sizes});
          auto set = d.allocateDescriptorSets({*dp, *sl}).front();
          auto bindConstants = [&](const frozen::Stage &stage,
                                   const std::vector<unsigned> &slots) {
            require(stage.constants.size() == slots.size(), "uniform count");
            for (unsigned i = 0; i < slots.size(); ++i) {
              auto &c = stage.constants[i];
              require(c.slot == i, "uniform slot");
              DescriptorBufferInfo bi(
                  upload(c.data, BufferUsageFlagBits::eUniformBuffer), 0,
                  c.data.size());
              d.updateDescriptorSets(
                  WriteDescriptorSet(set, slots[i], 0, 1, ub, nullptr, &bi),
                  {});
            }
          };
          require(a.vs.resources.empty() && a.gs.resources.empty() &&
                      a.gs.samplers.empty() && a.vs.samplers.empty() &&
                      a.ps.resources.size() == textures.size() &&
                      a.ps.samplers.size() == filters.size(),
                  "resource count");
          bindConstants(a.vs, consumer ? std::vector<unsigned>{0}
                                       : std::vector<unsigned>{});
          bindConstants(a.gs, consumer ? std::vector<unsigned>{132}
                                       : std::vector<unsigned>{});
          bindConstants(a.ps, constants);
          std::vector<Target> inputs;
          for (unsigned i = 0; i < textures.size(); ++i) {
            auto &r = a.ps.resources[i];
            require(r.slot == i &&
                        r.view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                        !r.view.Texture2D.MostDetailedMip &&
                        r.view.Texture2D.MipLevels == r.texture.desc.MipLevels,
                    "SRV");
            ImageView view;
            if (consumer && i == 5 && mode != L"archived" && mode != L"probe") {
              const auto &prior = source.targets[0].after;
              require(prior.data == r.texture.data &&
                          r.view.Format == rt.view.Format &&
                          r.texture.desc.Format == rt.view.Format &&
                          r.texture.desc.Width == w &&
                          r.texture.desc.Height == h &&
                          r.texture.desc.MipLevels == 1 &&
                          r.texture.desc.ArraySize == 1 &&
                          r.texture.desc.SampleDesc.Count == 1,
                      "producer continuity");
              if (mode == L"poison") {
                transition(cmd, produced, color, transfer);
                cmd.clearColorImage(
                    *produced.image, transfer,
                    ClearColorValue(std::array<float, 4>{1, 0, 1, 1}),
                    ImageSubresourceRange(color, 0, 1, 0, 1));
              }
              transition(cmd, produced, color, readOnly);
              view = *produced.view;
            } else
              view = *inputs
                          .emplace_back(uploadImage(d, cmd, allocate, upload, w,
                                                    h, r.texture, r.view.Format,
                                                    true))
                          .view;
            DescriptorImageInfo ii({}, view, readOnly);
            d.updateDescriptorSets(
                WriteDescriptorSet(set, textures[i], 0, 1, tex, &ii), {});
          }
          std::vector<UniqueSampler> samplers;
          for (unsigned i = 0; i < filters.size(); ++i) {
            auto &s = a.ps.samplers[i];
            require(s.slot == i, "sampler slot");
            auto &sampler = samplers.emplace_back(
                d.createSamplerUnique(linked::sampler(s.desc)));
            DescriptorImageInfo ii(*sampler);
            d.updateDescriptorSets(
                WriteDescriptorSet(set, filters[i], 0, 1, samp, &ii), {});
          }
          auto vs = shader(d, dir + "/vs.spv");
          auto ps = shader(d, mode == L"probe" && probe != L"original"
                                  ? probe.string() : dir + "/ps.spv");
          UniqueShaderModule gs;
          std::vector<PipelineShaderStageCreateInfo> stages = {
              {{}, vert, *vs, "main"}, {{}, frag, *ps, "main"}};
          if (consumer) {
            gs = shader(d, dir + "/gs.spv");
            stages.emplace_back(PipelineShaderStageCreateFlags{}, geom, *gs,
                                "main");
          }

          auto state = linked::pipeline(
              a, consumer ? linked::Role::Lens : linked::Role::Producer);
          PipelineVertexInputStateCreateInfo vi({}, state.input.binding,
                                                state.input.attributes);
          PipelineInputAssemblyStateCreateInfo ia(
              {}, PrimitiveTopology::eTriangleList);
          auto view = state.viewport;
          auto sc = state.scissor;
          if (!consumer && mode == L"unclip")
            sc = Rect2D({0, 0}, {w, h});
          PipelineViewportStateCreateInfo vp({}, view, sc);
          auto rs = state.raster;
          auto blend = state.blend;
          if (mode == L"probe") blend.at(0).blendEnable = false;
          PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy,
                                               blend);
          PipelineMultisampleStateCreateInfo ms({}, SampleCountFlagBits::e1);
          auto format = formatOf(rt.view.Format);
          PipelineRenderingCreateInfo rendering({}, format);
          GraphicsPipelineCreateInfo pc({}, stages, &vi, &ia, nullptr, &vp, &rs,
                                        &ms, nullptr, &cb, nullptr, *layout);
          pc.pNext = &rendering;
          auto pipeline = d.createGraphicsPipelineUnique({}, pc).value;
          auto vb = upload(a.vb, BufferUsageFlagBits::eVertexBuffer);
          auto ib = upload(a.ib, BufferUsageFlagBits::eIndexBuffer);
          DeviceSize offset = a.vbOffset;
          RenderingAttachmentInfo output(
              *target.view, target.layout, ResolveModeFlagBits::eNone, {},
              ImageLayout::eUndefined, AttachmentLoadOp::eLoad,
              AttachmentStoreOp::eStore);
          cmd.beginRendering(RenderingInfo({}, {{0, 0}, {w, h}}, 1, 0, output));
          cmd.bindPipeline(PipelineBindPoint::eGraphics, *pipeline);
          cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0, set,
                                 {});
          cmd.bindVertexBuffers(0, vb, offset);
          cmd.bindIndexBuffer(ib, a.ibOffset, IndexType::eUint16);
          if (!consumer || mode != L"skip")
            cmd.drawIndexed(a.count, 1, a.start, a.base, 0);
          cmd.endRendering();
          auto read = buffer(bytes, BufferUsageFlagBits::eTransferDst);
          transition(cmd, target, color, ImageLayout::eTransferSrcOptimal);
          cmd.copyImageToBuffer(*target.image, target.layout, *read.buffer,
                                region(color, 0, w, h));
          cmd.end();
          queue.submit(SubmitInfo({}, {}, cmd));
          queue.waitIdle();
          Bytes actual(bytes);
          std::memcpy(actual.data(), d.mapMemory(*read.memory, 0, bytes),
                      bytes);
          d.unmapMemory(*read.memory);
          auto &before = rt.before.data.at(0);
          auto &after = rt.after.data.at(0);
          save(dump / (name + ".initial"), before);
          save(dump / (name + ".ref"), after);
          save(dump / (name + ".vk"), actual);
          size_t different = 0, changed = 0, outside = 0;
          for (size_t i = 0; i < bytes; ++i)
            different += actual[i] != after[i];
          for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; ++x) {
              auto i = (size_t(y) * w + x) * 8;
              if (std::memcmp(&actual[i], &before[i], 8)) {
                ++changed;
                auto &r = a.scissor;
                outside += a.raster.ScissorEnable &&
                           (int(x) < r.left || int(x) >= r.right ||
                            int(y) < r.top || int(y) >= r.bottom);
              }
            }
          std::printf(
              "%s changed %zu mismatched bytes %zu outside scissor %zu\n",
              name.c_str(), changed, different, outside);
          if (mode == L"probe") require(changed > 0, "empty lens diagnostic");
          mismatches += different + outside;
          if (!consumer)
            produced = std::move(target);
        };
        if (mode != L"probe") render(source, false);
        render(lens, true);
        if (mode != L"probe") require(!mismatches && mode == L"normal", "linked comparison failed");
      },
      true);
}
// Deferred-light producer draw: one triangle (producer vertex input, UINT_MAX
// ordinal on view 1), D24S8 attached with depth test ALWAYS / no depth write /
// stencil test and zero stencil write mask, so depth and stencil must come out
// bit-identical. PS slots: CB 20,16,18,19; SRV 49,52,53 (2D) and 60,61 (cubes,
// B8G8R8A8 / BC3); samplers 64,67 (translation-light/light/ps.json).
void light(const frozen::Draw &a, const fs::path &shaders, bool skip,
           const fs::path &dump) {
  require(a.view == 1 && a.ordinal == UINT_MAX && a.gs.code.empty() &&
              !a.vs.code.empty() && !a.ps.code.empty() && a.targets.size() == 1 &&
              linked::hasDepth(a) && a.dsv.Format == DXGI_FORMAT_D24_UNORM_S8_UINT &&
              a.dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D &&
              !a.dsv.Flags && !a.dsv.Texture2D.MipSlice &&
              a.mask == ~0u && a.indexFormat == DXGI_FORMAT_R16_UINT &&
              a.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
          "unsupported light draw");
  require(a.vs.constants.empty() && a.vs.resources.empty() &&
              a.vs.samplers.empty() && a.gs.constants.empty() &&
              a.gs.resources.empty() && a.gs.samplers.empty() &&
              a.ps.constants.size() == 4 && a.ps.resources.size() == 5 &&
              a.ps.samplers.size() == 2,
          "resource count");
  auto &rt = a.targets.front();
  require(rt.view.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
              rt.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
              !rt.view.Texture2D.MipSlice && rt.before.data.size() == 1 &&
              rt.after.data.size() == 1 && a.depthBefore.data.size() == 1 &&
              a.depthAfter.data.size() == 1 &&
              a.depthBefore.desc.Width == w && a.depthBefore.desc.Height == h,
          "light attachments");
  const size_t pixels = size_t(w) * h;
  const auto dir = (shaders / "light").string();
  withDevice(
      "", true,
      [&](Device d, Queue queue, uint32_t family, auto allocate, auto buffer) {
        auto pool = d.createCommandPoolUnique({{}, family});
        auto cmd =
            d.allocateCommandBuffers({*pool, CommandBufferLevel::ePrimary, 1})
                .front();
        cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
        std::vector<Buffer> uploads;
        auto upload = [&](const Bytes &data, BufferUsageFlags usage) {
          require(!data.empty(), "empty input");
          auto &b = uploads.emplace_back(buffer(data.size(), usage));
          std::memcpy(d.mapMemory(*b.memory, 0, data.size()), data.data(),
                      data.size());
          d.unmapMemory(*b.memory);
          return *b.buffer;
        };
        auto target = uploadImage(d, cmd, allocate, upload, w, h, rt.before,
                                  rt.view.Format, false);
        auto zbuf = uploadImage(d, cmd, allocate, upload, w, h, a.depthBefore,
                                a.dsv.Format, false);
        constexpr auto ub = DescriptorType::eUniformBuffer,
                       tex = DescriptorType::eSampledImage,
                       samp = DescriptorType::eSampler;
        constexpr auto vert = ShaderStageFlagBits::eVertex,
                       frag = ShaderStageFlagBits::eFragment;
        // D3D slot i -> binding, by name: $Globals, dynamic_transforms,
        // static_globals, dynamic_light / s_position, s_diffuse,
        // s_accumulator, env_s0, env_s1 / smp_nofilter, smp_base.
        const unsigned constants[] = {20, 16, 18, 19};
        const unsigned textures[] = {49, 52, 53, 60, 61};
        const unsigned filters[] = {64, 67};
        std::vector<DescriptorSetLayoutBinding> bindings;
        for (auto n : constants)
          bindings.emplace_back(n, ub, 1, frag);
        for (auto n : textures)
          bindings.emplace_back(n, tex, 1, frag);
        for (auto n : filters)
          bindings.emplace_back(n, samp, 1, frag);
        auto sl = d.createDescriptorSetLayoutUnique({{}, bindings});
        auto layout = d.createPipelineLayoutUnique({{}, *sl});
        std::array<DescriptorPoolSize, 3> sizes = {{{ub, 4}, {tex, 5}, {samp, 2}}};
        auto dp = d.createDescriptorPoolUnique({{}, 1, sizes});
        auto set = d.allocateDescriptorSets({*dp, *sl}).front();
        for (unsigned i = 0; i < 4; ++i) {
          auto &c = a.ps.constants[i];
          require(c.slot == i, "uniform slot");
          DescriptorBufferInfo bi(
              upload(c.data, BufferUsageFlagBits::eUniformBuffer), 0,
              c.data.size());
          d.updateDescriptorSets(
              WriteDescriptorSet(set, constants[i], 0, 1, ub, nullptr, &bi), {});
        }
        std::vector<Target> inputs;
        for (unsigned i = 0; i < 5; ++i) {
          auto &r = a.ps.resources[i];
          const bool cube = i >= 3;
          const auto &t = r.texture.desc;
          require(r.slot == i && r.view.Format == t.Format &&
                      (cube ? r.view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE &&
                                  !r.view.TextureCube.MostDetailedMip &&
                                  r.view.TextureCube.MipLevels == t.MipLevels &&
                                  t.ArraySize == 6 && t.Width == 32 &&
                                  t.Height == 32 &&
                                  (t.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE)
                            : r.view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                                  !r.view.Texture2D.MostDetailedMip &&
                                  r.view.Texture2D.MipLevels == t.MipLevels &&
                                  t.ArraySize == 1),
                  "SRV");
          require(!cube || (i == 3 ? t.Format == DXGI_FORMAT_B8G8R8A8_UNORM
                                   : t.Format == DXGI_FORMAT_BC3_UNORM),
                  "cube format");
          auto &in = inputs.emplace_back(uploadImage(
              d, cmd, allocate, upload, w, h, r.texture, r.view.Format, true));
          DescriptorImageInfo ii({}, *in.view, readOnly);
          d.updateDescriptorSets(
              WriteDescriptorSet(set, textures[i], 0, 1, tex, &ii), {});
        }
        std::vector<UniqueSampler> samplers;
        for (unsigned i = 0; i < 2; ++i) {
          auto &s = a.ps.samplers[i];
          require(s.slot == i, "sampler slot");
          auto &sampler = samplers.emplace_back(
              d.createSamplerUnique(linked::sampler(s.desc)));
          DescriptorImageInfo ii(*sampler);
          d.updateDescriptorSets(
              WriteDescriptorSet(set, filters[i], 0, 1, samp, &ii), {});
        }
        auto vs = shader(d, dir + "/vs.spv"), ps = shader(d, dir + "/ps.spv");
        std::vector<PipelineShaderStageCreateInfo> stages = {
            {{}, vert, *vs, "main"}, {{}, frag, *ps, "main"}};
        auto state = linked::pipeline(a, linked::Role::Producer);
        PipelineVertexInputStateCreateInfo vi({}, state.input.binding,
                                              state.input.attributes);
        PipelineInputAssemblyStateCreateInfo ia({}, PrimitiveTopology::eTriangleList);
        PipelineViewportStateCreateInfo vp({}, state.viewport, state.scissor);
        PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy,
                                             state.blend);
        PipelineMultisampleStateCreateInfo ms({}, SampleCountFlagBits::e1);
        auto format = formatOf(rt.view.Format);
        PipelineRenderingCreateInfo rendering({}, format, Format::eD24UnormS8Uint,
                                              Format::eD24UnormS8Uint);
        GraphicsPipelineCreateInfo pc({}, stages, &vi, &ia, nullptr, &vp,
                                      &state.raster, &ms, &state.depth, &cb,
                                      nullptr, *layout);
        pc.pNext = &rendering;
        auto pipeline = d.createGraphicsPipelineUnique({}, pc).value;
        auto vb = upload(a.vb, BufferUsageFlagBits::eVertexBuffer);
        auto ib = upload(a.ib, BufferUsageFlagBits::eIndexBuffer);
        DeviceSize offset = a.vbOffset;
        RenderingAttachmentInfo output(
            *target.view, target.layout, ResolveModeFlagBits::eNone, {},
            ImageLayout::eUndefined, AttachmentLoadOp::eLoad,
            AttachmentStoreOp::eStore);
        RenderingAttachmentInfo z(
            *zbuf.view, zbuf.layout, ResolveModeFlagBits::eNone, {},
            ImageLayout::eUndefined, AttachmentLoadOp::eLoad,
            AttachmentStoreOp::eStore);
        cmd.beginRendering(
            RenderingInfo({}, {{0, 0}, {w, h}}, 1, 0, output, &z, &z));
        cmd.bindPipeline(PipelineBindPoint::eGraphics, *pipeline);
        cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0, set, {});
        cmd.bindVertexBuffers(0, vb, offset);
        cmd.bindIndexBuffer(ib, a.ibOffset, IndexType::eUint16);
        if (!skip)
          cmd.drawIndexed(a.count, 1, a.start, a.base, 0);
        cmd.endRendering();
        auto readColor = buffer(bytes, BufferUsageFlagBits::eTransferDst);
        auto readDepth = buffer(pixels * 4, BufferUsageFlagBits::eTransferDst);
        auto readStencil = buffer(pixels, BufferUsageFlagBits::eTransferDst);
        transition(cmd, target, color, ImageLayout::eTransferSrcOptimal);
        cmd.copyImageToBuffer(*target.image, target.layout, *readColor.buffer,
                              region(color, 0, w, h));
        transition(cmd, zbuf, packed, ImageLayout::eTransferSrcOptimal);
        cmd.copyImageToBuffer(*zbuf.image, zbuf.layout, *readDepth.buffer,
                              region(depth, 0, w, h));
        cmd.copyImageToBuffer(*zbuf.image, zbuf.layout, *readStencil.buffer,
                              region(stencil, 0, w, h));
        cmd.end();
        queue.submit(SubmitInfo({}, {}, cmd));
        queue.waitIdle();
        auto read = [&](Buffer &b, size_t n) {
          Bytes out(n);
          std::memcpy(out.data(), d.mapMemory(*b.memory, 0, n), n);
          d.unmapMemory(*b.memory);
          return out;
        };
        Bytes actual = read(readColor, bytes), z24 = read(readDepth, pixels * 4);
        auto s8 = read(readStencil, pixels);
        for (size_t p = 0; p < pixels; ++p)
          z24[4 * p + 3] = s8[p];
        const auto &before = rt.before.data.at(0), &after = rt.after.data.at(0);
        require(before.size() == bytes && after.size() == bytes, "colour reference size");
        save(dump / "light.initial", before);
        save(dump / "light.ref", after);
        save(dump / "light.vk", actual);
        size_t different = 0, changed = 0, outside = 0;
        for (size_t i = 0; i < bytes; ++i)
          different += actual[i] != after[i];
        for (unsigned y = 0; y < h; ++y)
          for (unsigned x = 0; x < w; ++x) {
            auto i = (size_t(y) * w + x) * 8;
            if (std::memcmp(&actual[i], &before[i], 8)) {
              ++changed;
              auto &r = a.scissor;
              outside += a.raster.ScissorEnable &&
                         (int(x) < r.left || int(x) >= r.right ||
                          int(y) < r.top || int(y) >= r.bottom);
            }
          }
        std::printf("light changed %zu mismatched bytes %zu outside scissor %zu\n",
                    changed, different, outside);
        const auto &zb = a.depthBefore.data.at(0), &za = a.depthAfter.data.at(0);
        require(zb.size() == pixels * 4 && za.size() == zb.size(), "depth reference size");
        size_t zChanged = 0, zMismatch = 0;
        for (size_t p = 0; p < pixels; ++p) {
          zChanged += std::memcmp(&z24[4 * p], &zb[4 * p], 4) != 0;
          for (size_t k = 0; k < 4; ++k)
            zMismatch += z24[4 * p + k] != za[4 * p + k];
        }
        std::printf("depth: changed pixels %zu, mismatched bytes %zu\n", zChanged,
                    zMismatch);
        require(!zChanged && !zMismatch, "depth or stencil changed");
        require(!different && !outside && changed && !skip, "light comparison failed");
      },
      true);
}
} // namespace
int wmain(int argc, wchar_t **argv) {
  try {
    require(argc == 5 || argc == 6, "usage: nativevk_linked draw.bin shaderDir "
                       "normal|skip|poison|unclip|archived|bias|probe|light|light-skip dumpDir [probe.spv|original]");
    std::wstring mode = argv[3];
    if (mode == L"light" || mode == L"light-skip") {
      require(argc == 5, "light arguments");
      light(frozen::read(argv[1]), argv[2], mode == L"light-skip", argv[4]);
      require(!errors, "validation errors");
      std::puts("PASS: exact light replay");
      return 0;
    }
    require((mode == L"probe") == (argc == 6), "probe arguments");
    require(mode == L"probe" || mode == L"normal" || mode == L"skip" || mode == L"poison" ||
                mode == L"unclip" || mode == L"bias" || mode == L"archived",
            "mode");
    auto source = frozen::read((std::wstring(argv[1]) + L".source").c_str());
    auto lens = frozen::read(argv[1]);
    if (mode == L"bias") {
      auto &s = lens.ps.samplers.at(2);
      require(s.slot == 2 && s.desc.Filter == D3D11_FILTER_ANISOTROPIC &&
                  s.desc.MaxAnisotropy == 16 && s.desc.MipLODBias == -0.5f,
              "unknown lens sampler");
      s.desc.MipLODBias -= 0.25f;
    }
    replay(source, lens, argv[2], mode, argv[4], argc == 6 ? argv[5] : L"");
    require(!errors, "validation errors");
    std::puts(mode == L"probe" ? "Diagnostic only: archived lens without blend" : "PASS: exact linked replay");
    return 0;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
  }
}

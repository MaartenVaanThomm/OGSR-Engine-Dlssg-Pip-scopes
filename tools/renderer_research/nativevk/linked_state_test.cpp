// Usage: linked_state_test <producer draw.bin.source> <lens draw.bin>
// Author: Claude Sonnet 5.5.
#include "linked_state.h"
#include <iostream>
#include <stdexcept>

void check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
template <class F> void rejects(F f, const char *what) {
  try {
    f();
  } catch (const std::runtime_error &) {
    return;
  }
  throw std::runtime_error(std::string("accepted: ") + what);
}
int wmain(int argc, wchar_t **argv) {
  try {
    check(argc == 3, "expected producer and lens archive paths");
    auto p = frozen::read(argv[1]);
    auto l = frozen::read(argv[2]);
    auto pp = linked::pipeline(p, linked::Role::Producer);
    auto lp = linked::pipeline(l, linked::Role::Lens);

    // Producer: location 0 TEXCOORD0 @20, location 1 POSITIONT @0, COLOR0 unused.
    check(pp.input.binding.stride == 28 && pp.input.attributes.size() == 2 &&
              pp.input.attributes[0].location == 0 &&
              pp.input.attributes[0].offset == 20 &&
              pp.input.attributes[0].format == vk::Format::eR32G32Sfloat &&
              pp.input.attributes[1].location == 1 &&
              pp.input.attributes[1].offset == 0 &&
              pp.input.attributes[1].format == vk::Format::eR32G32B32A32Sfloat &&
              pp.input.unused.size() == 1 && pp.input.unused[0] == "COLOR0",
          "producer vertex input");
    check(pp.input.indexCount == 3 && pp.input.vertexCount == 3 &&
              pp.input.indexType == vk::IndexType::eUint16,
          "producer draw");
    check(!linked::hasDepth(p) && !pp.depth.depthTestEnable &&
              !pp.depth.depthWriteEnable && !pp.depth.stencilTestEnable,
          "producer depth off");
    check(pp.blend.size() == 1 && !pp.blend[0].blendEnable &&
              static_cast<VkColorComponentFlags>(pp.blend[0].colorWriteMask) == 15,
          "producer blend");
    check(pp.scissor.offset.x == 896 && pp.scissor.offset.y == 388 &&
              pp.scissor.extent.width == 762 && pp.scissor.extent.height == 667,
          "producer scissor");
    check(pp.viewport.y == 1440 && pp.viewport.height == -1440 &&
              pp.colour == vk::Format::eR16G16B16A16Sfloat &&
              pp.raster.cullMode == vk::CullModeFlagBits::eBack &&
              pp.raster.frontFace == vk::FrontFace::eClockwise,
          "producer fixed state");

    // Lens: 5 attributes, locations 0..4 in layout order.
    check(lp.input.binding.stride == 36 && lp.input.attributes.size() == 5 &&
              lp.input.unused.empty(),
          "lens vertex input");
    const uint32_t offsets[] = {0, 16, 20, 24, 28};
    for (uint32_t i = 0; i < 5; ++i)
      check(lp.input.attributes[i].location == i &&
                lp.input.attributes[i].offset == offsets[i],
            "lens attribute");
    check(lp.input.attributes[0].format == vk::Format::eR32G32B32A32Sfloat &&
              lp.input.attributes[1].format == vk::Format::eR8G8B8A8Unorm &&
              lp.input.attributes[4].format == vk::Format::eR32G32Sfloat,
          "lens formats");
    check(lp.input.indexCount == 180 && lp.input.vertexCount == 41, "lens draw");
    check(!lp.depth.depthTestEnable && !lp.depth.stencilTestEnable,
          "lens depth off");
    const auto &b = lp.blend.at(0);
    check(b.blendEnable && b.srcColorBlendFactor == vk::BlendFactor::eSrcAlpha &&
              b.dstColorBlendFactor == vk::BlendFactor::eOneMinusSrcAlpha &&
              b.colorBlendOp == vk::BlendOp::eAdd &&
              b.srcAlphaBlendFactor == vk::BlendFactor::eSrcAlpha &&
              b.dstAlphaBlendFactor == vk::BlendFactor::eOneMinusSrcAlpha &&
              b.alphaBlendOp == vk::BlendOp::eAdd &&
              static_cast<VkColorComponentFlags>(b.colorWriteMask) == 15,
          "lens blend");
    check(lp.scissor.extent.width == D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
              lp.viewport.maxDepth == 0.02f,
          "lens scissor/viewport");

    // Samplers and views of the lens draw.
    check(l.ps.samplers.size() == 3, "lens samplers");
    auto s1 = linked::sampler(l.ps.samplers[1].desc);
    check(s1.minFilter == vk::Filter::eLinear &&
              s1.mipmapMode == vk::SamplerMipmapMode::eNearest &&
              s1.addressModeU == vk::SamplerAddressMode::eClampToEdge,
          "filter 20 sampler");
    auto s2 = linked::sampler(l.ps.samplers[2].desc);
    check(s2.anisotropyEnable && s2.maxAnisotropy == 16 &&
              s2.addressModeU == vk::SamplerAddressMode::eRepeat,
          "aniso sampler");
    check(linked::sampler(p.ps.samplers[0].desc).minFilter == vk::Filter::eNearest,
          "point sampler");
    check(l.ps.resources.size() == 10, "lens resources");
    for (const auto &r : l.ps.resources)
      linked::view(r);
    auto v7 = linked::view(l.ps.resources[7]);
    check(v7.format == vk::Format::eBc3UnormBlock && v7.mipLevels == 10 &&
              v7.width == 512,
          "BC3 view");
    for (const auto &r : p.ps.resources)
      linked::view(r);

    // Negative controls.
    auto x = l;
    x.blend.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
    rejects([&] { linked::blend(x); }, "blend factor");
    x = l;
    x.blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_COLOR;
    rejects([&] { linked::blend(x); }, "colour factor in alpha");
    x = l;
    x.blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC1_ALPHA;
    rejects([&] { linked::blend(x); }, "dual source");
    x = l;
    x.blend.AlphaToCoverageEnable = TRUE;
    rejects([&] { linked::blend(x); }, "alpha to coverage");
    x = l;
    x.blend.RenderTarget[0].RenderTargetWriteMask = 31;
    rejects([&] { linked::blend(x); }, "write mask");
    x = l;
    x.blend.RenderTarget[0].BlendOp = static_cast<D3D11_BLEND_OP>(9);
    rejects([&] { linked::blend(x); }, "blend op");
    x = l;
    x.elements[1].format = DXGI_FORMAT_R8G8B8A8_UINT;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "uint format");
    x = l;
    x.elements.erase(x.elements.begin() + 4);
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "missing input");
    x = l;
    x.elements[1].offset = 36;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "offset");
    x = l;
    x.elements[0].slot = 1;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "slot");
    x = l;
    x.elements.push_back(x.elements[0]);
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "duplicate");
    x = l;
    x.elements[4].format = DXGI_FORMAT_R32_FLOAT;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "narrow");
    x = l;
    x.stride = 6;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "stride");
    x = l;
    x.base = -1;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "negative base");
    x = l;
    x.base = 41;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "base past end");
    x = l;
    x.count = 181;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "count");
    x = l;
    x.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "topology");
    x = l;
    x.ibOffset = 1;
    rejects([&] { linked::vertexInput(x, linked::Role::Lens); }, "ib align");
    rejects([&] { linked::pipeline(l, linked::Role::Producer); }, "gs role");
    rejects([&] { linked::pipeline(p, linked::Role::Lens); }, "role without gs");
    x = p;
    x.viewport.Width = 1280;
    rejects([&] { linked::pipeline(x, linked::Role::Producer); }, "viewport/target");
    x = l;
    x.ps.resources[7].view.Texture2D.MipLevels = 11;
    rejects([&] { linked::view(x.ps.resources[7]); }, "mip range");
    x = l;
    x.ps.resources[0].view.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    rejects([&] { linked::view(x.ps.resources[0]); }, "view format");
    x = p;
    x.dsv.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    check(linked::hasDepth(x), "depth detected");
    std::cout << "linked_state_test passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "linked_state_test failed: " << e.what() << '\n';
    return 1;
  }
}

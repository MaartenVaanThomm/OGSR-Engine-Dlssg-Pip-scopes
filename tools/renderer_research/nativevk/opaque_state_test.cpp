#include "opaque_state.h"
#include <iostream>
#include <stdexcept>

void check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
template <class F> void rejects(F f) {
  try {
    f();
  } catch (const std::runtime_error &) {
    return;
  }
  throw std::runtime_error("unsupported state accepted");
}
int wmain(int argc, wchar_t **argv) {
  try {
    check(argc == 2, "expected archive path");
    auto d = frozen::read(argv[1]);
    auto r = opaque::raster(d);
    check(r.polygonMode == vk::PolygonMode::eFill &&
              r.cullMode == vk::CullModeFlagBits::eBack &&
              r.frontFace == vk::FrontFace::eClockwise && !r.depthBiasEnable,
          "raster");
    auto z = opaque::depth(d);
    check(
        z.depthTestEnable && z.depthWriteEnable &&
            z.depthCompareOp == vk::CompareOp::eLessOrEqual &&
            z.stencilTestEnable && z.front.passOp == vk::StencilOp::eReplace &&
            z.front.compareOp == vk::CompareOp::eAlways &&
            z.front.compareMask == 255 && z.front.writeMask == 127 &&
            z.front.reference == 1 && z.back.passOp == vk::StencilOp::eReplace,
        "depth stencil");
    auto b = opaque::blend(d);
    check(b.size() == 4, "target count");
    for (auto a : b)
      check(!a.blendEnable &&
                static_cast<VkColorComponentFlags>(a.colorWriteMask) == 15,
            "blend");
    auto v = opaque::viewport(d);
    check(v.x == 0 && v.y == 1440 && v.width == 2560 && v.height == -1440 &&
              v.minDepth == 0 && v.maxDepth == 1,
          "viewport");
    auto s = opaque::scissor(d);
    check(s.offset.x == 0 && s.offset.y == 0 &&
              s.extent.width == D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION,
          "disabled scissor");
    check(d.ps.samplers.size() >= 2, "samplers missing");
    auto a = opaque::sampler(d.ps.samplers[0].desc);
    auto an = opaque::sampler(d.ps.samplers[1].desc);
    check(a.minFilter == vk::Filter::eLinear && !a.anisotropyEnable &&
              a.addressModeU == vk::SamplerAddressMode::eRepeat &&
              a.mipLodBias == -0.5f && a.minLod == 0,
          "linear sampler");
    check(an.anisotropyEnable && an.maxAnisotropy == 16 &&
              an.mipmapMode == vk::SamplerMipmapMode::eLinear,
          "anisotropic sampler");
    auto x = d;
    x.raster.ScissorEnable = TRUE;
    x.scissor = {3, 4, 13, 24};
    s = opaque::scissor(x);
    check(s.offset.x == 3 && s.offset.y == 4 && s.extent.width == 10 &&
              s.extent.height == 20,
          "enabled scissor");
    x.scissor.right = 2;
    rejects([&] { opaque::scissor(x); });
    x = d;
    x.blend.RenderTarget[0].BlendEnable = TRUE;
    rejects([&] { opaque::blend(x); });
    x = d;
    x.raster.FillMode = D3D11_FILL_WIREFRAME;
    rejects([&] { opaque::raster(x); });
    x = d;
    x.depth.FrontFace.StencilFunc = static_cast<D3D11_COMPARISON_FUNC>(0);
    rejects([&] { opaque::depth(x); });
    x = d;
    x.viewport.Height = 0;
    rejects([&] { opaque::viewport(x); });
    auto bad = d.ps.samplers[0].desc;
    bad.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    rejects([&] { opaque::sampler(bad); });
    std::cout << "opaque state archive and rejection checks passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

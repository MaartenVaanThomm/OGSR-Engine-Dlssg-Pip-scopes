#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../renderer_research/frozen/format.h"
#include <algorithm>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace {
void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}
void check(HRESULT hr, const std::string &message) {
  require(SUCCEEDED(hr), message + " (HRESULT " +
                             std::to_string(static_cast<unsigned long>(hr)) +
                             ")");
}
template <class T>
void slots(const std::vector<T> &values, UINT limit, const std::string &label) {
  std::set<UINT> seen;
  for (const auto &x : values)
    require(x.slot < limit && seen.insert(x.slot).second,
            label + ": invalid or duplicate slot " + std::to_string(x.slot));
}
template <class T>
const T &at(const std::vector<T> &values, UINT slot, const std::string &label) {
  auto it = std::find_if(values.begin(), values.end(),
                         [slot](const T &x) { return x.slot == slot; });
  require(it != values.end(), label + ": missing slot " + std::to_string(slot));
  return *it;
}
D3D_SRV_DIMENSION dimension(D3D11_SRV_DIMENSION d) {
  switch (d) {
  case D3D11_SRV_DIMENSION_TEXTURE2D:
    return D3D_SRV_DIMENSION_TEXTURE2D;
  case D3D11_SRV_DIMENSION_TEXTURE2DARRAY:
    return D3D_SRV_DIMENSION_TEXTURE2DARRAY;
  case D3D11_SRV_DIMENSION_TEXTURE2DMS:
    return D3D_SRV_DIMENSION_TEXTURE2DMS;
  case D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY:
    return D3D_SRV_DIMENSION_TEXTURE2DMSARRAY;
  case D3D11_SRV_DIMENSION_TEXTURECUBE:
    return D3D_SRV_DIMENSION_TEXTURECUBE;
  case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY:
    return D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
  default:
    throw std::runtime_error("unsupported captured SRV dimension");
  }
}
struct Shader {
  ComPtr<ID3D11ShaderReflection> reflection;
  D3D11_SHADER_DESC desc{};
};
Shader validate(const frozen::Stage &s, D3D11_SHADER_VERSION_TYPE expected,
                const char *stage) {
  std::string label(stage);
  require(!s.code.empty(), label + ": missing shader");
  Shader sh;
  check(D3DReflect(s.code.data(), s.code.size(), IID_PPV_ARGS(&sh.reflection)),
        label + ": D3DReflect");
  check(sh.reflection->GetDesc(&sh.desc), label + ": GetDesc");
  require(D3D11_SHVER_GET_TYPE(sh.desc.Version) == expected,
          label + ": wrong shader stage");
  slots(s.constants, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT,
        label + " constants");
  slots(s.resources, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,
        label + " resources");
  slots(s.samplers, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT, label + " samplers");
  for (UINT i = 0; i < sh.desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC b{};
    check(sh.reflection->GetResourceBindingDesc(i, &b), label + ": binding");
    require(b.Name && b.BindCount &&
                b.BindPoint <= UINT_MAX - (b.BindCount - 1),
            label + ": invalid binding");
    std::cout << label << " " << b.Name << " type=" << b.Type
              << " slot=" << b.BindPoint << " count=" << b.BindCount
              << " dimension=" << b.Dimension << '\n';
    for (UINT n = 0; n < b.BindCount; ++n) {
      UINT slot = b.BindPoint + n;
      if (b.Type == D3D_SIT_CBUFFER) {
        const auto &c = at(s.constants, slot, label + " constant");
        auto *cb = sh.reflection->GetConstantBufferByName(b.Name);
        D3D11_SHADER_BUFFER_DESC bd{};
        require(cb != nullptr, label + ": missing reflected constant buffer");
        check(cb->GetDesc(&bd), label + ": constant buffer descriptor");
        require(
            bd.Type == D3D_CT_CBUFFER && bd.Size && c.data.size() >= bd.Size &&
                c.data.size() <= D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16 &&
                c.data.size() % 16 == 0,
            label + ": constant buffer size mismatch");
        for (UINT v = 0; v < bd.Variables; ++v) {
          auto *var = cb->GetVariableByIndex(v);
          D3D11_SHADER_VARIABLE_DESC vd{};
          require(var != nullptr, label + ": missing reflected variable");
          check(var->GetDesc(&vd), label + ": variable descriptor");
          require(vd.Name && vd.Size && vd.StartOffset <= bd.Size &&
                      vd.Size <= bd.Size - vd.StartOffset &&
                      vd.StartOffset <= c.data.size() &&
                      vd.Size <= c.data.size() - vd.StartOffset,
                  label + ": variable outside constant buffer");
          std::cout << "  " << vd.Name << " offset=" << vd.StartOffset
                    << " size=" << vd.Size << '\n';
        }
      } else if (b.Type == D3D_SIT_TEXTURE) {
        const auto &r = at(s.resources, slot, label + " texture");
        require(dimension(r.view.ViewDimension) == b.Dimension,
                label + ": texture dimension mismatch at slot " +
                    std::to_string(slot));
        const auto &d = r.texture.desc;
        require(d.Width && d.Height && d.MipLevels && d.ArraySize &&
                    d.SampleDesc.Count &&
                    static_cast<size_t>(d.MipLevels) * d.ArraySize ==
                        r.texture.data.size() &&
                    std::all_of(r.texture.data.begin(), r.texture.data.end(),
                                [](const frozen::Bytes &data) {
                                  return !data.empty();
                                }),
                label + ": missing texture data");
      } else if (b.Type == D3D_SIT_SAMPLER) {
        (void)at(s.samplers, slot, label + " sampler");
      } else
        throw std::runtime_error(label +
                                 ": unsupported reflected binding type " +
                                 std::to_string(b.Type));
    }
  }
  return sh;
}
void linkage(const Shader &vs, const Shader &ps) {
  for (UINT i = 0; i < ps.desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC in{};
    check(ps.reflection->GetInputParameterDesc(i, &in), "PS input signature");
    // Rasterizer-generated system values other than position do not come from
    // VS.
    if (in.SystemValueType != D3D_NAME_UNDEFINED &&
        in.SystemValueType != D3D_NAME_POSITION)
      continue;
    bool found = false;
    for (UINT j = 0; j < vs.desc.OutputParameters; ++j) {
      D3D11_SIGNATURE_PARAMETER_DESC out{};
      check(vs.reflection->GetOutputParameterDesc(j, &out),
            "VS output signature");
      if (in.SemanticName && out.SemanticName &&
          _stricmp(in.SemanticName, out.SemanticName) == 0 &&
          in.SemanticIndex == out.SemanticIndex) {
        require(in.Register == out.Register &&
                    in.ComponentType == out.ComponentType &&
                    (in.Mask & out.Mask) == in.Mask &&
                    (in.ReadWriteMask & ~out.ReadWriteMask) == in.ReadWriteMask,
                std::string("linkage mismatch: ") + in.SemanticName);
        found = true;
        break;
      }
    }
    require(found, std::string("missing VS output for PS input: ") +
                       (in.SemanticName ? in.SemanticName : "<null>"));
  }
}
void fault(frozen::Draw &d, const std::wstring &name) {
  if (name == L"--fault-missing-texture") {
    require(!d.ps.resources.empty(), "no PS texture to remove");
    d.ps.resources.erase(d.ps.resources.begin());
  } else if (name == L"--fault-missing-sampler") {
    require(!d.ps.samplers.empty(), "no PS sampler to remove");
    d.ps.samplers.erase(d.ps.samplers.begin());
  } else if (name == L"--fault-missing-constant") {
    require(!d.vs.constants.empty(), "no VS constant to remove");
    d.vs.constants.erase(d.vs.constants.begin());
  } else if (name == L"--fault-short-constant") {
    require(!d.vs.constants.empty(), "no VS constant to shorten");
    d.vs.constants.front().data.resize(16);
  } else if (name == L"--fault-dimension") {
    require(!d.ps.resources.empty(), "no PS texture to alter");
    d.ps.resources.front().view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
  } else if (name == L"--fault-stage")
    d.vs.code = d.ps.code;
  else
    throw std::runtime_error("unknown fault option");
}
} // namespace
int wmain(int argc, wchar_t **argv) {
  if (argc < 2 || argc > 3) {
    std::wcerr << L"usage: vulkan_reflect <draw.bin> "
                  L"[--fault-missing-texture|--fault-missing-sampler|--fault-"
                  L"missing-constant|--fault-short-constant|--fault-dimension|-"
                  L"-fault-stage|--fault-linkage]\n";
    return 2;
  }
  try {
    auto draw = frozen::read(argv[1]);
    bool badLink = argc == 3 && std::wstring(argv[2]) == L"--fault-linkage";
    if (argc == 3 && !badLink)
      fault(draw, argv[2]);

    auto vs = validate(draw.vs, D3D11_SHVER_VERTEX_SHADER, "VS");
    auto ps = validate(draw.ps, D3D11_SHVER_PIXEL_SHADER, "PS");
    if (badLink)
      vs.desc.OutputParameters = 0;
    if (draw.gs.code.empty()) {
      require(draw.gs.constants.empty() && draw.gs.resources.empty() &&
                  draw.gs.samplers.empty(), "bindings without a geometry stage");
      linkage(vs, ps);
    } else {
      auto gs = validate(draw.gs, D3D11_SHVER_GEOMETRY_SHADER, "GS");
      linkage(vs, gs);
      linkage(gs, ps);
    }
    std::cout << "Reflection validation passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "Reflection validation failed: " << e.what() << '\n';
    return 1;
  }
}

#include "replay.h"
#include "../validation/dump.h"
#include <array>
#include <cstring>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
using namespace renderer_replay;
namespace {
void check(HRESULT hr, const char *what) {
  if (FAILED(hr))
    throw std::runtime_error(std::string(what) + " HRESULT " +
                             std::to_string(static_cast<unsigned long>(hr)));
}
struct Constants {
  Matrix world, view;
  float color[4];
  unsigned id;
  unsigned padding[3];
};
const char *shader = R"(
cbuffer Data : register(b0) { row_major float4x4 world; row_major float4x4 view; float4 color; uint id; };
float4 vs(float3 p : POSITION) : SV_Position { return mul(mul(float4(p,1), world), view); }
struct Output { float4 color : SV_Target0; uint id : SV_Target1; };
Output ps() { Output o; o.color=color; o.id=id; return o; }
)";
ComPtr<ID3DBlob> compile(const char *entry, const char *profile) {
  ComPtr<ID3DBlob> code, errors;
  HRESULT hr =
      D3DCompile(shader, std::strlen(shader), nullptr, nullptr, nullptr, entry,
                 profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
  if (FAILED(hr))
    throw std::runtime_error(
        errors ? static_cast<const char *>(errors->GetBufferPointer())
               : "shader compilation failed");
  return code;
}
struct Target {
  ComPtr<ID3D11Texture2D> texture, staging;
};
Target target(ID3D11Device *d, unsigned w, unsigned h, DXGI_FORMAT fmt,
              unsigned bind) {
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = w;
  desc.Height = h;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = fmt;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = bind;
  Target t;
  check(d->CreateTexture2D(&desc, nullptr, &t.texture), "CreateTexture2D");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  check(d->CreateTexture2D(&desc, nullptr, &t.staging),
        "Create staging texture");
  return t;
}
ComPtr<ID3D11Buffer> buffer(ID3D11Device *d, const void *data, unsigned size,
                            unsigned bind) {
  D3D11_BUFFER_DESC desc{};
  desc.ByteWidth = size;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = bind;
  D3D11_SUBRESOURCE_DATA init{};
  init.pSysMem = data;
  ComPtr<ID3D11Buffer> out;
  check(d->CreateBuffer(&desc, data ? &init : nullptr, &out), "CreateBuffer");
  return out;
}
void debug_errors(ID3D11InfoQueue *queue) {
  bool bad = false;
  for (UINT64 i = 0; i < queue->GetNumStoredMessagesAllowedByRetrievalFilter();
       ++i) {
    SIZE_T size = 0;
    check(queue->GetMessage(i, nullptr, &size), "GetMessage size");
    std::vector<char> bytes(size);
    auto *msg = reinterpret_cast<D3D11_MESSAGE *>(bytes.data());
    check(queue->GetMessage(i, msg, &size), "GetMessage");
    if (msg->Severity == D3D11_MESSAGE_SEVERITY_WARNING)
      std::cerr << "D3D11 debug warning: " << msg->pDescription << '\n';
    if (msg->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION ||
        msg->Severity == D3D11_MESSAGE_SEVERITY_ERROR) {
      std::cerr << "D3D11 debug error: " << msg->pDescription << '\n';
      bad = true;
    }
  }
  if (bad)
    throw std::runtime_error("D3D11 debug layer reported errors");
}
enum class Fault { none, skipped_draw, alias_main, debug_unavailable, debug_error };
void run(const Scene &scene, unsigned repeat, Fault fault, const std::string &dump) {
  ComPtr<ID3D11Device> d;
  ComPtr<ID3D11DeviceContext> c;
  D3D_FEATURE_LEVEL level{};
  // Simulate the same failure path as a missing Graphics Tools debug layer.
  HRESULT creation = fault == Fault::debug_unavailable ? DXGI_ERROR_SDK_COMPONENT_MISSING :
      D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                          D3D11_CREATE_DEVICE_DEBUG, nullptr, 0,
                          D3D11_SDK_VERSION, &d, &level, &c);
  check(creation, "Create debug WARP device");
  ComPtr<ID3D11InfoQueue> queue;
  check(d.As(&queue), "Query debug info queue");
  std::cout << "Adapter: D3D11 WARP; debug layer: enabled" << '\n';
  auto vsCode = compile("vs", "vs_5_0"), psCode = compile("ps", "ps_5_0");
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11PixelShader> ps;
  ComPtr<ID3D11InputLayout> layout;
  check(d->CreateVertexShader(vsCode->GetBufferPointer(),
                              vsCode->GetBufferSize(), nullptr, &vs),
        "CreateVertexShader");
  check(d->CreatePixelShader(psCode->GetBufferPointer(),
                             psCode->GetBufferSize(), nullptr, &ps),
        "CreatePixelShader");
  D3D11_INPUT_ELEMENT_DESC element{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,
                                   0,          0, D3D11_INPUT_PER_VERTEX_DATA,
                                   0};
  check(d->CreateInputLayout(&element, 1, vsCode->GetBufferPointer(),
                             vsCode->GetBufferSize(), &layout),
        "CreateInputLayout");
  auto vb = buffer(d.Get(), scene.vertices.data(),
                   static_cast<unsigned>(scene.vertices.size() * sizeof(Vec3)),
                   D3D11_BIND_VERTEX_BUFFER);
  auto ib = buffer(
      d.Get(), scene.indices.data(),
      static_cast<unsigned>(scene.indices.size() * sizeof(std::uint32_t)),
      D3D11_BIND_INDEX_BUFFER);
  auto cb =
      buffer(d.Get(), nullptr, sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
  auto mainColor = target(d.Get(), scene.width, scene.height,
                          DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  auto pipColor = target(d.Get(), scene.width, scene.height,
                         DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  auto id = target(d.Get(), scene.width, scene.height, DXGI_FORMAT_R32_UINT,
                   D3D11_BIND_RENDER_TARGET);
  auto depth = target(d.Get(), scene.width, scene.height,
                      DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11RenderTargetView> mainColorView, pipColorView, idView;
  ComPtr<ID3D11DepthStencilView> depthView;
  check(d->CreateRenderTargetView(mainColor.texture.Get(), nullptr,
                                  &mainColorView),
        "Create main color RTV");
  check(
      d->CreateRenderTargetView(pipColor.texture.Get(), nullptr, &pipColorView),
      "Create PiP color RTV");
  check(d->CreateRenderTargetView(id.texture.Get(), nullptr, &idView),
        "Create ID RTV");
  D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
  dv.Format = DXGI_FORMAT_D32_FLOAT;
  dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
  check(d->CreateDepthStencilView(depth.texture.Get(), &dv, &depthView),
        "Create DSV");
  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = TRUE;
  ComPtr<ID3D11RasterizerState> raster;
  check(d->CreateRasterizerState(&rd, &raster), "Create rasterizer");
  c->RSSetState(raster.Get());
  D3D11_DEPTH_STENCIL_DESC ds{};
  ds.DepthEnable = TRUE;
  ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
  ds.DepthFunc = D3D11_COMPARISON_LESS;
  ComPtr<ID3D11DepthStencilState> depthState;
  check(d->CreateDepthStencilState(&ds, &depthState), "Create depth state");
  c->OMSetDepthStencilState(depthState.Get(), 0);
  D3D11_VIEWPORT viewport{
      0, 0, static_cast<float>(scene.width), static_cast<float>(scene.height),
      0, 1};
  c->RSSetViewports(1, &viewport);
  UINT stride = sizeof(Vec3), offset = 0;
  ID3D11Buffer *v = vb.Get();
  c->IASetVertexBuffers(0, 1, &v, &stride, &offset);
  c->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R32_UINT, 0);
  c->IASetInputLayout(layout.Get());
  c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  c->VSSetShader(vs.Get(), nullptr, 0);
  ID3D11Buffer *constant = cb.Get();
  c->VSSetConstantBuffers(0, 1, &constant);
  c->PSSetConstantBuffers(0, 1, &constant);
  for (unsigned iteration = 0; iteration < repeat; ++iteration)
    for (const auto &frame : scene.frames) {
      auto result = renderer_replay::metadata(frame);
      std::vector<std::array<unsigned char, 4>> savedMain;
      for (size_t p = 0; p < frame.passes.size(); ++p) {
        const auto &pass = frame.passes[p];
        bool shadow = pass.kind == renderer_validation::Pass::shadow;
        if (pass.depth_target != "depth")
          throw std::runtime_error("unsupported depth target: " +
                                   pass.depth_target);
        Target *color = nullptr;
        ID3D11RenderTargetView *colorView = nullptr;
        if (shadow) {
          if (pass.color_target != "none" || pass.id_target != "none")
            throw std::runtime_error("shadow pass must be depth-only");
        } else {
          if (pass.id_target != "main_id")
            throw std::runtime_error("unsupported ID target: " +
                                     pass.id_target);
          if (pass.color_target == "main_color") {
            color = &mainColor;
            colorView = mainColorView.Get();
          } else if (pass.color_target == "pip_color") {
            color = fault == Fault::alias_main ? &mainColor : &pipColor;
            colorView = fault == Fault::alias_main ? mainColorView.Get() : pipColorView.Get();
          } else
            throw std::runtime_error("unsupported color target: " +
                                     pass.color_target);
        }
        float clear[4];
        for (unsigned j = 0; j < 4; ++j)
          clear[j] = pass.clear_color[j] / 255.0f;
        float clearId[4] = {static_cast<float>(pass.clear_id), 0, 0, 0};
        if (!shadow) {
          c->ClearRenderTargetView(colorView, clear);
          c->ClearRenderTargetView(idView.Get(), clearId);
        }
        c->ClearDepthStencilView(depthView.Get(), D3D11_CLEAR_DEPTH,
                                 pass.clear_depth, 0);
        ID3D11RenderTargetView *views[] = {colorView, idView.Get()};
        c->OMSetRenderTargets(shadow ? 0 : 2, shadow ? nullptr : views,
                              depthView.Get());
        c->PSSetShader(shadow ? nullptr : ps.Get(), nullptr, 0);
        for (const auto &draw : pass.draws) {
          result.passes[p].draws.push_back(draw.identity);
          if (draw.skipped) {
            result.passes[p].skipped.push_back(draw.identity);
            std::cout << "frame " << frame.number << " pass " << p << " skip "
                      << draw.identity << ": " << draw.fallback_reason << '\n';
            // The test fault executes the skipped main draw without changing metadata.
            if (fault != Fault::skipped_draw || pass.kind != renderer_validation::Pass::main)
              continue;
          }
          Constants data{};
          data.world = draw.current;
          data.view = pass.view;
          for (unsigned j = 0; j < 4; ++j)
            data.color[j] = draw.color[j] / 255.0f;
          data.id = draw.object_id;
          c->UpdateSubresource(cb.Get(), 0, nullptr, &data, 0, 0);
          c->DrawIndexed(draw.index_count, draw.first_index, draw.base_vertex);
        }
        c->OMSetRenderTargets(0, nullptr, nullptr);
        c->CopyResource(depth.staging.Get(), depth.texture.Get());
        if (!shadow) {
          c->CopyResource(color->staging.Get(), color->texture.Get());
          c->CopyResource(id.staging.Get(), id.texture.Get());
        }
        D3D11_MAPPED_SUBRESOURCE dm{}, cm{}, im{};
        check(c->Map(depth.staging.Get(), 0, D3D11_MAP_READ, 0, &dm),
              "Map depth");
        if (!shadow) {
          check(c->Map(color->staging.Get(), 0, D3D11_MAP_READ, 0, &cm),
                "Map color");
          check(c->Map(id.staging.Get(), 0, D3D11_MAP_READ, 0, &im), "Map ID");
        }
        auto &pixels = result.passes[p].image.pixels;
        pixels.resize(static_cast<size_t>(scene.width) * scene.height);
        for (unsigned y = 0; y < scene.height; ++y)
          for (unsigned x = 0; x < scene.width; ++x) {
            auto &pixel = pixels[static_cast<size_t>(y) * scene.width + x];
            std::memcpy(&pixel.depth,
                        static_cast<const char *>(dm.pData) + y * dm.RowPitch +
                            x * 4,
                        4);
            if (!shadow) {
              std::memcpy(pixel.color.data(),
                          static_cast<const char *>(cm.pData) +
                              y * cm.RowPitch + x * 4,
                          4);
              std::memcpy(&pixel.id,
                          static_cast<const char *>(im.pData) +
                              y * im.RowPitch + x * 4,
                          4);
            }
          }
        c->Unmap(depth.staging.Get(), 0);
        if (!shadow) {
          c->Unmap(color->staging.Get(), 0);
          c->Unmap(id.staging.Get(), 0);
        }
        if (pass.kind == renderer_validation::Pass::main) {
          savedMain.clear();
          for (const auto &pixel : pixels) savedMain.push_back(pixel.color);
        } else if (pass.kind == renderer_validation::Pass::pip) {
          if (savedMain.size() != pixels.size())
            throw std::runtime_error("PiP pass has no preceding main color snapshot");
          // Read the actual main texture after PiP, not its earlier staging copy.
          c->CopyResource(mainColor.staging.Get(), mainColor.texture.Get());
          D3D11_MAPPED_SUBRESOURCE mainMap{};
          check(c->Map(mainColor.staging.Get(), 0, D3D11_MAP_READ, 0, &mainMap), "Map preserved main color");
          size_t mismatch = savedMain.size();
          for (unsigned y = 0; y < scene.height && mismatch == savedMain.size(); ++y)
            for (unsigned x = 0; x < scene.width; ++x) {
              size_t index = static_cast<size_t>(y) * scene.width + x;
              const char *actual = static_cast<const char *>(mainMap.pData) + y * mainMap.RowPitch + x * 4;
              if (std::memcmp(actual, savedMain[index].data(), 4) != 0) { mismatch = index; break; }
            }
          c->Unmap(mainColor.staging.Get(), 0);
          if (mismatch != savedMain.size())
            throw std::runtime_error("frame " + std::to_string(frame.number) + " pass " + std::to_string(p) +
              ": main color changed after PiP at pixel (" + std::to_string(mismatch % scene.width) + "," +
              std::to_string(mismatch / scene.width) + ")");
        }
      }
      auto errors = renderer_validation::compare(result);
      for (const auto &e : errors)
        std::cerr << "frame " << frame.number << ": " << e << '\n';
      if (!errors.empty())
        throw std::runtime_error("validation mismatch");
      if (!dump.empty()) renderer_validation::dump_frame(result, dump);
    }
  c->ClearState();
  c->Flush();
#ifdef REFERENCE11_TEST_FAULTS
  if (fault == Fault::debug_error)
    check(queue->AddApplicationMessage(D3D11_MESSAGE_SEVERITY_ERROR, "injected reference11 error"), "Inject debug error");
#endif
  debug_errors(queue.Get());
  std::cout << "Validation passed for " << repeat << " repetitions\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    std::string fixture, dump;
    bool dump_requested = false;
    bool warp = false;
    Fault fault = Fault::none;
    unsigned repeat = 0;
    for (int i = 1; i < argc; ++i) {
      std::string arg = argv[i];
      if (arg == "--fixture" && i + 1 < argc)
        fixture = argv[++i];
      else if (arg == "--dump" && i + 1 < argc) {
        dump = argv[++i];
        dump_requested = true;
      } else if (arg == "--warp")
        warp = true;
#ifdef REFERENCE11_TEST_FAULTS
      else if (arg == "--test-fault" && i + 1 < argc) {
        std::string name = argv[++i];
        if (name == "skipped-draw") fault = Fault::skipped_draw;
        else if (name == "alias-main") fault = Fault::alias_main;
        else if (name == "debug-unavailable") fault = Fault::debug_unavailable;
        else if (name == "debug-error") fault = Fault::debug_error;
        else throw std::runtime_error("unknown test fault: " + name);
      }
#endif
      else if (arg == "--repeat" && i + 1 < argc) {
        auto s = std::string(argv[++i]);
        size_t n = 0;
        auto value = std::stoul(s, &n);
        if (n != s.size() || value == 0 || value > 100000)
          throw std::runtime_error("invalid repeat");
        repeat = static_cast<unsigned>(value);
      } else
        throw std::runtime_error(
            "usage: reference11_replay --fixture <path> --warp --repeat N [--dump <existing-directory>]");
    }
    if (fixture.empty() || !warp || !repeat || (dump_requested && dump.empty()))
      throw std::runtime_error(
          "usage: reference11_replay --fixture <path> --warp --repeat N [--dump <existing-directory>]");
    std::ifstream input(fixture);
    if (!input)
      throw std::runtime_error("cannot open fixture: " + fixture);
    run(renderer_replay::decode(renderer_fixture::read(input)), repeat, fault, dump);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

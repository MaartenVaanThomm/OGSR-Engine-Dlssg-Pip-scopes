#include "timestamp_collector.h"
#include <chrono>
#include <d3d11sdklayers.h>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
using namespace timestamp11;

static void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
static void marks(Collector &collector, ID3D11DeviceContext *context, ID3D11RenderTargetView *target,
                  Key) {
  for (unsigned i = 0; i < 8; ++i) {
    require(collector.mark(static_cast<Marker>(i)) == Result::Ready, "marker failed");
    if (i != 7)
      for (unsigned j = 0; j < 32; ++j) {
        float color[4] = {float(i) / 8, float(j) / 32, 0.25f, 1.0f};
        context->ClearRenderTargetView(target, color);
      }
  }
}
static void issue(Collector &collector, ID3D11DeviceContext *context, ID3D11RenderTargetView *target, Key key) {
  require(collector.begin(key) == Result::Ready, "begin failed");
  marks(collector, context, target, key);
}
static FrameSample drainFrame(Collector &collector, ID3D11DeviceContext *context) {
  context->Flush();
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (std::chrono::steady_clock::now() < deadline) {
    FrameSample sample{}; HRESULT error;
    auto result = collector.pollFrame(sample, error);
    if (result == Result::Ready) return sample;
    if (result == Result::Error) throw std::runtime_error("GetData failed: " + std::to_string(static_cast<unsigned long>(error)));
    require(result == Result::Pending, "invalid frame timestamps");
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  throw std::runtime_error("frame drain timed out");
}
static Sample drain(Collector &collector, ID3D11DeviceContext *context) {
  context->Flush(); // Explicit submission and bounded waiting belong to the harness, not the collector.
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (std::chrono::steady_clock::now() < deadline) {
    Sample sample;
    HRESULT error;
    auto result = collector.poll(sample, error);
    if (result == Result::Ready)
      return sample;
    if (result == Result::Error)
      throw std::runtime_error("GetData failed: " + std::to_string(static_cast<unsigned long>(error)));
    require(result == Result::Pending, "disjoint or invalid timestamps");
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  throw std::runtime_error("query drain timed out");
}
static std::string keyJson(Key key) {
  return "{\"frame\":" + std::to_string(key.frame) + ",\"view\":\"" +
         (key.view == View::Main ? "main" : "pip") + "\",\"invocation\":" + std::to_string(key.invocation) +
         "}";
}
static void output(const char *path, const FrameSample &frame, const Key *expected) {
  std::ofstream out(path, std::ios::binary);
  require(bool(out), "cannot open output");
  out << "{\"frequency_hz\":" << frame.views[0].frequency
      << ",\"disjoint\":false,\"dropped_records\":0,\"expected_views\":[";
  for (unsigned v = 0; v < frame.count; ++v) {
    if (v) out << ',';
    out << "{\"key\":" << keyJson(expected[v])
        << ",\"root\":{\"id\":\"Render\",\"children\":[{\"id\":\"Gbuffer\",\"children\":[]},{\"id\":\"gap\",\"children\":[]},{\"id\":\"lights\",\"children\":[]},{\"id\":\"combine\",\"children\":[]}]}}";
  }
  out << "],\"observed_views\":[";
  for (unsigned v = 0; v < frame.count; ++v) {
    if (v) out << ',';
    const auto &s = frame.views[v]; auto observed = keyJson(s.key);
    out << "{\"key\":" << observed << ",\"root\":{\"id\":\"Render\",\"key\":" << observed
        << ",\"status\":\"enabled\",\"start\":" << s.ticks[0] << ",\"end\":" << s.ticks[7] << ",\"children\":[";
    const char *names[] = {"Gbuffer", "gap", "lights", "combine"};
    const unsigned start[] = {1, 2, 3, 5}, end[] = {2, 3, 4, 6};
    for (int i = 0; i < 4; ++i) {
      if (i) out << ',';
      out << "{\"id\":\"" << names[i] << "\",\"key\":" << observed
          << ",\"status\":\"enabled\",\"start\":" << s.ticks[start[i]] << ",\"end\":" << s.ticks[end[i]] << ",\"children\":[]}";
    }
    out << "]}}";
  }
  out << "]}\n";
  out.close(); require(bool(out), "output write failed");
}
int main(int argc, char **argv) {
  try {
    require(argc == 1 || (argc == 3 && std::string(argv[1]) == "--output"),
            "usage: queries_warp [--output path]");
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_DEBUG, nullptr,
                                   0, D3D11_SDK_VERSION, &device, &level, &context);
    require(SUCCEEDED(hr), "WARP device creation failed (install Graphics Tools debug layer)");
    ComPtr<ID3D11InfoQueue> info;
    require(SUCCEEDED(device.As(&info)), "debug info queue unavailable");
    info->ClearStoredMessages();
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 256;
    desc.Height = 256;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) &&
                SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &target)),
            "render target creation failed");
    Collector test;
    require(SUCCEEDED(test.initialize(device.Get(), context.Get(), 2)), "collector initialization failed");
    Key a{11, View::Main, 3}, b{12, View::Pip, 7};
    issue(test, context.Get(), target.Get(), a);
    issue(test, context.Get(), target.Get(), b);
    require(test.begin({13, View::Main, 0}) == Result::Dropped && test.dropped() == 1,
            "overflow not recorded");
    auto first = drain(test, context.Get());
    auto second = drain(test, context.Get());
    require(first.key.frame == a.frame && first.key.view == a.view && first.key.invocation == a.invocation &&
                second.key.frame == b.frame && second.key.view == b.view &&
                second.key.invocation == b.invocation,
            "key preservation failed");
    for (uint64_t i = 0; i < 8; ++i) {
      Key k{100 + i, i % 2 ? View::Pip : View::Main, i};
      issue(test, context.Get(), target.Get(), k);
      auto s = drain(test, context.Get());
      require(s.key.frame == k.frame && s.key.view == k.view && s.key.invocation == k.invocation,
              "slot reuse failed");
    }
    Collector clean;
    require(SUCCEEDED(clean.initialize(device.Get(), context.Get(), 1)),
            "clean collector initialization failed");
    const Key expected[] = {{1000, View::Pip, 42}, {1000, View::Main, 91}};
    Key wrongFrame{1001, View::Main, 91}, wrongView{1000, View::Pip, 99};
    require(clean.beginFrame(expected[0], &wrongFrame) == Result::Invalid &&
            clean.beginFrame(expected[0], &wrongView) == Result::Invalid, "invalid keys accepted");
    require(clean.beginFrame(expected[0], &expected[1]) == Result::Ready, "pair begin failed");
    for (unsigned i = 0; i < 5; ++i) require(clean.mark(static_cast<Marker>(i)) == Result::Ready, "cancel marker failed");
    require(clean.cancelFrame() == Result::Ready && clean.cancelFrame() == Result::Misuse, "cancel failed");
    require(clean.beginFrame(expected[0], &expected[1]) == Result::Dropped, "cancelled slot reused early");
    context->Flush();
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
      FrameSample unused{}; HRESULT error;
      require(clean.pollFrame(unused, error) == Result::Pending, "cancel returned a sample");
      if (clean.beginFrame(expected[0], &expected[1]) == Result::Ready) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(clean.mark(Marker::RenderStart) == Result::Ready, "cancelled slot did not drain");
    for (unsigned i = 1; i < 8; ++i) {
      float color[4] = {float(i) / 8, 0.2f, 0.25f, 1.0f};
      for (unsigned j = 0; j < 32; ++j) context->ClearRenderTargetView(target.Get(), color);
      require(clean.mark(static_cast<Marker>(i)) == Result::Ready, "first view marker failed");
    }
    marks(clean, context.Get(), target.Get(), expected[1]);
    require(clean.beginFrame(expected[0], &expected[1]) == Result::Dropped, "paired overflow missed");
    Sample single{}; HRESULT error;
    require(clean.poll(single, error) == Result::Misuse, "single poll accepted pair");
    auto sample = drainFrame(clean, context.Get());
    require(sample.count == 2 && sample.views[0].key.invocation == 42 && sample.views[1].key.invocation == 91 &&
            sample.views[0].key.view == View::Pip && sample.views[1].key.view == View::Main,
            "paired keys lost");
    for (UINT64 i = 0; i < info->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
      SIZE_T size = 0;
      require(SUCCEEDED(info->GetMessage(i, nullptr, &size)), "info queue read failed");
      std::vector<unsigned char> bytes(size);
      auto message = reinterpret_cast<D3D11_MESSAGE *>(bytes.data());
      require(SUCCEEDED(info->GetMessage(i, message, &size)), "info queue read failed");
      if (message->Severity == D3D11_MESSAGE_SEVERITY_ERROR ||
          message->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION)
        throw std::runtime_error(message->pDescription);
    }
    if (argc == 3)
      output(argv[2], sample, expected);
    std::cout << "WARP timestamp validation passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

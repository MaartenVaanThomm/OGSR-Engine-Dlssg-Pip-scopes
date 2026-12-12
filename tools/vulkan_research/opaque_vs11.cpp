// Diagnostic only. Observe the pinned DXBC vertex transform before clipping.
#include "../renderer_research/frozen/format.h"
#include <string>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT hr) {
  if (FAILED(hr))
    throw std::runtime_error("D3D11 HRESULT " + std::to_string(hr));
}
void capture(const frozen::Draw &a, const wchar_t *path) {
  if (a.stride != 32 || a.count != 339 || !a.gs.code.empty() ||
      a.vs.constants.size() != 1 || a.vs.constants.front().slot != 0 ||
      a.indexFormat != DXGI_FORMAT_R16_UINT)
    throw std::runtime_error("unexpected draw");
  ComPtr<ID3D11Device> d;
  ComPtr<ID3D11DeviceContext> c;
  check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                          D3D11_CREATE_DEVICE_DEBUG, nullptr, 0,
                          D3D11_SDK_VERSION, &d, nullptr, &c));
  auto input = [&](const frozen::Bytes &data, UINT bind) {
    D3D11_BUFFER_DESC b{UINT(data.size()), D3D11_USAGE_IMMUTABLE, bind};
    D3D11_SUBRESOURCE_DATA init{data.data()};
    ComPtr<ID3D11Buffer> buffer;
    check(d->CreateBuffer(&b, &init, &buffer));
    return buffer;
  };
  auto vb = input(a.vb, D3D11_BIND_VERTEX_BUFFER),
       ib = input(a.ib, D3D11_BIND_INDEX_BUFFER),
       cb = input(a.vs.constants.front().data, D3D11_BIND_CONSTANT_BUFFER);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (auto &e : a.elements)
    elements.push_back({e.name, e.semanticIndex, DXGI_FORMAT(e.format), e.slot,
                        e.offset, D3D11_INPUT_CLASSIFICATION(e.classification),
                        e.step});
  ComPtr<ID3D11InputLayout> layout;
  auto &code = a.vs.code;
  check(d->CreateInputLayout(elements.data(), UINT(elements.size()),
                             code.data(), code.size(), &layout));
  ComPtr<ID3D11VertexShader> vs;
  check(d->CreateVertexShader(code.data(), code.size(), nullptr, &vs));
  D3D11_SO_DECLARATION_ENTRY decl[] = {{0, "TEXCOORD", 8, 0, 4, 0},
                                       {0, "TEXCOORD", 9, 0, 4, 0},
                                       {0, "SV_Position", 0, 0, 4, 0}};
  UINT stride = 48, offset = 0;
  ComPtr<ID3D11GeometryShader> so;
  check(d->CreateGeometryShaderWithStreamOutput(
      code.data(), code.size(), decl, 3, &stride, 1,
      D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &so));
  ComPtr<ID3D11Buffer> out, staging;
  D3D11_BUFFER_DESC desc{a.count * stride, D3D11_USAGE_DEFAULT,
                         D3D11_BIND_STREAM_OUTPUT};
  check(d->CreateBuffer(&desc, nullptr, &out));
  desc.BindFlags = 0;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  check(d->CreateBuffer(&desc, nullptr, &staging));
  c->IASetInputLayout(layout.Get());
  c->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &a.stride, &a.vbOffset);
  c->IASetIndexBuffer(ib.Get(), a.indexFormat, a.ibOffset);
  c->IASetPrimitiveTopology(a.topology);
  c->VSSetShader(vs.Get(), nullptr, 0);
  c->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
  c->GSSetShader(so.Get(), nullptr, 0);
  c->SOSetTargets(1, out.GetAddressOf(), &offset);
  c->DrawIndexed(a.count, a.start, a.base);
  c->SOSetTargets(0, nullptr, nullptr);
  c->CopyResource(staging.Get(), out.Get());
  D3D11_MAPPED_SUBRESOURCE map{};
  check(c->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map));
  frozen::Bytes result(desc.ByteWidth);
  memcpy(result.data(), map.pData, result.size());
  c->Unmap(staging.Get(), 0);
  std::ofstream file(path, std::ios::binary);
  file.exceptions(std::ios::badbit | std::ios::failbit);
  auto write = [&](const void *p, size_t n) {
    file.write(static_cast<const char *>(p), n);
  };
  auto &constants = a.vs.constants.front().data;
  if (constants.size() != 464)
    throw std::runtime_error("unexpected constants");
  write(constants.data(), constants.size());
  for (UINT i = 0; i < a.count; i++) {
    unsigned short ix;
    size_t p = a.ibOffset + 2ull * (a.start + i);
    if (p + 2 > a.ib.size())
      throw std::runtime_error("index bounds");
    memcpy(&ix, a.ib.data() + p, 2);
    size_t start = a.vbOffset + size_t(ix + a.base) * a.stride;
    if (start >= a.vb.size() || a.vb.size() - start < 12)
      throw std::runtime_error("vertex bounds");
    write(a.vb.data() + start, 12);
  }
  write(result.data(), result.size());
  file.close();
}
} // namespace
int wmain(int argc, wchar_t **argv) {
  try {
    if (argc != 3)
      throw std::runtime_error("usage: opaque_vs11 draw.bin output.bin");
    capture(frozen::read(argv[1]), argv[2]);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

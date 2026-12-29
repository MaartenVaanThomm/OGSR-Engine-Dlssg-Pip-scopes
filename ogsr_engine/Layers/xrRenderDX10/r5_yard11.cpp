// Reference rasterization for the self-contained yard. The game and yard
// never interleave draws. All state used below is local to the yard.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "r5_yard.h"
#include "../../Include/r5_shader.h"

namespace r5 {
namespace {
using Microsoft::WRL::ComPtr;
struct Scene11 {
    ComPtr<ID3D11Buffer> vb, ib, camera;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11DepthStencilState> state;
    ComPtr<ID3D11RasterizerState> raster;
    UINT count = 0;
} s;
#define YARD_CHECK(expr) do { HRESULT result = (expr); if (FAILED(result)) return result; } while (0)
HRESULT init(ID3D11Device* device, UINT w, UINT h)
{
    auto mesh = yard::build();
    if (mesh.vertices.empty() || mesh.indices.empty()) return E_INVALIDARG;
    auto buffer = [&](UINT bind, UINT bytes, const void* src, ID3D11Buffer** out) {
        D3D11_BUFFER_DESC b{};
        b.Usage = src ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
        b.BindFlags = bind;
        b.ByteWidth = bytes;
        D3D11_SUBRESOURCE_DATA data{src};
        return device->CreateBuffer(&b, src ? &data : nullptr, out);
    };
    YARD_CHECK(buffer(D3D11_BIND_VERTEX_BUFFER, UINT(mesh.vertices.size()*sizeof(yard::Vertex)), mesh.vertices.data(), &s.vb));
    YARD_CHECK(buffer(D3D11_BIND_INDEX_BUFFER, UINT(mesh.indices.size()*4), mesh.indices.data(), &s.ib));
    YARD_CHECK(buffer(D3D11_BIND_CONSTANT_BUFFER, 80, nullptr, &s.camera));
    ComPtr<ID3DBlob> v,p;
    YARD_CHECK(r5_shader::compile(yard::shader,sizeof(yard::shader)-1,nullptr,nullptr,nullptr,"VSMain","vs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&v,nullptr));
    YARD_CHECK(r5_shader::compile(yard::shader,sizeof(yard::shader)-1,nullptr,nullptr,nullptr,"PSMain","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&p,nullptr));
    YARD_CHECK(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&s.vs));
    YARD_CHECK(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&s.ps));
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0}};
    YARD_CHECK(device->CreateInputLayout(elements,3,v->GetBufferPointer(),v->GetBufferSize(),&s.layout));
    D3D11_TEXTURE2D_DESC t{};
    t.Width=w; t.Height=h; t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
    t.Format=DXGI_FORMAT_D32_FLOAT; t.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depth;
    YARD_CHECK(device->CreateTexture2D(&t,nullptr,&depth));
    YARD_CHECK(device->CreateDepthStencilView(depth.Get(),nullptr,&s.depth));
    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthEnable=TRUE; ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; ds.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
    YARD_CHECK(device->CreateDepthStencilState(&ds,&s.state));
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode=D3D11_FILL_SOLID; rs.CullMode=D3D11_CULL_NONE; rs.DepthClipEnable=TRUE;
    YARD_CHECK(device->CreateRasterizerState(&rs,&s.raster));
    s.count=UINT(mesh.indices.size());
    return S_OK;
}
}
void resetYard11() { s = {}; }

HRESULT yard11(ID3D11Device* d, ID3D11DeviceContext* c, IDXGISwapChain* chain, UINT frame)
try {
    ComPtr<ID3D11Texture2D> back;
    YARD_CHECK(chain->GetBuffer(0,IID_PPV_ARGS(&back)));
    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    const UINT w=desc.Width,h=desc.Height;
    if (!s.count) {
        c->ClearState();
        YARD_CHECK(init(d,w,h));
    }
    ComPtr<ID3D11RenderTargetView> target;
    YARD_CHECK(d->CreateRenderTargetView(back.Get(),nullptr,&target));
    const auto vp=yard::camera(frame,float(w),float(h));
    c->UpdateSubresource(s.camera.Get(),0,nullptr,vp.data(),0,0);
    c->OMSetRenderTargets(1,target.GetAddressOf(),s.depth.Get());
    c->OMSetDepthStencilState(s.state.Get(),0);
    const float colour[]={.65f,.73f,.78f,1};
    c->ClearRenderTargetView(target.Get(),colour);
    c->ClearDepthStencilView(s.depth.Get(),D3D11_CLEAR_DEPTH,1,0);
    const D3D11_VIEWPORT viewport={0,0,float(w),float(h),0,1};
    c->RSSetViewports(1,&viewport);
    c->RSSetState(s.raster.Get());
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->IASetInputLayout(s.layout.Get());
    const UINT stride=sizeof(yard::Vertex), offset=0;
    c->IASetVertexBuffers(0,1,s.vb.GetAddressOf(),&stride,&offset);
    c->IASetIndexBuffer(s.ib.Get(),DXGI_FORMAT_R32_UINT,0);
    c->VSSetShader(s.vs.Get(),nullptr,0);
    c->VSSetConstantBuffers(0,1,s.camera.GetAddressOf());
    c->PSSetShader(s.ps.Get(),nullptr,0);
    c->DrawIndexed(s.count,0,0);
    c->OMSetRenderTargets(0,nullptr,nullptr);
    return S_OK;
} catch (...) { return E_FAIL; }
}

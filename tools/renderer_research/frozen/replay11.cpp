#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "format.h"
#include "history.h"
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <climits>
#include <cstdint>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
using Microsoft::WRL::ComPtr;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void check(HRESULT hr, const char* message) { if (FAILED(hr)) throw std::runtime_error(std::string(message) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr))); }
struct Layout { size_t row, rows, unit; bool bc; };
Layout layout(DXGI_FORMAT f, UINT w, UINT h) {
    size_t bytes = 0; bool bc = false;
    switch (f) {
    case DXGI_FORMAT_BC1_TYPELESS: case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_TYPELESS: case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM: bytes=8; bc=true; break;
    case DXGI_FORMAT_BC2_TYPELESS: case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_TYPELESS: case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_TYPELESS: case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB: bytes=16; bc=true; break;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: bytes=16; break;
    case DXGI_FORMAT_R32G32B32_TYPELESS: case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT: bytes=12; break;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R32G32_TYPELESS: case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: bytes=8; break;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_R16G16_TYPELESS: case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT:
    case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: case DXGI_FORMAT_R9G9B9E5_SHAREDEXP: bytes=4; break;
    case DXGI_FORMAT_R8G8_TYPELESS: case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_SINT:
    case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_D16_UNORM: case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R16_SINT:
    case DXGI_FORMAT_B5G6R5_UNORM: case DXGI_FORMAT_B5G5R5A1_UNORM: case DXGI_FORMAT_B4G4R4A4_UNORM: bytes=2; break;
    case DXGI_FORMAT_R8_TYPELESS: case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_SINT: case DXGI_FORMAT_A8_UNORM: bytes=1; break;
    default: throw std::runtime_error("unsupported texture format");
    }
    size_t columns = bc ? (static_cast<size_t>(w)+3)/4 : w;
    size_t rows = bc ? (static_cast<size_t>(h)+3)/4 : h;
    require(columns <= UINT_MAX / bytes && rows <= SIZE_MAX / (columns*bytes), "texture size overflow");
    return {columns*bytes, rows, bytes, bc};
}
void validate(const frozen::Texture& t) {
    auto& d=t.desc;
    require(d.Width && d.Height && d.MipLevels && d.MipLevels <= 32 && d.ArraySize && d.SampleDesc.Count==1 && d.SampleDesc.Quality==0, "invalid or multisampled texture");
    require(static_cast<size_t>(d.MipLevels)*d.ArraySize == t.data.size(), "texture subresource count mismatch");
    for (UINT a=0; a<d.ArraySize; ++a) for (UINT m=0; m<d.MipLevels; ++m) {
        auto l=layout(d.Format, std::max(1u,d.Width>>m), std::max(1u,d.Height>>m));
        require(t.data[static_cast<size_t>(a)*d.MipLevels+m].size()==l.row*l.rows, "texture data length mismatch");
    }
}
ComPtr<ID3D11Texture2D> texture(ID3D11Device* d, const frozen::Texture& t, UINT bind) {
    validate(t); auto desc=t.desc;
    desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=bind; desc.CPUAccessFlags=0;
    desc.MiscFlags &= D3D11_RESOURCE_MISC_TEXTURECUBE;
    std::vector<D3D11_SUBRESOURCE_DATA> init(t.data.size());
    for (UINT a=0; a<desc.ArraySize; ++a) for (UINT m=0; m<desc.MipLevels; ++m) {
        size_t i=static_cast<size_t>(a)*desc.MipLevels+m;
        auto l=layout(desc.Format,std::max(1u,desc.Width>>m),std::max(1u,desc.Height>>m));
        init[i].pSysMem=t.data[i].data(); init[i].SysMemPitch=static_cast<UINT>(l.row);
    }
    ComPtr<ID3D11Texture2D> out; check(d->CreateTexture2D(&desc,init.data(),&out),"CreateTexture2D"); return out;
}
ComPtr<ID3D11Buffer> buffer(ID3D11Device* d, const frozen::Bytes& bytes, UINT bind) {
    require(!bytes.empty() && bytes.size()<=UINT_MAX, "invalid buffer length");
    if (bind==D3D11_BIND_CONSTANT_BUFFER) require(bytes.size()%16==0 && bytes.size()<=D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT*16, "invalid constant buffer length");
    D3D11_BUFFER_DESC desc{}; desc.ByteWidth=static_cast<UINT>(bytes.size()); desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=bind;
    D3D11_SUBRESOURCE_DATA init{}; init.pSysMem=bytes.data(); ComPtr<ID3D11Buffer> out;
    check(d->CreateBuffer(&desc,&init,&out),"CreateBuffer"); return out;
}
void stage(ID3D11Device* d, ID3D11DeviceContext* c, const frozen::Stage& s, int which) {
    for (const auto& x:s.constants) { require(x.slot<D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT,"constant slot out of range"); auto b=buffer(d,x.data,D3D11_BIND_CONSTANT_BUFFER); ID3D11Buffer* p=b.Get(); if(which==0)c->VSSetConstantBuffers(x.slot,1,&p); else if(which==1)c->PSSetConstantBuffers(x.slot,1,&p); else c->GSSetConstantBuffers(x.slot,1,&p); }
    for (const auto& x:s.resources) { require(x.slot<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,"resource slot out of range"); auto t=texture(d,x.texture,D3D11_BIND_SHADER_RESOURCE); ComPtr<ID3D11ShaderResourceView> v; check(d->CreateShaderResourceView(t.Get(),&x.view,&v),"CreateShaderResourceView"); ID3D11ShaderResourceView* p=v.Get(); if(which==0)c->VSSetShaderResources(x.slot,1,&p); else if(which==1)c->PSSetShaderResources(x.slot,1,&p); else c->GSSetShaderResources(x.slot,1,&p); }
    for (const auto& x:s.samplers) { require(x.slot<D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT,"sampler slot out of range"); ComPtr<ID3D11SamplerState> v; check(d->CreateSamplerState(&x.desc,&v),"CreateSamplerState"); ID3D11SamplerState* p=v.Get(); if(which==0)c->VSSetSamplers(x.slot,1,&p); else if(which==1)c->PSSetSamplers(x.slot,1,&p); else c->GSSetSamplers(x.slot,1,&p); }
}
struct Counts { size_t changed=0, mismatch=0; };
Counts compare(ID3D11Device* d, ID3D11DeviceContext* c, ID3D11Texture2D* source, const frozen::Texture& before, const frozen::Texture& after, frozen::Texture* capture = nullptr) {
    validate(before); validate(after);
    auto a=before.desc, b=after.desc;
    require(a.Width==b.Width && a.Height==b.Height && a.MipLevels==b.MipLevels && a.ArraySize==b.ArraySize && a.Format==b.Format && a.SampleDesc.Count==b.SampleDesc.Count && a.SampleDesc.Quality==b.SampleDesc.Quality, "output descriptors differ");
    a.Usage=D3D11_USAGE_STAGING; a.BindFlags=0; a.CPUAccessFlags=D3D11_CPU_ACCESS_READ; a.MiscFlags=0;
    ComPtr<ID3D11Texture2D> staging; check(d->CreateTexture2D(&a,nullptr,&staging),"Create staging texture"); c->CopyResource(staging.Get(),source);
    Counts counts;
    for(UINT slice=0;slice<a.ArraySize;++slice) for(UINT mip=0;mip<a.MipLevels;++mip) {
        UINT i=D3D11CalcSubresource(mip,slice,a.MipLevels); auto l=layout(a.Format,std::max(1u,a.Width>>mip),std::max(1u,a.Height>>mip));
        require(!l.bc, "block-compressed output cannot be counted as pixels");
        D3D11_MAPPED_SUBRESOURCE map{}; check(c->Map(staging.Get(),i,D3D11_MAP_READ,0,&map),"Map output");
        if (map.RowPitch<l.row) { c->Unmap(staging.Get(),i); throw std::runtime_error("mapped row too short"); }
        for(size_t y=0;y<l.rows;++y) { auto p=static_cast<const unsigned char*>(map.pData)+y*map.RowPitch; auto initial=before.data[i].data()+y*l.row; auto expected=after.data[i].data()+y*l.row;
            if (capture) std::memcpy(capture->data[i].data()+y*l.row,p,l.row);
            for(size_t x=0;x<l.row;x+=l.unit) { if(std::memcmp(p+x,initial+x,l.unit)) ++counts.changed; for(size_t k=0;k<l.unit;++k) if(p[x+k]!=expected[x+k]) ++counts.mismatch; }
        }
        c->Unmap(staging.Get(),i);
    }
    return counts;
}
void debug(ID3D11InfoQueue* q) {
    bool bad=false; for(UINT64 i=0;i<q->GetNumStoredMessagesAllowedByRetrievalFilter();++i) { SIZE_T n=0; check(q->GetMessage(i,nullptr,&n),"GetMessage size"); std::vector<char> storage(n); auto m=reinterpret_cast<D3D11_MESSAGE*>(storage.data()); check(q->GetMessage(i,m,&n),"GetMessage"); if(m->Severity==D3D11_MESSAGE_SEVERITY_CORRUPTION || m->Severity==D3D11_MESSAGE_SEVERITY_ERROR) { std::cerr << "D3D11 error: " << m->pDescription << '\n'; bad=true; } }
    require(!bad,"D3D11 debug errors");
}
void run(const frozen::Draw& draw, bool skip, ID3D11Device* d, ID3D11DeviceContext* c, frozen::Draw* diagnostic = nullptr) {
    require(!draw.vs.code.empty() && !draw.ps.code.empty(),"missing required shader");
    require(draw.targets.size()<=D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,"too many render targets");
    require(draw.elements.size()<=D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT,"too many input elements");
    require(draw.indexFormat==DXGI_FORMAT_R16_UINT || draw.indexFormat==DXGI_FORMAT_R32_UINT,"invalid index format");
    size_t indexSize=draw.indexFormat==DXGI_FORMAT_R16_UINT?2:4;
    require(draw.ibOffset<=draw.ib.size() && static_cast<size_t>(draw.start)<= (draw.ib.size()-draw.ibOffset)/indexSize && static_cast<size_t>(draw.count)<= (draw.ib.size()-draw.ibOffset)/indexSize-draw.start,"index buffer too short");
    require(draw.vbOffset<draw.vb.size() && draw.stride>0,"invalid vertex buffer");
    auto vb=buffer(d,draw.vb,D3D11_BIND_VERTEX_BUFFER), ib=buffer(d,draw.ib,D3D11_BIND_INDEX_BUFFER);
    ID3D11Buffer* vbp=vb.Get(); c->IASetVertexBuffers(0,1,&vbp,&draw.stride,&draw.vbOffset); c->IASetIndexBuffer(ib.Get(),draw.indexFormat,draw.ibOffset); c->IASetPrimitiveTopology(draw.topology);
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements; for(const auto& e:draw.elements) { require(std::memchr(e.name,0,sizeof(e.name))!=nullptr,"unterminated semantic name"); require(e.slot==0,"only vertex buffer slot zero is captured"); elements.push_back({e.name,e.semanticIndex,static_cast<DXGI_FORMAT>(e.format),e.slot,e.offset,static_cast<D3D11_INPUT_CLASSIFICATION>(e.classification),e.step}); }
    ComPtr<ID3D11InputLayout> il; if(!elements.empty()) { check(d->CreateInputLayout(elements.data(),static_cast<UINT>(elements.size()),draw.vs.code.data(),draw.vs.code.size(),&il),"CreateInputLayout"); c->IASetInputLayout(il.Get()); }
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11GeometryShader> gs;
    check(d->CreateVertexShader(draw.vs.code.data(),draw.vs.code.size(),nullptr,&vs),"CreateVertexShader"); check(d->CreatePixelShader(draw.ps.code.data(),draw.ps.code.size(),nullptr,&ps),"CreatePixelShader");
    if(!draw.gs.code.empty()) check(d->CreateGeometryShader(draw.gs.code.data(),draw.gs.code.size(),nullptr,&gs),"CreateGeometryShader");
    c->VSSetShader(vs.Get(),nullptr,0); c->PSSetShader(ps.Get(),nullptr,0); c->GSSetShader(gs.Get(),nullptr,0);
    stage(d,c,draw.vs,0); stage(d,c,draw.ps,1); stage(d,c,draw.gs,2);
    ComPtr<ID3D11RasterizerState> rs; ComPtr<ID3D11BlendState> bs; ComPtr<ID3D11DepthStencilState> ds;
    check(d->CreateRasterizerState(&draw.raster,&rs),"CreateRasterizerState"); check(d->CreateBlendState(&draw.blend,&bs),"CreateBlendState"); check(d->CreateDepthStencilState(&draw.depth,&ds),"CreateDepthStencilState");
    c->RSSetState(rs.Get()); c->RSSetViewports(1,&draw.viewport); c->RSSetScissorRects(1,&draw.scissor); c->OMSetBlendState(bs.Get(),draw.factor,draw.mask); c->OMSetDepthStencilState(ds.Get(),draw.reference);
    std::vector<ComPtr<ID3D11Texture2D>> textures; std::vector<ComPtr<ID3D11RenderTargetView>> views; std::vector<ID3D11RenderTargetView*> raw;
    for(const auto& t:draw.targets) { validate(t.after); textures.push_back(texture(d,t.before,D3D11_BIND_RENDER_TARGET)); ComPtr<ID3D11RenderTargetView> v; check(d->CreateRenderTargetView(textures.back().Get(),&t.view,&v),"CreateRenderTargetView"); views.push_back(v); raw.push_back(v.Get()); }
    ComPtr<ID3D11Texture2D> depth; ComPtr<ID3D11DepthStencilView> dv;
    if(!draw.depthBefore.data.empty()) { validate(draw.depthAfter); depth=texture(d,draw.depthBefore,D3D11_BIND_DEPTH_STENCIL); check(d->CreateDepthStencilView(depth.Get(),&draw.dsv,&dv),"CreateDepthStencilView"); }
    else require(draw.depthAfter.data.empty(),"missing initial depth texture");
    c->OMSetRenderTargets(static_cast<UINT>(raw.size()),raw.data(),dv.Get()); if(!skip)c->DrawIndexed(draw.count,draw.start,draw.base);
    c->OMSetRenderTargets(0,nullptr,nullptr);
    size_t changed=0, mismatch=0;
    for(size_t i=0;i<textures.size();++i) { auto n=compare(d,c,textures[i].Get(),draw.targets[i].before,draw.targets[i].after,diagnostic ? &diagnostic->targets[i].after : nullptr); std::cout << "target " << i << ": changed pixels " << n.changed << ", mismatched bytes " << n.mismatch << '\n'; changed+=n.changed; mismatch+=n.mismatch; }
    if(depth) { auto n=compare(d,c,depth.Get(),draw.depthBefore,draw.depthAfter,diagnostic ? &diagnostic->depthAfter : nullptr); std::cout << "depth: changed pixels " << n.changed << ", mismatched bytes " << n.mismatch << '\n'; changed+=n.changed; mismatch+=n.mismatch; }
    require(changed!=0,"no output pixels changed"); if (!diagnostic) require(mismatch==0,"output mismatch");
}
}
int wmain(int argc, wchar_t** argv) {
    const bool linear = argc==4 && std::wstring(argv[2])==L"--diagnostic-linear";
    const bool sampling = argc==5 && std::wstring(argv[2])==L"--diagnostic-sampler";
    const bool mips = argc==5 && std::wstring(argv[2])==L"--diagnostic-mips";
    const bool probe = mips || (argc==5 && std::wstring(argv[2])==L"--diagnostic-ps");
    if(!linear && !probe && !sampling && (argc<2 || argc>3 || (argc==3 && std::wstring(argv[2])!=L"--skip-draw" && std::wstring(argv[2])!=L"--current-as-history"))) { std::wcerr << L"usage: replay11 <file> [--skip-draw | --current-as-history | --diagnostic-linear new.bin | --diagnostic-ps new.bin shader.dxbc | --diagnostic-mips new.bin shader.dxbc | --diagnostic-sampler new.bin zero-bias|1|2|4|8]\n"; return 2; }
    ComPtr<ID3D11InfoQueue> queue; int result=1;
    try { auto draw=frozen::read(argv[1]); if (argc==3 && std::wstring(argv[2])==L"--current-as-history") frozen::current_as_history(draw); ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_DEBUG,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context),"D3D11CreateDevice");
        check(device.As(&queue),"ID3D11InfoQueue required");
        if (linear || probe || sampling) {
            if (probe) {
                if (mips) {
                    auto& r=draw.ps.resources.at(2);
                    require(r.slot==2 && r.view.Format==DXGI_FORMAT_BC1_UNORM && r.texture.data.size()==12,
                            "expected 12-level BC1 detail map");
                    // Each BC1 block selects endpoint zero. Red encodes mip index,
                    // green alternates to expose fractional mixing between levels.
                    for (size_t level=0; level<r.texture.data.size(); ++level) {
                        auto& bytes=r.texture.data[level];
                        require(!bytes.empty() && bytes.size()%8==0,"invalid BC1 payload");
                        const uint16_t endpoint=static_cast<uint16_t>(((2*level+1)<<11) | ((level%2)*0x7e0));
                        std::fill(bytes.begin(),bytes.end(),0);
                        for (size_t i=0; i<bytes.size(); i+=8)
                            std::memcpy(bytes.data()+i,&endpoint,sizeof(endpoint));
                    }
                    std::cout << "t2 BC1 mip tags 12" << std::endl;
                }
                std::ifstream file(std::filesystem::path(argv[4]),std::ios::binary | std::ios::ate);
                const auto n=file.tellg();
                require(n>0 && n<=1048576,"invalid probe shader size");
                draw.ps.code.resize(static_cast<size_t>(n));
                file.seekg(0);
                require(!!file.read(reinterpret_cast<char*>(draw.ps.code.data()),n),"probe shader read");
            } else {
                auto& sampler = draw.ps.samplers.at(1);
                require(sampler.slot==1 && sampler.desc.Filter==D3D11_FILTER_ANISOTROPIC, "expected anisotropic s1");
                if (linear) {
                    sampler.desc.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    sampler.desc.MaxAnisotropy=1;
                } else {
                    const std::wstring mode=argv[4];
                    if (mode==L"zero-bias") sampler.desc.MipLODBias=0;
                    else {
                        require(mode==L"1" || mode==L"2" || mode==L"4" || mode==L"8", "invalid diagnostic sampler");
                        sampler.desc.MaxAnisotropy=static_cast<UINT>(mode[0]-L'0');
                    }
                }
                std::cout << "s1 filter " << sampler.desc.Filter << " max " << sampler.desc.MaxAnisotropy
                          << " bias " << sampler.desc.MipLODBias << std::endl;
            }
            auto output=draw;
            run(draw,false,device.Get(),context.Get(),&output);
            debug(queue.Get());
            require(GetFileAttributesW(argv[3])==INVALID_FILE_ATTRIBUTES, "output already exists");
            frozen::write(argv[3],output);
            std::cout << "Diagnostic archive only, no parity claim\n";
        } else run(draw,argc==3 && std::wstring(argv[2])==L"--skip-draw",device.Get(),context.Get());
        result=0;
    } catch(const std::exception& e) { std::cerr << "replay failed: " << e.what() << '\n'; }
    if(queue) try { debug(queue.Get()); } catch(const std::exception& e) { std::cerr << e.what() << '\n'; result=1; }
    return result;
}

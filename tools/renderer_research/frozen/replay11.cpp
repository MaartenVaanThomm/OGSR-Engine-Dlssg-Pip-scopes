#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "format.h"
#include "history.h"
#include "colour.h"
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <climits>
#include <cstdint>
#include <iostream>
#include <filesystem>
#include <fstream>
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
void stage(ID3D11Device* d, ID3D11DeviceContext* c, const frozen::Stage& s, int which, UINT overrideSlot=UINT_MAX, ID3D11Texture2D* overrideTexture=nullptr) {
    for (const auto& x:s.constants) { require(x.slot<D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT,"constant slot out of range"); auto b=buffer(d,x.data,D3D11_BIND_CONSTANT_BUFFER); ID3D11Buffer* p=b.Get(); if(which==0)c->VSSetConstantBuffers(x.slot,1,&p); else if(which==1)c->PSSetConstantBuffers(x.slot,1,&p); else c->GSSetConstantBuffers(x.slot,1,&p); }
    for (const auto& x:s.resources) { require(x.slot<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,"resource slot out of range"); ComPtr<ID3D11Texture2D> t; if(which==1 && x.slot==overrideSlot) t=overrideTexture; else t=texture(d,x.texture,D3D11_BIND_SHADER_RESOURCE); ComPtr<ID3D11ShaderResourceView> v; check(d->CreateShaderResourceView(t.Get(),&x.view,&v),"CreateShaderResourceView"); ID3D11ShaderResourceView* p=v.Get(); if(which==0)c->VSSetShaderResources(x.slot,1,&p); else if(which==1)c->PSSetShaderResources(x.slot,1,&p); else c->GSSetShaderResources(x.slot,1,&p); }
    for (const auto& x:s.samplers) { require(x.slot<D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT,"sampler slot out of range"); ComPtr<ID3D11SamplerState> v; check(d->CreateSamplerState(&x.desc,&v),"CreateSamplerState"); ID3D11SamplerState* p=v.Get(); if(which==0)c->VSSetSamplers(x.slot,1,&p); else if(which==1)c->PSSetSamplers(x.slot,1,&p); else c->GSSetSamplers(x.slot,1,&p); }
}
struct Counts { size_t changed=0, originalChanged=0, mismatch=0; frozen::ColourStats colour; bool hasColour=false; };
Counts compare(ID3D11Device* d, ID3D11DeviceContext* c, ID3D11Texture2D* source, const frozen::Texture& before, const frozen::Texture& after, const frozen::Draw& draw, frozen::Texture* capture) {
    validate(before); validate(after);
    auto a=before.desc, b=after.desc;
    require(a.Width==b.Width && a.Height==b.Height && a.MipLevels==b.MipLevels && a.ArraySize==b.ArraySize && a.Format==b.Format && a.SampleDesc.Count==b.SampleDesc.Count && a.SampleDesc.Quality==b.SampleDesc.Quality, "output descriptors differ");
    a.Usage=D3D11_USAGE_STAGING; a.BindFlags=0; a.CPUAccessFlags=D3D11_CPU_ACCESS_READ; a.MiscFlags=0;
    ComPtr<ID3D11Texture2D> staging; check(d->CreateTexture2D(&a,nullptr,&staging),"Create staging texture"); c->CopyResource(staging.Get(),source);
    Counts counts; counts.hasColour = a.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    frozen::ColourDump dump(counts.hasColour);
    for(UINT slice=0;slice<a.ArraySize;++slice) for(UINT mip=0;mip<a.MipLevels;++mip) {
        UINT i=D3D11CalcSubresource(mip,slice,a.MipLevels); auto l=layout(a.Format,std::max(1u,a.Width>>mip),std::max(1u,a.Height>>mip));
        require(!l.bc, "block-compressed output cannot be counted as pixels");
        D3D11_MAPPED_SUBRESOURCE map{}; check(c->Map(staging.Get(),i,D3D11_MAP_READ,0,&map),"Map output");
        if (map.RowPitch<l.row) { c->Unmap(staging.Get(),i); throw std::runtime_error("mapped row too short"); }
        for(size_t y=0;y<l.rows;++y) { auto p=static_cast<const unsigned char*>(map.pData)+y*map.RowPitch; auto initial=before.data[i].data()+y*l.row; auto expected=after.data[i].data()+y*l.row;
            if (capture) std::memcpy(capture->data[i].data()+y*l.row,p,l.row);
            for(size_t x=0;x<l.row;x+=l.unit) { if(counts.hasColour) { const auto px=x/l.unit; const bool inside=!draw.raster.ScissorEnable || (static_cast<int64_t>(px)>=draw.scissor.left && static_cast<int64_t>(px)<draw.scissor.right && static_cast<int64_t>(y)>=draw.scissor.top && static_cast<int64_t>(y)<draw.scissor.bottom); counts.colour.add(p+x,expected+x,initial+x,i,px,y,inside); dump.add(p+x,expected+x); } if(std::memcmp(initial+x,expected+x,l.unit)) ++counts.originalChanged; if(std::memcmp(p+x,initial+x,l.unit)) ++counts.changed; for(size_t k=0;k<l.unit;++k) if(p[x+k]!=expected[x+k]) ++counts.mismatch; }
        }
        c->Unmap(staging.Get(),i);
    }
    dump.finish();
    return counts;
}
// Diagnostic lens probe helpers.
constexpr size_t kLensBytes=2560ull*1440ull*8ull;
void require_ps5_dxbc(const std::vector<unsigned char>& b) {
    auto u32=[&](size_t o){ require(o<=b.size() && b.size()-o>=4,"probe DXBC truncated"); uint32_t v; std::memcpy(&v,b.data()+o,4); return v; };
    require(b.size()>=32 && std::memcmp(b.data(),"DXBC",4)==0,"probe shader is not a DXBC container");
    require(u32(24)==b.size(),"probe DXBC size field mismatch");
    const uint32_t n=u32(28); require(n>0 && n<=64,"probe DXBC chunk count invalid");
    bool found=false;
    for(uint32_t i=0;i<n;++i) {
        const uint32_t off=u32(32+4ull*i); require(off>=32+4ull*n && off<=b.size()-8,"probe DXBC chunk offset invalid");
        const bool shdr=std::memcmp(b.data()+off,"SHDR",4)==0, shex=std::memcmp(b.data()+off,"SHEX",4)==0;
        if(!shdr && !shex) continue;
        require(!found,"probe DXBC has several shader chunks"); found=true;
        const uint32_t size=u32(off+4); require(size>=4 && size<=b.size()-off-8,"probe DXBC shader chunk size invalid");
        const uint32_t version=u32(off+8);
        require((version>>16)==0,"probe shader is not a pixel shader");
        require(((version>>4)&0xF)==5,"probe pixel shader is not shader model 5");
    }
    require(found,"probe DXBC has no shader chunk");
}
void write_new(const wchar_t* path, const unsigned char* data, size_t size) {
    HANDLE h=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(h!=INVALID_HANDLE_VALUE,"cannot create output (exists or inaccessible)");
    bool ok=true; size_t done=0;
    while(ok && done<size) { DWORD w=0; const DWORD n=static_cast<DWORD>(std::min<size_t>(size-done,1u<<24)); ok=WriteFile(h,data+done,n,&w,nullptr) && w==n; done+=w; }
    ok = ok && done==size && FlushFileBuffers(h);
    ok = CloseHandle(h) && ok;
    if(!ok) { DeleteFileW(path); throw std::runtime_error("output write failed"); }
}
void debug(ID3D11InfoQueue* q) {
    bool bad=false; for(UINT64 i=0;i<q->GetNumStoredMessagesAllowedByRetrievalFilter();++i) { SIZE_T n=0; check(q->GetMessage(i,nullptr,&n),"GetMessage size"); std::vector<char> storage(n); auto m=reinterpret_cast<D3D11_MESSAGE*>(storage.data()); check(q->GetMessage(i,m,&n),"GetMessage"); if(m->Severity==D3D11_MESSAGE_SEVERITY_CORRUPTION || m->Severity==D3D11_MESSAGE_SEVERITY_ERROR) { std::cerr << "D3D11 error: " << m->pDescription << '\n'; bad=true; } }
    require(!bad,"D3D11 debug errors");
}
bool same_desc(const D3D11_TEXTURE2D_DESC& a, const D3D11_TEXTURE2D_DESC& b) {
    return a.Width==b.Width && a.Height==b.Height && a.MipLevels==b.MipLevels && a.ArraySize==b.ArraySize && a.Format==b.Format &&
        a.SampleDesc.Count==b.SampleDesc.Count && a.SampleDesc.Quality==b.SampleDesc.Quality && a.Usage==b.Usage &&
        a.BindFlags==b.BindFlags && a.CPUAccessFlags==b.CPUAccessFlags && a.MiscFlags==b.MiscFlags;
}
void continuity(const frozen::Texture& a, const frozen::Texture& b) {
    validate(a); validate(b);
    require(same_desc(a.desc,b.desc),"sequence texture descriptor changed");
    require(a.data==b.data,"sequence output bytes are discontinuous");
}
void validate_sequence(const std::vector<frozen::Draw>& draws) {
    if(draws.size()==1) return;
    for(size_t i=0;i<draws.size();++i) {
        const auto& d=draws[i];
        require(d.ordinal<UINT_MAX-1,"invalid or reserved sequence ordinal");
        for(const auto& t:d.targets) {
            validate(t.before); validate(t.after);
            require(same_desc(t.before.desc,t.after.desc),"draw target descriptor changed");
        }
        require(d.depthBefore.data.empty()==d.depthAfter.data.empty(),"draw depth presence changed");
        if(!d.depthBefore.data.empty()) {
            validate(d.depthBefore); validate(d.depthAfter);
            require(same_desc(d.depthBefore.desc,d.depthAfter.desc),"draw depth descriptor changed");
        }
        if(!i) continue;
        const auto& p=draws[i-1];
        require(d.frame==p.frame && d.view==p.view,"sequence frame or view changed");
        require(p.ordinal<UINT_MAX-1 && d.ordinal==p.ordinal+1,"sequence ordinal gap or overflow");
        require(d.targets.size()==p.targets.size(),"sequence target count changed");
        for(size_t j=0;j<d.targets.size();++j) {
            require(std::memcmp(&p.targets[j].view,&d.targets[j].view,sizeof(d.targets[j].view))==0,"sequence target view changed");
            continuity(p.targets[j].after,d.targets[j].before);
        }
        require(p.depthAfter.data.empty()==d.depthBefore.data.empty(),"sequence depth presence changed");
        if(!d.depthBefore.data.empty()) {
            require(std::memcmp(&p.dsv,&d.dsv,sizeof(d.dsv))==0,"sequence depth view changed");
            continuity(p.depthAfter,d.depthBefore);
        }
    }
}
struct Outputs { std::vector<ComPtr<ID3D11Texture2D>> targets; ComPtr<ID3D11Texture2D> depth; };
void run(const frozen::Draw& draw, bool skip, ID3D11Device* d, ID3D11DeviceContext* c, Outputs& outputs, bool first, bool producer=false, UINT overrideSlot=UINT_MAX, ID3D11Texture2D* overrideTexture=nullptr, bool linkedColour=false, frozen::Draw* diagnostic=nullptr) {
    c->ClearState();
    if (producer || overrideTexture || !first || !draw.gs.code.empty()) std::cout << "draw ordinal " << draw.ordinal << ", view " << draw.view << ", GS bytes " << draw.gs.code.size() << '\n';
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
    stage(d,c,draw.vs,0); stage(d,c,draw.ps,1,overrideSlot,overrideTexture); stage(d,c,draw.gs,2);
    ComPtr<ID3D11RasterizerState> rs; ComPtr<ID3D11BlendState> bs; ComPtr<ID3D11DepthStencilState> ds;
    check(d->CreateRasterizerState(&draw.raster,&rs),"CreateRasterizerState"); check(d->CreateBlendState(&draw.blend,&bs),"CreateBlendState"); check(d->CreateDepthStencilState(&draw.depth,&ds),"CreateDepthStencilState");
    c->RSSetState(rs.Get()); c->RSSetViewports(1,&draw.viewport); c->RSSetScissorRects(1,&draw.scissor); c->OMSetBlendState(bs.Get(),draw.factor,draw.mask); c->OMSetDepthStencilState(ds.Get(),draw.reference);
    std::vector<ComPtr<ID3D11RenderTargetView>> views; std::vector<ID3D11RenderTargetView*> raw;
    for(const auto& t:draw.targets) { validate(t.after); if(first) outputs.targets.push_back(texture(d,t.before,D3D11_BIND_RENDER_TARGET | (producer ? D3D11_BIND_SHADER_RESOURCE : 0))); ComPtr<ID3D11RenderTargetView> v; check(d->CreateRenderTargetView(outputs.targets[raw.size()].Get(),&t.view,&v),"CreateRenderTargetView"); views.push_back(v); raw.push_back(v.Get()); }
    ComPtr<ID3D11DepthStencilView> dv;
    if(!draw.depthBefore.data.empty()) { validate(draw.depthAfter); if(first) outputs.depth=texture(d,draw.depthBefore,D3D11_BIND_DEPTH_STENCIL); check(d->CreateDepthStencilView(outputs.depth.Get(),&draw.dsv,&dv),"CreateDepthStencilView"); }
    else require(draw.depthAfter.data.empty(),"missing initial depth texture");
    c->OMSetRenderTargets(static_cast<UINT>(raw.size()),raw.data(),dv.Get()); if(!skip)c->DrawIndexed(draw.count,draw.start,draw.base);
    c->OMSetRenderTargets(0,nullptr,nullptr);
    size_t changed=0, mismatch=0;
    for(size_t i=0;i<outputs.targets.size();++i) { auto n=compare(d,c,outputs.targets[i].Get(),draw.targets[i].before,draw.targets[i].after,draw,diagnostic ? &diagnostic->targets[i].after : nullptr); std::cout << "target " << i << ": changed pixels " << n.changed << (producer || overrideTexture ? ", original changed pixels " + std::to_string(n.originalChanged) : "") << ", mismatched bytes " << n.mismatch << '\n'; if(n.hasColour && (producer || overrideTexture)) n.colour.print(); if(linkedColour) { require(n.originalChanged!=0,"no original target pixels changed"); require(n.changed!=0,"no replay target pixels changed"); require(n.colour.accepted(),"linked colour output mismatch"); } changed+=n.changed; if(!linkedColour) mismatch+=n.mismatch; }
    if(outputs.depth) { auto n=compare(d,c,outputs.depth.Get(),draw.depthBefore,draw.depthAfter,draw,diagnostic ? &diagnostic->depthAfter : nullptr); std::cout << "depth: changed pixels " << n.changed << (producer || overrideTexture ? ", original changed pixels " + std::to_string(n.originalChanged) : "") << ", mismatched bytes " << n.mismatch << '\n'; if(n.hasColour && (producer || overrideTexture)) n.colour.print(); changed+=n.changed; mismatch+=n.mismatch; }
    require(changed!=0,"no output pixels changed"); if (!diagnostic) require(mismatch==0,"output mismatch");
}
}
int wmain(int argc, wchar_t** argv) {
    std::vector<const wchar_t*> paths; const wchar_t* sourcePath=nullptr;
    bool skip=false, history=false, poison=false, slotSet=false, linkedColour=false, valid=argc>=2; UINT slot=0;
    if(valid) paths.push_back(argv[1]);
    if(valid && std::wstring(argv[1]).rfind(L"--",0)==0) valid=false;
    const bool linear = argc==4 && std::wstring(argv[2])==L"--diagnostic-linear";
    const bool sampling = argc==5 && std::wstring(argv[2])==L"--diagnostic-sampler";
    const bool mips = argc==5 && std::wstring(argv[2])==L"--diagnostic-mips";
    const bool lensProbe = argc==5 && std::wstring(argv[2])==L"--lens-probe";
    const bool probe = mips || (argc==5 && std::wstring(argv[2])==L"--diagnostic-ps");
    for(int i=2;valid && !(linear || probe || sampling || lensProbe) && i<argc;++i) {
        std::wstring arg=argv[i];
        if(arg==L"--next") {
            if(++i>=argc || std::wstring(argv[i]).rfind(L"--",0)==0 || paths.size()>=8) valid=false;
            else paths.push_back(argv[i]);
        } else if(arg==L"--source" && !sourcePath) {
            if(++i>=argc || std::wstring(argv[i]).rfind(L"--",0)==0) valid=false;
            else sourcePath=argv[i];
        } else if(arg==L"--slot" && !slotSet) {
            if(++i>=argc) valid=false;
            else {
                std::wstring value=argv[i];
                if(value.empty() || value.find_first_not_of(L"0123456789")!=std::wstring::npos) valid=false;
                else try { auto n=std::stoull(value); if(n>=D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) valid=false; else { slot=static_cast<UINT>(n); slotSet=true; } } catch(const std::exception&) { valid=false; }
            }
        } else if(arg==L"--linked-colour" && !linkedColour) linkedColour=true;
        else if(arg==L"--skip-draw" && !skip && !history && !poison) skip=true;
        else if(arg==L"--current-as-history" && !history && !skip && !poison) history=true;
        else if(arg==L"--poison-source" && !poison && !skip && !history) poison=true;
        else valid=false;
    }
    if((sourcePath!=nullptr)!=slotSet || (sourcePath && (paths.size()!=1 || history)) || (poison && !sourcePath) || (linkedColour && !sourcePath)) valid=false;
    if(!valid) { std::wcerr << L"usage: replay11 <lens draw.bin> --lens-probe <ps.dxbc|original> <fresh.raw> | replay11 <file> [--next <file> ...] [--skip-draw | --current-as-history] | replay11 <lens> --source <file> --slot <N> [--poison-source | --skip-draw] [--linked-colour]\n"; return 2; }
    ComPtr<ID3D11InfoQueue> queue; int result=1; std::wstring rawWritten;
    try {
        std::vector<frozen::Draw> draws; for(auto path:paths) draws.push_back(frozen::read(path));
        validate_sequence(draws);
        frozen::Draw source;
        if(sourcePath) {
            source=frozen::read(sourcePath); const auto& lens=draws[0];
            require(source.frame==lens.frame && source.view==0 && lens.view==1,"source and lens frame or view mismatch");
            require(source.ordinal==UINT_MAX-2 && lens.ordinal==UINT_MAX-1,"invalid source or lens ordinal");
            require(source.targets.size()==1,"source must have one render target");
            if(linkedColour) {
                const frozen::Draw* stages[] = {&source, &lens};
                for(const auto* draw : stages) {
                    require(draw->targets.size()==1,"linked colour requires one render target per stage");
                    const auto& target=draw->targets[0];
                    validate(target.before); validate(target.after);
                    require(same_desc(target.before.desc,target.after.desc),"linked colour target descriptor changed");
                    const auto& desc=target.before.desc;
                    require(desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Width==2560 && desc.Height==1440 && desc.MipLevels==1 && desc.ArraySize==1,"invalid linked colour target");
                }
            }
            require(!lens.gs.code.empty(),"lens geometry shader required");
            const frozen::Resource* selected=nullptr;
            for(const auto& resource:lens.ps.resources) if(resource.slot==slot) { require(!selected,"duplicate lens resource slot"); selected=&resource; }
            require(selected!=nullptr,"lens PS resource slot missing");
            validate(source.targets[0].before); validate(source.targets[0].after);
            require(same_desc(source.targets[0].before.desc,source.targets[0].after.desc),"source target descriptor changed");
            continuity(source.targets[0].after,selected->texture);
        }
        if(history) for(auto& draw:draws) frozen::current_as_history(draw);
        ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_DEBUG,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context),"D3D11CreateDevice");
        check(device.As(&queue),"ID3D11InfoQueue required");
        Outputs outputs;
        if (lensProbe) {
            // Diagnostic only: archived lens draw + archived PS t5 (no producer), blend off, raw RGBA16F dump.
            // Initial target contents and all other state are kept; parity against the reference is not checked.
            auto& draw=draws[0];
            require(draw.view==1 && draw.ordinal==UINT_MAX-1,"not an archived lens draw (view 1, lens ordinal)");
            require(!draw.gs.code.empty(),"lens geometry shader required");
            require(draw.targets.size()==1,"lens probe requires one render target");
            const auto& tg=draw.targets[0]; validate(tg.before); validate(tg.after);
            require(same_desc(tg.before.desc,tg.after.desc),"lens target descriptor changed");
            require(tg.before.desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT && tg.before.desc.Width==2560 && tg.before.desc.Height==1440 && tg.before.desc.MipLevels==1 && tg.before.desc.ArraySize==1,"lens probe requires 2560x1440 RGBA16F");
            int t5=0; for(const auto& r:draw.ps.resources) if(r.slot==5) ++t5;
            require(t5==1,"lens PS t5 missing or duplicated");
            require(GetFileAttributesW(argv[4])==INVALID_FILE_ATTRIBUTES,"output already exists");
            if(std::wstring(argv[3])!=L"original") {
                std::ifstream file(std::filesystem::path(argv[3]),std::ios::binary | std::ios::ate);
                require(!!file,"probe shader open");
                const auto n=file.tellg(); require(n>0 && n<=1048576,"invalid probe shader size");
                std::vector<unsigned char> code(static_cast<size_t>(n)); file.seekg(0);
                require(!!file.read(reinterpret_cast<char*>(code.data()),n),"probe shader read");
                require_ps5_dxbc(code);
                draw.ps.code=std::move(code);
            }
            for(auto& rt:draw.blend.RenderTarget) rt.BlendEnable=FALSE;
            auto output=draw;
            run(draw,false,device.Get(),context.Get(),outputs,true,false,UINT_MAX,nullptr,false,&output);
            debug(queue.Get());
            const auto& raw=output.targets[0].after.data.at(0);
            require(raw.size()==kLensBytes,"captured lens size mismatch");
            write_new(argv[4],raw.data(),raw.size()); rawWritten=argv[4];
            std::cout << "Lens probe raw " << raw.size() << " bytes, diagnostic only, no parity claim" << std::endl;
        } else if (linear || probe || sampling) {
            auto& draw=draws[0];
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
            run(draw,false,device.Get(),context.Get(),outputs,true,false,UINT_MAX,nullptr,false,&output);
            debug(queue.Get());
            require(GetFileAttributesW(argv[3])==INVALID_FILE_ATTRIBUTES, "output already exists");
            frozen::write(argv[3],output);
            std::cout << "Diagnostic archive only, no parity claim\n";
        } else if(sourcePath) {
            Outputs produced; run(source,false,device.Get(),context.Get(),produced,true,true,UINT_MAX,nullptr,linkedColour);
            if(poison) {
                ComPtr<ID3D11RenderTargetView> view;
                check(device->CreateRenderTargetView(produced.targets[0].Get(),&source.targets[0].view,&view),"Create poison RTV");
                const FLOAT magenta[4]={1.f,0.f,1.f,1.f}; context->ClearRenderTargetView(view.Get(),magenta);
            }
            run(draws[0],skip,device.Get(),context.Get(),outputs,true,false,slot,produced.targets[0].Get(),linkedColour);
        } else for(size_t i=0;i<draws.size();++i) run(draws[i],skip && i+1==draws.size(),device.Get(),context.Get(),outputs,i==0);
        result=0;
    } catch(const std::exception& e) { std::cerr << "replay failed: " << e.what() << '\n'; }
    if(queue) try { debug(queue.Get()); } catch(const std::exception& e) { std::cerr << e.what() << '\n'; result=1; }
    if(result!=0 && !rawWritten.empty()) DeleteFileW(rawWritten.c_str());
    return result;
}

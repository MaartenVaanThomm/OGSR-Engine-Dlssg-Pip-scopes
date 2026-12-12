#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "capture.h"
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <limits>

using Microsoft::WRL::ComPtr;
namespace frozen {
namespace {
constexpr size_t limit = 256u * 1024u * 1024u;
bool fail(std::string& e, const char* s) { e = s; return false; }

// Returns bytes per pixel, or bytes per 4x4 block for BC formats.
bool formatSize(DXGI_FORMAT f, size_t& n, bool& bc) {
    bc = false;
    switch (f) {
    case DXGI_FORMAT_BC1_TYPELESS: case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_TYPELESS: case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM: bc=true; n=8; return true;
    case DXGI_FORMAT_BC2_TYPELESS: case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_TYPELESS: case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_TYPELESS: case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB: bc=true; n=16; return true;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: n=16; return true;
    case DXGI_FORMAT_R32G32B32_TYPELESS: case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT: n=12; return true;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R32G32_TYPELESS: case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: n=8; return true;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R16G16_TYPELESS: case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT:
    case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT: n=4; return true;
    case DXGI_FORMAT_R8G8_TYPELESS: case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_SINT:
    case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_D16_UNORM: case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R16_SINT: n=2; return true;
    case DXGI_FORMAT_R8_TYPELESS: case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_SINT: case DXGI_FORMAT_A8_UNORM: n=1; return true;
    default: return false;
    }
}
bool buffer(ID3D11DeviceContext* c, ID3D11Buffer* src, Bytes& out, std::string& e) {
    if (!src) return fail(e, "missing buffer");
    D3D11_BUFFER_DESC d{}; src->GetDesc(&d);
    if (!d.ByteWidth || d.ByteWidth > limit) return fail(e, "buffer exceeds readback limit");
    d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ; d.MiscFlags=0; d.StructureByteStride=0;
    ComPtr<ID3D11Device> dev; c->GetDevice(&dev); ComPtr<ID3D11Buffer> staging;
    if (FAILED(dev->CreateBuffer(&d,nullptr,&staging))) return fail(e,"buffer staging creation failed");
    c->CopyResource(staging.Get(),src); D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m))) return fail(e,"buffer readback failed");
    out.assign(static_cast<const unsigned char*>(m.pData),static_cast<const unsigned char*>(m.pData)+d.ByteWidth); c->Unmap(staging.Get(),0); return true;
}
bool texture(ID3D11DeviceContext* c, ID3D11Resource* resource, Texture& out, std::string& e) {
    ComPtr<ID3D11Texture2D> src;
    if (!resource || FAILED(resource->QueryInterface(IID_PPV_ARGS(&src)))) return fail(e,"only Texture2D resources are supported");
    D3D11_TEXTURE2D_DESC d{}; src->GetDesc(&d); size_t b; bool bc;
    if (d.SampleDesc.Count != 1 || !d.MipLevels || !d.ArraySize || !formatSize(d.Format,b,bc)) return fail(e,"unsupported texture format or multisampling");
    size_t total=0;
    for (UINT mip=0; mip<d.MipLevels; ++mip) {
        size_t w=std::max(1u,d.Width >> mip), h=std::max(1u,d.Height >> mip);
        if (bc) { w=(w+3)/4; h=(h+3)/4; }
        if (w > limit/b || h > limit/(w*b) || d.ArraySize > (limit-total)/(w*b*h)) return fail(e,"texture exceeds readback limit");
        total += w*b*h*d.ArraySize;
    }
    out.desc=d; out.data.clear(); out.data.reserve(size_t(d.ArraySize)*d.MipLevels);
    d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ; d.MiscFlags=0;
    ComPtr<ID3D11Device> dev; c->GetDevice(&dev); ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&d,nullptr,&staging))) return fail(e,"texture staging creation failed");
    c->CopyResource(staging.Get(),src.Get());
    for (UINT slice=0; slice<d.ArraySize; ++slice) for (UINT mip=0; mip<d.MipLevels; ++mip) {
        UINT sub=D3D11CalcSubresource(mip,slice,d.MipLevels); D3D11_MAPPED_SUBRESOURCE m{};
        if (FAILED(c->Map(staging.Get(),sub,D3D11_MAP_READ,0,&m))) return fail(e,"texture readback failed");
        size_t w=std::max(1u,d.Width >> mip), h=std::max(1u,d.Height >> mip);
        if (bc) { w=(w+3)/4; h=(h+3)/4; }
        size_t row=w*b; Bytes bytes(row*h);
        if (m.RowPitch < row) { c->Unmap(staging.Get(),sub); return fail(e,"invalid mapped row pitch"); }
        for (size_t y=0;y<h;++y) std::memcpy(bytes.data()+y*row,static_cast<const unsigned char*>(m.pData)+y*m.RowPitch,row);
        c->Unmap(staging.Get(),sub); out.data.push_back(std::move(bytes));
    }
    return true;
}

template<typename T, size_t N> void release(T* (&p)[N]) { for (auto* x:p) if (x) x->Release(); }
struct Bindings {
    ID3D11Buffer* cb[D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT]{};
    ID3D11ShaderResourceView* srv[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
    ID3D11SamplerState* samp[D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT]{};
    ~Bindings() { release(cb); release(srv); release(samp); }
};
bool stage(ID3D11DeviceContext* c, ID3D11DeviceChild* shaderObject, Bindings& b, Stage& s, std::string& e) {
    s={}; if (!shaderObject) return true;
    if (!shader(shaderObject,s.code) || s.code.empty()) return fail(e,"shader bytecode metadata unavailable");
    for (UINT i=0;i<_countof(b.cb);++i) if (b.cb[i]) { Constant x{}; x.slot=i; if (!buffer(c,b.cb[i],x.data,e)) return false; s.constants.push_back(std::move(x)); }
    for (UINT i=0;i<_countof(b.srv);++i) if (b.srv[i]) { Resource x{}; x.slot=i; b.srv[i]->GetDesc(&x.view); ComPtr<ID3D11Resource> r; b.srv[i]->GetResource(&r); if (!texture(c,r.Get(),x.texture,e)) return false; s.resources.push_back(std::move(x)); }
    for (UINT i=0;i<_countof(b.samp);++i) if (b.samp[i]) { Sampler x{}; x.slot=i; b.samp[i]->GetDesc(&x.desc); s.samplers.push_back(x); }
    return true;
}
#define GET_BINDINGS(P, b) c->P##GetConstantBuffers(0,_countof(b.cb),b.cb); c->P##GetShaderResources(0,_countof(b.srv),b.srv); c->P##GetSamplers(0,_countof(b.samp),b.samp)

bool outputs(ID3D11DeviceContext* c, Draw& d, bool post, std::string& e) {
    ID3D11RenderTargetView* raw[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{}; ComPtr<ID3D11DepthStencilView> depth;
    c->OMGetRenderTargets(_countof(raw),raw,&depth); struct Guard { ID3D11RenderTargetView** p; ~Guard(){ for (unsigned i=0;i<D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;++i) if(p[i]) p[i]->Release(); } } guard{raw};
    size_t count=0; while(count<_countof(raw) && raw[count]) ++count;
    for(size_t i=count;i<_countof(raw);++i) if(raw[i]) return fail(e,"sparse render targets unsupported");
    if(post && (count!=d.targets.size() || bool(depth)!=!d.depthBefore.data.empty())) return fail(e,"output bindings changed");
    if(!post) d.targets.resize(count);
    for(size_t i=0;i<count;++i) { D3D11_RENDER_TARGET_VIEW_DESC desc{}; raw[i]->GetDesc(&desc);
        if(post && std::memcmp(&desc,&d.targets[i].view,sizeof(desc))!=0) return fail(e,"render target view changed");
        if(!post) d.targets[i].view=desc; ComPtr<ID3D11Resource> r; raw[i]->GetResource(&r);
        Texture t{}; if(!texture(c,r.Get(),t,e)) return false;
        if(post && std::memcmp(&t.desc,&d.targets[i].before.desc,sizeof(t.desc))!=0) return fail(e,"render target texture changed");
        (post?d.targets[i].after:d.targets[i].before)=std::move(t);
    }
    if(depth) { D3D11_DEPTH_STENCIL_VIEW_DESC desc{}; depth->GetDesc(&desc);
        if(post && std::memcmp(&desc,&d.dsv,sizeof(desc))!=0) return fail(e,"depth view changed");
        if(!post) d.dsv=desc; ComPtr<ID3D11Resource> r; depth->GetResource(&r); Texture t{}; if(!texture(c,r.Get(),t,e)) return false;
        if(post && std::memcmp(&t.desc,&d.depthBefore.desc,sizeof(t.desc))!=0) return fail(e,"depth texture changed");
        (post?d.depthAfter:d.depthBefore)=std::move(t);
    }
    return true;
}
}
bool capture(ID3D11DeviceContext* c, UINT count, UINT start, INT base, Draw& result, std::string& e) {
    e.clear(); if(!c || c->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE) return fail(e,"an immediate context is required");
    Draw d{}; d.frame=result.frame; d.view=result.view; d.ordinal=result.ordinal; d.count=count; d.start=start; d.base=base;
    ComPtr<ID3D11Predicate> pred; BOOL predValue; c->GetPredication(&pred,&predValue); if(pred) return fail(e,"predication unsupported");
    ComPtr<ID3D11HullShader> hs; ComPtr<ID3D11DomainShader> ds;
    c->HSGetShader(&hs,nullptr,nullptr); c->DSGetShader(&ds,nullptr,nullptr); if(hs || ds) return fail(e,"tessellation unsupported");
    ID3D11Buffer* so[D3D11_SO_BUFFER_SLOT_COUNT]{}; c->SOGetTargets(_countof(so),so); bool hasSO=false; for(auto* p:so) hasSO |= p!=nullptr; release(so); if(hasSO) return fail(e,"stream output unsupported");
    ID3D11UnorderedAccessView* uav[D3D11_PS_CS_UAV_REGISTER_COUNT]{}; c->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,_countof(uav),uav); bool hasUAV=false; for(auto* p:uav) hasUAV |= p!=nullptr; release(uav); if(hasUAV) return fail(e,"output UAVs unsupported");
    // Earlier instanced draws may leave an unused stream bound. Only
    // input slots named by this layout can supply vertices to this draw.
    ComPtr<ID3D11InputLayout> il; c->IAGetInputLayout(&il); if(!il || !layout(il.Get(),d.elements)) return fail(e,"input layout metadata unavailable");
    for (const auto& element : d.elements)
        if (element.slot != 0 || element.classification != D3D11_INPUT_PER_VERTEX_DATA || element.step != 0)
            return fail(e,"multi-stream or instanced input layout unsupported");
    ComPtr<ID3D11Buffer> vertexBuffer;
    c->IAGetVertexBuffers(0,1,&vertexBuffer,&d.stride,&d.vbOffset);
    if (!vertexBuffer) return fail(e,"missing vertex buffer in slot 0");
    if (!buffer(c,vertexBuffer.Get(),d.vb,e)) return false;
    ComPtr<ID3D11Buffer> ib; c->IAGetIndexBuffer(&ib,&d.indexFormat,&d.ibOffset);
    if(d.indexFormat!=DXGI_FORMAT_R16_UINT && d.indexFormat!=DXGI_FORMAT_R32_UINT) return fail(e,"unsupported index format");
    if(!buffer(c,ib.Get(),d.ib,e)) return false;
    const size_t indexSize=d.indexFormat==DXGI_FORMAT_R16_UINT?2:4;
    if(d.ibOffset>d.ib.size() || size_t(start)> (d.ib.size()-d.ibOffset)/indexSize || size_t(count)> (d.ib.size()-d.ibOffset)/indexSize-start) return fail(e,"index range outside buffer");
    c->IAGetPrimitiveTopology(&d.topology); if(d.topology==D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED || d.topology>=D3D11_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST) return fail(e,"unsupported topology");
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11GeometryShader> gs;
    ID3D11ClassInstance* classes[256]{}; UINT n=_countof(classes); c->VSGetShader(&vs,classes,&n); bool dynamic=n!=0; release(classes);
    std::fill(std::begin(classes),std::end(classes),nullptr); n=_countof(classes); c->PSGetShader(&ps,classes,&n); dynamic |= n!=0; release(classes);
    std::fill(std::begin(classes),std::end(classes),nullptr); n=_countof(classes); c->GSGetShader(&gs,classes,&n); dynamic |= n!=0; release(classes);
    if(dynamic) return fail(e,"shader class instances unsupported"); if(!vs || !ps) return fail(e,"vertex and pixel shaders are required");
    Bindings vb,pb,gb; GET_BINDINGS(VS,vb); GET_BINDINGS(PS,pb); GET_BINDINGS(GS,gb);
    if(!stage(c,vs.Get(),vb,d.vs,e) || !stage(c,ps.Get(),pb,d.ps,e) || !stage(c,gs.Get(),gb,d.gs,e)) return false;
    ComPtr<ID3D11RasterizerState> rs; c->RSGetState(&rs);
    if(rs) rs->GetDesc(&d.raster); else { d.raster.FillMode=D3D11_FILL_SOLID; d.raster.CullMode=D3D11_CULL_BACK; d.raster.DepthClipEnable=TRUE; }
    ComPtr<ID3D11BlendState> bs; c->OMGetBlendState(&bs,d.factor,&d.mask);
    if(bs) bs->GetDesc(&d.blend); else for(auto& rt:d.blend.RenderTarget) { rt.SrcBlend=D3D11_BLEND_ONE; rt.DestBlend=D3D11_BLEND_ZERO; rt.BlendOp=D3D11_BLEND_OP_ADD; rt.SrcBlendAlpha=D3D11_BLEND_ONE; rt.DestBlendAlpha=D3D11_BLEND_ZERO; rt.BlendOpAlpha=D3D11_BLEND_OP_ADD; rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL; }
    ComPtr<ID3D11DepthStencilState> state; c->OMGetDepthStencilState(&state,&d.reference);
    if(state) state->GetDesc(&d.depth); else { d.depth.DepthEnable=TRUE; d.depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; d.depth.DepthFunc=D3D11_COMPARISON_LESS; d.depth.StencilReadMask=D3D11_DEFAULT_STENCIL_READ_MASK; d.depth.StencilWriteMask=D3D11_DEFAULT_STENCIL_WRITE_MASK; d.depth.FrontFace={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_COMPARISON_ALWAYS}; d.depth.BackFace=d.depth.FrontFace; }
    D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{}; n=_countof(vp); c->RSGetViewports(&n,vp); if(n!=1) return fail(e,"exactly one viewport required"); d.viewport=vp[0];
    D3D11_RECT rect[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{}; n=_countof(rect); c->RSGetScissorRects(&n,rect); if(d.raster.ScissorEnable && n!=1) return fail(e,"exactly one enabled scissor required"); if(d.raster.ScissorEnable) d.scissor=rect[0];
    if(!outputs(c,d,false,e)) return false; result=std::move(d); return true;
}
bool after(ID3D11DeviceContext* c, Draw& d, std::string& e) {
    e.clear(); if(!c || c->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE) return fail(e,"an immediate context is required");
    return outputs(c,d,true,e);
}
}

#pragma once
#include <d3d11_1.h>
#include <algorithm>
#include <climits>
#include <stdexcept>
#include <vector>

namespace probe {
using Microsoft::WRL::ComPtr;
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

struct Saved {
    ID3D11DeviceContext* c;
    ComPtr<ID3D11DeviceContext1> c1;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11GeometryShader> gs;
    ComPtr<ID3D11Buffer> vb, ib;
    UINT stride=0, offset=0, ibOffset=0; DXGI_FORMAT format{};
    ID3D11Buffer* cb[3][D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT]{};
    UINT first[3][D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT]{}, count[3][D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT]{};
    ID3D11ShaderResourceView* srv[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
    explicit Saved(ID3D11DeviceContext* context):c(context) {
        c->QueryInterface(IID_PPV_ARGS(&c1));
        c->OMGetRenderTargets(1,&target,&depth);
        c->VSGetShader(&vs,nullptr,nullptr); c->PSGetShader(&ps,nullptr,nullptr); c->GSGetShader(&gs,nullptr,nullptr);
        c->IAGetVertexBuffers(0,1,&vb,&stride,&offset); c->IAGetIndexBuffer(&ib,&format,&ibOffset);
        if(c1) { c1->VSGetConstantBuffers1(0,_countof(cb[0]),cb[0],first[0],count[0]); c1->PSGetConstantBuffers1(0,_countof(cb[1]),cb[1],first[1],count[1]); c1->GSGetConstantBuffers1(0,_countof(cb[2]),cb[2],first[2],count[2]); }
        else { c->VSGetConstantBuffers(0,_countof(cb[0]),cb[0]); c->PSGetConstantBuffers(0,_countof(cb[1]),cb[1]); c->GSGetConstantBuffers(0,_countof(cb[2]),cb[2]); }
        c->PSGetShaderResources(0,_countof(srv),srv);
    }
    ~Saved() {
        ID3D11RenderTargetView* t=target.Get(); c->OMSetRenderTargets(1,&t,depth.Get());
        c->VSSetShader(vs.Get(),nullptr,0); c->PSSetShader(ps.Get(),nullptr,0); c->GSSetShader(gs.Get(),nullptr,0);
        ID3D11Buffer* v=vb.Get(); c->IASetVertexBuffers(0,1,&v,&stride,&offset); c->IASetIndexBuffer(ib.Get(),format,ibOffset);
        if(c1) { c1->VSSetConstantBuffers1(0,_countof(cb[0]),cb[0],first[0],count[0]); c1->PSSetConstantBuffers1(0,_countof(cb[1]),cb[1],first[1],count[1]); c1->GSSetConstantBuffers1(0,_countof(cb[2]),cb[2],first[2],count[2]); }
        else { c->VSSetConstantBuffers(0,_countof(cb[0]),cb[0]); c->PSSetConstantBuffers(0,_countof(cb[1]),cb[1]); c->GSSetConstantBuffers(0,_countof(cb[2]),cb[2]); }
        c->PSSetShaderResources(0,_countof(srv),srv);
        for(auto& stage:cb) for(auto* p:stage) if(p) p->Release();
        for(auto* p:srv) if(p) p->Release();
    }
};
struct Result { const char* name; ComPtr<ID3D11Texture2D> texture; };
std::vector<Result> results;
void reset(const char* reason) { results.clear(); Msg("R4PROBE error %s",reason); }
void constants(ID3D11Device* d, ID3D11DeviceContext* c, const frozen::Stage& s, int stage, const Saved& saved) {
    for(const auto& x:s.constants) {
        require(x.slot<D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT,"constant slot out of range");
        auto b=buffer(d,x.data,D3D11_BIND_CONSTANT_BUFFER); ID3D11Buffer* p=b.Get();
        if(saved.c1) {
            const UINT* first=&saved.first[stage][x.slot]; const UINT* count=&saved.count[stage][x.slot];
            if(stage==0)saved.c1->VSSetConstantBuffers1(x.slot,1,&p,first,count); else if(stage==1)saved.c1->PSSetConstantBuffers1(x.slot,1,&p,first,count); else saved.c1->GSSetConstantBuffers1(x.slot,1,&p,first,count);
        } else if(stage==0)c->VSSetConstantBuffers(x.slot,1,&p); else if(stage==1)c->PSSetConstantBuffers(x.slot,1,&p); else c->GSSetConstantBuffers(x.slot,1,&p);
    }
}
void run(ID3D11DeviceContext* c, const frozen::Draw& draw, bool split, bool age) {
    results.clear();
    Saved saved(c);
    require(draw.targets.size()==1 && saved.target && !saved.depth && draw.depthBefore.data.empty(),"requires one RTV and no DSV");
    ComPtr<ID3D11Resource> resource; saved.target->GetResource(&resource); ComPtr<ID3D11Texture2D> source;
    require(resource && SUCCEEDED(resource.As(&source)),"target is not a texture");
    D3D11_TEXTURE2D_DESC desc{}; source->GetDesc(&desc); D3D11_RENDER_TARGET_VIEW_DESC view{}; saved.target->GetDesc(&view);
    require(desc.Width && desc.Height && desc.MipLevels==1 && desc.ArraySize==1 && desc.SampleDesc.Count==1 && desc.SampleDesc.Quality==0 && desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT && view.Format==desc.Format && view.ViewDimension==D3D11_RTV_DIMENSION_TEXTURE2D && view.Texture2D.MipSlice==0,"unsupported target");
    ComPtr<ID3D11Device> d; c->GetDevice(&d);
    const char* names[]={"live","ps_srvs","constants","shaders","ia","combined"};
    const char* splitNames[]={"live","live2","vs","ps","gs","live3","t5","t6","t7","t8","t9","live4"};
    const char* ageNames[]={"live","early","live2","ps","live3","t0","t1","t2","t3","t4","live4"};
    const unsigned variants=age ? _countof(ageNames) : split ? _countof(splitNames) : _countof(names);
    for(unsigned variant=0;variant<variants;++variant) {
        // Only bound slots have texture data. Record absent slots explicitly.
        if (age && variant>=5 && variant<=9 && !saved.srv[variant-5]) {
            Msg("R4ABSENT t%u %u",variant-5,draw.frame);
            continue;
        }
        Saved restore(c);
        desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_RENDER_TARGET; desc.CPUAccessFlags=0; desc.MiscFlags=0;
        ComPtr<ID3D11Texture2D> clone; ComPtr<ID3D11RenderTargetView> rtv;
        check(d->CreateTexture2D(&desc,nullptr,&clone),"clone creation failed"); check(d->CreateRenderTargetView(clone.Get(),&view,&rtv),"clone view creation failed");
        c->CopyResource(clone.Get(),source.Get()); ID3D11RenderTargetView* target=rtv.Get(); c->OMSetRenderTargets(1,&target,nullptr);
        if (age && variant==1) {
            ComPtr<ID3D11PixelShader> peer;
            UINT size=sizeof(ID3D11PixelShader*);
            require(restore.ps && draw.ps.code.size()==87008,"unexpected age probe shader");
            check(restore.ps->GetPrivateData(frozen::peer_key,&size,peer.GetAddressOf()),"missing load-time PS");
            require(peer && peer.Get()!=restore.ps.Get(),"invalid load-time peer");
            c->PSSetShader(peer.Get(),nullptr,0);
        }
        if((age && variant>=5 && variant<=9) || (!age && split && variant>=6 && variant<=10)) {
            const unsigned slot=age ? variant-5 : variant-1;
            require(restore.srv[slot], "missing live PS SRV slot");
            unsigned matches=0;
            for(const auto& x:draw.ps.resources) if(x.slot==slot) {
                ++matches;
                auto t=texture(d.Get(),x.texture,D3D11_BIND_SHADER_RESOURCE); ComPtr<ID3D11ShaderResourceView> v;
                check(d->CreateShaderResourceView(t.Get(),&x.view,&v),"SRV creation failed");
                ID3D11ShaderResourceView* p=v.Get(); c->PSSetShaderResources(slot,1,&p);
            }
            require(matches==1, "missing or duplicate captured PS SRV slot");
        }
        if(!split && (variant==1 || variant==5)) for(const auto& x:draw.ps.resources) {
            require(x.slot<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,"SRV slot out of range");
            auto t=texture(d.Get(),x.texture,D3D11_BIND_SHADER_RESOURCE); ComPtr<ID3D11ShaderResourceView> v;
            check(d->CreateShaderResourceView(t.Get(),&x.view,&v),"SRV creation failed"); ID3D11ShaderResourceView* p=v.Get(); c->PSSetShaderResources(x.slot,1,&p);
        }
        if(!split && (variant==2 || variant==5)) { constants(d.Get(),c,draw.vs,0,restore); constants(d.Get(),c,draw.ps,1,restore); constants(d.Get(),c,draw.gs,2,restore); }
        if((age && variant==3) || (!age && split && variant>=2 && variant<=4)) {
            if(variant==2) {
                require(restore.vs && !draw.vs.code.empty(), "missing VS or bytecode");
                ComPtr<ID3D11VertexShader> shader; check(d->CreateVertexShader(draw.vs.code.data(),draw.vs.code.size(),nullptr,&shader),"VS creation failed");
                c->VSSetShader(shader.Get(),nullptr,0);
            } else if(variant==3) {
                require(restore.ps && !draw.ps.code.empty(), "missing PS or bytecode");
                ComPtr<ID3D11PixelShader> shader; check(d->CreatePixelShader(draw.ps.code.data(),draw.ps.code.size(),nullptr,&shader),"PS creation failed");
                c->PSSetShader(shader.Get(),nullptr,0);
            } else {
                require(restore.gs && !draw.gs.code.empty(), "missing GS or bytecode");
                ComPtr<ID3D11GeometryShader> shader; check(d->CreateGeometryShader(draw.gs.code.data(),draw.gs.code.size(),nullptr,&shader),"GS creation failed");
                c->GSSetShader(shader.Get(),nullptr,0);
            }
        }
        if(!split && (variant==3 || variant==5)) {
            require(!draw.vs.code.empty() && !draw.ps.code.empty() && !draw.gs.code.empty(),"missing shader bytecode");
            ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11GeometryShader> gs;
            check(d->CreateVertexShader(draw.vs.code.data(),draw.vs.code.size(),nullptr,&vs),"VS creation failed");
            check(d->CreatePixelShader(draw.ps.code.data(),draw.ps.code.size(),nullptr,&ps),"PS creation failed");
            check(d->CreateGeometryShader(draw.gs.code.data(),draw.gs.code.size(),nullptr,&gs),"GS creation failed");
            c->VSSetShader(vs.Get(),nullptr,0); c->PSSetShader(ps.Get(),nullptr,0); c->GSSetShader(gs.Get(),nullptr,0);
        }
        if(!split && (variant==4 || variant==5)) {
            require(draw.stride && draw.vbOffset<draw.vb.size(),"invalid vertex buffer");
            size_t unit=draw.indexFormat==DXGI_FORMAT_R16_UINT?2:draw.indexFormat==DXGI_FORMAT_R32_UINT?4:0;
            require(unit && draw.ibOffset<=draw.ib.size() && size_t(draw.start)<=(draw.ib.size()-draw.ibOffset)/unit && size_t(draw.count)<=(draw.ib.size()-draw.ibOffset)/unit-draw.start,"invalid index buffer");
            auto vb=buffer(d.Get(),draw.vb,D3D11_BIND_VERTEX_BUFFER), ib=buffer(d.Get(),draw.ib,D3D11_BIND_INDEX_BUFFER);
            ID3D11Buffer* p=vb.Get(); c->IASetVertexBuffers(0,1,&p,&draw.stride,&draw.vbOffset); c->IASetIndexBuffer(ib.Get(),draw.indexFormat,draw.ibOffset);
        }
        c->DrawIndexed(draw.count,draw.start,draw.base); results.push_back({age ? ageNames[variant] : split ? splitNames[variant] : names[variant],clone});
    }
}
}

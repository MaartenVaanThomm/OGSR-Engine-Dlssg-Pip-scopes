#include "pipeline12.h"
#include "transfer12.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;
namespace frozen
{
namespace
{
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void check(HRESULT hr, const char* text) { if (FAILED(hr)) throw std::runtime_error(std::string(text) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr))); }
D3D12_CPU_DESCRIPTOR_HANDLE cpu(ID3D12DescriptorHeap* h, UINT step, UINT i)
{ auto p=h->GetCPUDescriptorHandleForHeapStart(); p.ptr+=static_cast<SIZE_T>(step)*i; return p; }
D3D12_GPU_DESCRIPTOR_HANDLE gpu(ID3D12DescriptorHeap* h, UINT step, UINT i)
{ auto p=h->GetGPUDescriptorHandleForHeapStart(); p.ptr+=static_cast<UINT64>(step)*i; return p; }
D3D12_SRV_DIMENSION dimension(D3D11_SRV_DIMENSION d)
{
    switch (d) {
    case D3D11_SRV_DIMENSION_TEXTURE2D: return D3D12_SRV_DIMENSION_TEXTURE2D;
    case D3D11_SRV_DIMENSION_TEXTURE2DARRAY: return D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    case D3D11_SRV_DIMENSION_TEXTURECUBE: return D3D12_SRV_DIMENSION_TEXTURECUBE;
    case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY: return D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
    default: throw std::runtime_error("unsupported SRV dimension");
    }
}
D3D12_SHADER_RESOURCE_VIEW_DESC srv(const D3D11_SHADER_RESOURCE_VIEW_DESC& v)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC d{}; d.Format=v.Format; d.ViewDimension=dimension(v.ViewDimension);
    d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    switch (v.ViewDimension) {
    case D3D11_SRV_DIMENSION_TEXTURE2D: d.Texture2D.MostDetailedMip=v.Texture2D.MostDetailedMip; d.Texture2D.MipLevels=v.Texture2D.MipLevels; break;
    case D3D11_SRV_DIMENSION_TEXTURE2DARRAY: d.Texture2DArray.MostDetailedMip=v.Texture2DArray.MostDetailedMip; d.Texture2DArray.MipLevels=v.Texture2DArray.MipLevels; d.Texture2DArray.FirstArraySlice=v.Texture2DArray.FirstArraySlice; d.Texture2DArray.ArraySize=v.Texture2DArray.ArraySize; break;
    case D3D11_SRV_DIMENSION_TEXTURECUBE: d.TextureCube.MostDetailedMip=v.TextureCube.MostDetailedMip; d.TextureCube.MipLevels=v.TextureCube.MipLevels; break;
    case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY: d.TextureCubeArray.MostDetailedMip=v.TextureCubeArray.MostDetailedMip; d.TextureCubeArray.MipLevels=v.TextureCubeArray.MipLevels; d.TextureCubeArray.First2DArrayFace=v.TextureCubeArray.First2DArrayFace; d.TextureCubeArray.NumCubes=v.TextureCubeArray.NumCubes; break;
    default: break;
    }
    return d;
}
D3D12_PRIMITIVE_TOPOLOGY_TYPE topology(D3D11_PRIMITIVE_TOPOLOGY t)
{
    switch (t) {
    case D3D11_PRIMITIVE_TOPOLOGY_POINTLIST: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    case D3D11_PRIMITIVE_TOPOLOGY_LINELIST: case D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP:
    case D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ: case D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST: case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ: case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    default: throw std::runtime_error("unsupported topology");
    }
}
}
void Pipeline::bind(Transfers& t, const Draw& d, ID3D12Resource* psOverride, UINT psSlot, LONGLONG* psoTicks)
{
    require(t.device && t.list && !root && !pso, "invalid transfers or pipeline already used");
    require(!d.vs.code.empty() && !d.ps.code.empty(), "missing required shader");
    require(d.targets.size()<=8 && d.elements.size()<=32, "too many targets or input elements");
    // Each stage has its own CBV/SRV table and sampler table. Unbound SRVs use
    // a null Texture2D descriptor; captures requiring another unbound dimension
    // cannot be represented without shader reflection. D3D12 has no null
    // sampler descriptor, so unused sampler slots get a point/clamp sampler.
    D3D12_DESCRIPTOR_RANGE ranges[3][3]{}; D3D12_ROOT_PARAMETER params[6]{};
    const D3D12_SHADER_VISIBILITY vis[]={D3D12_SHADER_VISIBILITY_VERTEX,D3D12_SHADER_VISIBILITY_PIXEL,D3D12_SHADER_VISIBILITY_GEOMETRY};
    for (UINT i=0;i<3;++i) {
        ranges[i][0]={D3D12_DESCRIPTOR_RANGE_TYPE_CBV,14,0,0,0};
        ranges[i][1]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,128,0,0,14};
        ranges[i][2]={D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER,16,0,0,0};
        params[2*i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[2*i].DescriptorTable={2,ranges[i]}; params[2*i].ShaderVisibility=vis[i];
        params[2*i+1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[2*i+1].DescriptorTable={1,&ranges[i][2]}; params[2*i+1].ShaderVisibility=vis[i];
    }
    D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters=6; rd.pParameters=params; rd.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob, errors; check(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&errors),"serialize root signature");
    check(t.device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"create root signature");
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors=3*142; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    check(t.device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)),"create view heap"); hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER; hd.NumDescriptors=3*16;
    check(t.device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&samplers)),"create sampler heap");
    UINT vi=t.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV), si=t.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    D3D12_SHADER_RESOURCE_VIEW_DESC nullsrv{}; nullsrv.Format=DXGI_FORMAT_R8G8B8A8_UNORM; nullsrv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D; nullsrv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; nullsrv.Texture2D.MipLevels=1;
    D3D12_SAMPLER_DESC nullsampler{}; nullsampler.Filter=D3D12_FILTER_MIN_MAG_MIP_POINT; nullsampler.AddressU=nullsampler.AddressV=nullsampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP; nullsampler.ComparisonFunc=D3D12_COMPARISON_FUNC_NEVER; nullsampler.MaxLOD=D3D12_FLOAT32_MAX; nullsampler.MaxAnisotropy=1;
    for(UINT i=0;i<3;++i) { for(UINT j=0;j<14;++j) t.device->CreateConstantBufferView(nullptr,cpu(views.Get(),vi,i*142+j)); for(UINT j=0;j<128;++j) t.device->CreateShaderResourceView(nullptr,&nullsrv,cpu(views.Get(),vi,i*142+14+j)); for(UINT j=0;j<16;++j) t.device->CreateSampler(&nullsampler,cpu(samplers.Get(),si,i*16+j)); }
    const Stage* stages[]={&d.vs,&d.ps,&d.gs};
    for(UINT i=0;i<3;++i) {
        for(const auto& c:stages[i]->constants) {
            require(c.slot<14 && !c.data.empty() && c.data.size()<=65536 && c.data.size()%16==0,"invalid constant buffer");
            UINT size=(static_cast<UINT>(c.data.size())+255u)&~255u;
            D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_UPLOAD; heap.CreationNodeMask=heap.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC desc{}; desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width=size; desc.Height=1; desc.DepthOrArraySize=1; desc.MipLevels=1; desc.SampleDesc.Count=1; desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            ComPtr<ID3D12Resource> b; check(t.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&b)),"create constant buffer");
            void* p=nullptr; D3D12_RANGE read{0,0}; check(b->Map(0,&read,&p),"map constant buffer"); std::memset(p,0,size); std::memcpy(p,c.data.data(),c.data.size()); b->Unmap(0,nullptr);
            D3D12_CONSTANT_BUFFER_VIEW_DESC cb{b->GetGPUVirtualAddress(),size}; t.device->CreateConstantBufferView(&cb,cpu(views.Get(),vi,i*142+c.slot)); constants.push_back(b);
        }
        for(const auto& r:stages[i]->resources) { require(r.slot<128,"SRV slot out of range"); auto v=srv(r.view); Gpu resource; if (i==1 && psOverride && r.slot==psSlot) resource=psOverride; else resource=t.upload(r.texture,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); require(resource.Get()!=nullptr,"texture upload failed"); t.keep.push_back(resource); t.device->CreateShaderResourceView(resource.Get(),&v,cpu(views.Get(),vi,i*142+14+r.slot)); }
        for(const auto& s:stages[i]->samplers) { require(s.slot<16,"sampler slot out of range"); const auto& a=s.desc; D3D12_SAMPLER_DESC b{}; b.Filter=static_cast<D3D12_FILTER>(a.Filter); b.AddressU=static_cast<D3D12_TEXTURE_ADDRESS_MODE>(a.AddressU); b.AddressV=static_cast<D3D12_TEXTURE_ADDRESS_MODE>(a.AddressV); b.AddressW=static_cast<D3D12_TEXTURE_ADDRESS_MODE>(a.AddressW); b.MipLODBias=a.MipLODBias; b.MaxAnisotropy=a.MaxAnisotropy; b.ComparisonFunc=static_cast<D3D12_COMPARISON_FUNC>(a.ComparisonFunc); std::copy(a.BorderColor,a.BorderColor+4,b.BorderColor); b.MinLOD=a.MinLOD; b.MaxLOD=a.MaxLOD; t.device->CreateSampler(&b,cpu(samplers.Get(),si,i*16+s.slot)); }
    }
    std::vector<D3D12_INPUT_ELEMENT_DESC> input; for(const auto& e:d.elements) { require(std::memchr(e.name,0,sizeof(e.name)) && e.slot==0,"invalid input element"); input.push_back({e.name,e.semanticIndex,static_cast<DXGI_FORMAT>(e.format),e.slot,e.offset,static_cast<D3D12_INPUT_CLASSIFICATION>(e.classification),e.step}); }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{}; p.pRootSignature=root.Get(); p.VS={d.vs.code.data(),d.vs.code.size()}; p.PS={d.ps.code.data(),d.ps.code.size()}; if(!d.gs.code.empty()) p.GS={d.gs.code.data(),d.gs.code.size()};
    p.InputLayout={input.data(),static_cast<UINT>(input.size())}; p.PrimitiveTopologyType=topology(d.topology); p.SampleMask=d.mask;
    if(d.topology==D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP || d.topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP || d.topology==D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ || d.topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ) {
        require(d.indexFormat==DXGI_FORMAT_R16_UINT || d.indexFormat==DXGI_FORMAT_R32_UINT,"invalid strip index format");
        p.IBStripCutValue=d.indexFormat==DXGI_FORMAT_R16_UINT?D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF:D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF;
    }
    const auto& r=d.raster; p.RasterizerState={static_cast<D3D12_FILL_MODE>(r.FillMode),static_cast<D3D12_CULL_MODE>(r.CullMode),r.FrontCounterClockwise,r.DepthBias,r.DepthBiasClamp,r.SlopeScaledDepthBias,r.DepthClipEnable,r.MultisampleEnable,r.AntialiasedLineEnable,0,D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF};
    p.BlendState.AlphaToCoverageEnable=d.blend.AlphaToCoverageEnable; p.BlendState.IndependentBlendEnable=d.blend.IndependentBlendEnable;
    for(UINT i=0;i<8;++i) { const auto& a=d.blend.RenderTarget[i]; auto& b=p.BlendState.RenderTarget[i]; b.BlendEnable=a.BlendEnable; b.LogicOpEnable=FALSE; b.SrcBlend=static_cast<D3D12_BLEND>(a.SrcBlend); b.DestBlend=static_cast<D3D12_BLEND>(a.DestBlend); b.BlendOp=static_cast<D3D12_BLEND_OP>(a.BlendOp); b.SrcBlendAlpha=static_cast<D3D12_BLEND>(a.SrcBlendAlpha); b.DestBlendAlpha=static_cast<D3D12_BLEND>(a.DestBlendAlpha); b.BlendOpAlpha=static_cast<D3D12_BLEND_OP>(a.BlendOpAlpha); b.LogicOp=D3D12_LOGIC_OP_NOOP; b.RenderTargetWriteMask=a.RenderTargetWriteMask; }
    const auto& z=d.depth; auto& ds=p.DepthStencilState; ds.DepthEnable=z.DepthEnable; ds.DepthWriteMask=static_cast<D3D12_DEPTH_WRITE_MASK>(z.DepthWriteMask); ds.DepthFunc=static_cast<D3D12_COMPARISON_FUNC>(z.DepthFunc); ds.StencilEnable=z.StencilEnable; ds.StencilReadMask=z.StencilReadMask; ds.StencilWriteMask=z.StencilWriteMask;
    auto face=[](const D3D11_DEPTH_STENCILOP_DESC& a) { return D3D12_DEPTH_STENCILOP_DESC{static_cast<D3D12_STENCIL_OP>(a.StencilFailOp),static_cast<D3D12_STENCIL_OP>(a.StencilDepthFailOp),static_cast<D3D12_STENCIL_OP>(a.StencilPassOp),static_cast<D3D12_COMPARISON_FUNC>(a.StencilFunc)}; }; ds.FrontFace=face(z.FrontFace); ds.BackFace=face(z.BackFace);
    p.NumRenderTargets=static_cast<UINT>(d.targets.size()); for(UINT i=0;i<p.NumRenderTargets;++i) p.RTVFormats[i]=d.targets[i].view.Format; p.DSVFormat=d.depthBefore.data.empty()?DXGI_FORMAT_UNKNOWN:d.dsv.Format;
    // Frozen textures are single-sampled; all bound outputs must agree.
    p.SampleDesc={1,0}; for(const auto& target:d.targets) require(target.before.desc.SampleDesc.Count==1 && target.before.desc.SampleDesc.Quality==0,"multisampled target unsupported"); if(!d.depthBefore.data.empty()) require(d.depthBefore.desc.SampleDesc.Count==1 && d.depthBefore.desc.SampleDesc.Quality==0,"multisampled depth unsupported");
    LARGE_INTEGER start{}, end{};
    if (psoTicks) require(QueryPerformanceCounter(&start) != 0, "QueryPerformanceCounter start failed");
    const HRESULT psoResult = t.device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pso));
    if (psoTicks) {
        require(QueryPerformanceCounter(&end) != 0 && end.QuadPart >= start.QuadPart, "QueryPerformanceCounter end failed");
        *psoTicks = end.QuadPart - start.QuadPart;
    }
    check(psoResult,"create graphics pipeline");
    t.list->SetGraphicsRootSignature(root.Get()); t.list->SetPipelineState(pso.Get()); ID3D12DescriptorHeap* heaps[]={views.Get(),samplers.Get()}; t.list->SetDescriptorHeaps(2,heaps);
    for(UINT i=0;i<3;++i) { t.list->SetGraphicsRootDescriptorTable(i*2,gpu(views.Get(),vi,i*142)); t.list->SetGraphicsRootDescriptorTable(i*2+1,gpu(samplers.Get(),si,i*16)); }
    t.list->OMSetBlendFactor(d.factor); t.list->OMSetStencilRef(d.reference); D3D12_VIEWPORT vp{d.viewport.TopLeftX,d.viewport.TopLeftY,d.viewport.Width,d.viewport.Height,d.viewport.MinDepth,d.viewport.MaxDepth}; t.list->RSSetViewports(1,&vp);
    D3D12_RECT rect=d.raster.ScissorEnable?D3D12_RECT{d.scissor.left,d.scissor.top,d.scissor.right,d.scissor.bottom}:D3D12_RECT{0,0,D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION,D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION}; t.list->RSSetScissorRects(1,&rect); t.list->IASetPrimitiveTopology(static_cast<D3D_PRIMITIVE_TOPOLOGY>(d.topology));
}
}

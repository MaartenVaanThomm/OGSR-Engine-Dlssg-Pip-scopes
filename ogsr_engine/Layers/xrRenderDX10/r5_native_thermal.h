#pragma once
// Author GPT-6.3 Astra (gpt-6.3-astra)
namespace r5::native {
// The deferred ID is the winner of the same coverage, alpha and depth tests.
// Resolve it before forward rendering, leaving the cold path's PSOs unchanged.
struct ThermalTarget {
    Microsoft::WRL::ComPtr<ID3D12Resource> image, blur;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv, srv;
    bool valid = false;
};

struct ThermalResolve {
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
    HRESULT prepare(ID3D12Device* device) {
        if (pipeline) return S_OK;
        static constexpr char shader[] = R"(
Texture2D<uint> ids : register(t0);
StructuredBuffer<float2> heat : register(t1);
cbuffer Ranges : register(b0) { uint4 starts; uint4 counts; };
float4 VS(uint i : SV_VertexID) : SV_Position {
    return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1);
}
float4 PS(float4 p : SV_Position) : SV_Target {
    uint id = ids.Load(int3(p.xy,0)), tag = id >> 28, i = id & 0x0fffffff;
    uint lane = tag == 8 ? 0 : tag == 12 ? 1 : tag == 14 ? 2 : 3;
    if ((lane == 3 && tag != 15) || i >= counts[lane]) return 0;
    float2 h = heat[starts[lane]+i];
    return h.x > 0 ? float4(h,0,1) : 0;
}
)";
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {1,&range};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[1].Descriptor = {1,0};
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants = {0,0,8};
        D3D12_ROOT_SIGNATURE_DESC desc{3,params};
        Microsoft::WRL::ComPtr<ID3DBlob> blob, vs, ps;
        HRESULT hr = D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr);
        if (FAILED(hr)) return hr;
        hr = device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(root.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = r5_shader::compile(shader,sizeof(shader)-1,"thermal",nullptr,nullptr,"VS","vs_5_0",0,0,&vs,nullptr);
        if (FAILED(hr)) return hr;
        hr = r5_shader::compile(shader,sizeof(shader)-1,"thermal",nullptr,nullptr,"PS","ps_5_0",0,0,&ps,nullptr);
        if (FAILED(hr)) return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(),ps->GetBufferSize()};
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        p.SampleMask = UINT_MAX;
        p.SampleDesc.Count = 1;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        return r5_shader::graphicsPipeline(device, &p,IID_PPV_ARGS(&pipeline));
    }
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& v, ID3D12Resource* ids, ThermalTarget& t) {
        HRESULT hr = prepare(device);
        if (FAILED(hr)) return hr;
        if (!t.image) {
            D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
            hr = device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(t.rtv.ReleaseAndGetAddressOf()));
            if (FAILED(hr)) return hr;
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            hr = device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(t.srv.ReleaseAndGetAddressOf()));
            if (FAILED(hr)) return hr;
            D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
            auto desc = ids->GetDesc();
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            hr = device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&t.image));
            if (FAILED(hr)) return hr;
            device->CreateRenderTargetView(t.image.Get(),nullptr,t.rtv->GetCPUDescriptorHandleForHeapStart());
        }
        device->CreateShaderResourceView(ids,nullptr,t.srv->GetCPUDescriptorHandleForHeapStart());
        level_model_surface::HeatTable table;
        table.append(0, v.modelSurface.rigid);
        table.append(1, v.modelSurface.skin);
        table.append(2, v.modelSurface.hands);
        table.append(3, v.equipmentBindings);
        auto& values = table.values;
        if (values.empty()) values.push_back({});
        UploadSlice upload{};
        const auto bytes = values.size()*sizeof(values[0]);
        hr = arena->upload(bytes,256,upload);
        if (FAILED(hr)) return hr;
        std::memcpy(upload.cpu,values.data(),bytes);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {ids,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        list->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        list->ResourceBarrier(1,&b);
        ID3D12DescriptorHeap* heaps[] = {t.srv.Get()};
        list->SetDescriptorHeaps(1,heaps);
        const auto handle = t.rtv->GetCPUDescriptorHandleForHeapStart();
        list->OMSetRenderTargets(1,&handle,FALSE,nullptr);
        D3D12_VIEWPORT vp{0,0,float(v.width),float(v.height),0,1};
        D3D12_RECT rect{0,0,LONG(v.width),LONG(v.height)};
        list->RSSetViewports(1,&vp);
        list->RSSetScissorRects(1,&rect);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootDescriptorTable(0,t.srv->GetGPUDescriptorHandleForHeapStart());
        list->SetGraphicsRootShaderResourceView(1,upload.gpu);
        list->SetGraphicsRoot32BitConstants(2,8,table.ranges.data(),0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3,1,0,0);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        t.valid = true;
        return S_OK;
    }
};
}

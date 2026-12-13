#include "format.h"
#include "history.h"
#include "lens_variant.h"
#include "transfer12.h"
#include "pipeline12.h"
#include "indirect12.h"
#include "../native12/fence_wait.h"
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#include <climits>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void check(HRESULT hr, const char* text) { if (FAILED(hr)) throw std::runtime_error(std::string(text) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr))); }
struct Event { HANDLE value = CreateEventW(nullptr, FALSE, FALSE, nullptr); ~Event() { if (value) CloseHandle(value); } };
ComPtr<ID3D12Resource> buffer(ID3D12Device* device, const frozen::Bytes& data) {
    require(!data.empty() && data.size() <= UINT_MAX, "invalid geometry buffer size");
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_UPLOAD; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{}; desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = data.size(); desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1; desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> result; check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&result)), "create geometry buffer");
    void* mapped = nullptr; D3D12_RANGE read{0, 0}; check(result->Map(0, &read, &mapped), "map geometry buffer"); std::memcpy(mapped, data.data(), data.size()); result->Unmap(0, nullptr); return result;
}
void geometry(const frozen::Draw& d) {
    require(d.indexFormat == DXGI_FORMAT_R16_UINT || d.indexFormat == DXGI_FORMAT_R32_UINT, "invalid index format");
    const size_t unit = d.indexFormat == DXGI_FORMAT_R16_UINT ? 2 : 4;
    require(d.ibOffset % unit == 0 && d.ibOffset <= d.ib.size() && d.start <= (d.ib.size() - d.ibOffset) / unit && d.count <= (d.ib.size() - d.ibOffset) / unit - d.start, "index buffer range invalid");
    require(d.stride && d.vbOffset < d.vb.size() && d.vb.size() <= UINT_MAX && d.ib.size() <= UINT_MAX, "invalid vertex buffer");
    for (size_t i = 0; i < d.count; ++i) {
        unsigned int index = 0; std::memcpy(&index, d.ib.data() + d.ibOffset + (size_t(d.start) + i) * unit, unit);
        const int64_t vertex = int64_t(index) + d.base;
        require(vertex >= 0 && uint64_t(vertex) < (d.vb.size() - d.vbOffset) / d.stride, "vertex index out of range");
    }
}
D3D12_RENDER_TARGET_VIEW_DESC rtv(const frozen::Target& t) {
    D3D12_RENDER_TARGET_VIEW_DESC v{}; v.Format = t.view.Format;
    if (t.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) { v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D; v.Texture2D.MipSlice = t.view.Texture2D.MipSlice; require(v.Texture2D.MipSlice < t.before.desc.MipLevels, "invalid RTV mip"); }
    else if (t.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY) { v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY; auto a = t.view.Texture2DArray; require(a.MipSlice < t.before.desc.MipLevels && a.ArraySize && a.FirstArraySlice < t.before.desc.ArraySize && a.ArraySize <= t.before.desc.ArraySize - a.FirstArraySlice, "invalid RTV array"); v.Texture2DArray.MipSlice = a.MipSlice; v.Texture2DArray.FirstArraySlice = a.FirstArraySlice; v.Texture2DArray.ArraySize = a.ArraySize; }
    else throw std::runtime_error("unsupported RTV dimension"); return v;
}
D3D12_DEPTH_STENCIL_VIEW_DESC dsv(const frozen::Draw& d) {
    D3D12_DEPTH_STENCIL_VIEW_DESC v{}; v.Format = d.dsv.Format; v.Flags = static_cast<D3D12_DSV_FLAGS>(d.dsv.Flags);
    require(d.dsv.Flags == 0, "read-only DSV unsupported");
    if (d.dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D) { v.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D; v.Texture2D.MipSlice = d.dsv.Texture2D.MipSlice; require(v.Texture2D.MipSlice < d.depthBefore.desc.MipLevels, "invalid DSV mip"); }
    else if (d.dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY) { v.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY; auto a = d.dsv.Texture2DArray; require(a.MipSlice < d.depthBefore.desc.MipLevels && a.ArraySize && a.FirstArraySlice < d.depthBefore.desc.ArraySize && a.ArraySize <= d.depthBefore.desc.ArraySize - a.FirstArraySlice, "invalid DSV array"); v.Texture2DArray.MipSlice = a.MipSlice; v.Texture2DArray.FirstArraySlice = a.FirstArraySlice; v.Texture2DArray.ArraySize = a.ArraySize; }
    else throw std::runtime_error("unsupported DSV dimension"); return v;
}
bool debug(ID3D12InfoQueue* q) {
    bool bad = false;
    for (UINT64 i = 0; i < q->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) { SIZE_T n = 0; check(q->GetMessage(i, nullptr, &n), "debug message size"); std::vector<char> storage(n); auto m = reinterpret_cast<D3D12_MESSAGE*>(storage.data()); check(q->GetMessage(i, m, &n), "debug message"); if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) { std::cerr << "D3D12 " << (m->Severity == D3D12_MESSAGE_SEVERITY_WARNING ? "warning: " : "error: ") << m->pDescription << '\n'; if (m->Severity != D3D12_MESSAGE_SEVERITY_WARNING) bad = true; } }
    return bad;
}
void stationaryProfile(const frozen::Draw& d) {
    require(d.view == 1 && d.ordinal != UINT_MAX && d.targets.size() == 4, "stationary velocity requires main opaque draw with four targets");
    require(d.viewport.TopLeftX == 0 && d.viewport.TopLeftY == 0 && d.viewport.Width == 2560 && d.viewport.Height == 1440 && d.viewport.MinDepth == 0 && d.viewport.MaxDepth == 1, "stationary velocity requires full viewport");
    const DXGI_FORMAT formats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM};
    auto texture = [](const frozen::Texture& t, DXGI_FORMAT format) {
        const auto& x = t.desc;
        return x.Width == 2560 && x.Height == 1440 && x.MipLevels == 1 && x.ArraySize == 1 && x.Format == format && x.SampleDesc.Count == 1 && x.SampleDesc.Quality == 0 && t.data.size() == 1;
    };
    for (size_t i = 0; i < 4; ++i) {
        const auto& t = d.targets[i];
        require(texture(t.before, formats[i]) && texture(t.after, formats[i]) && t.view.Format == formats[i] && t.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && t.view.Texture2D.MipSlice == 0, "stationary velocity target profile mismatch");
    }
    require(texture(d.depthBefore, DXGI_FORMAT_R24G8_TYPELESS) && texture(d.depthAfter, DXGI_FORMAT_R24G8_TYPELESS) && d.dsv.Format == DXGI_FORMAT_D24_UNORM_S8_UINT && d.dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D && d.dsv.Texture2D.MipSlice == 0 && d.dsv.Flags == 0, "stationary velocity depth profile mismatch");
}
bool sameTexture(const frozen::Texture& a, const frozen::Texture& b) {
    const auto& x = a.desc; const auto& y = b.desc;
    return x.Width == y.Width && x.Height == y.Height && x.MipLevels == y.MipLevels && x.ArraySize == y.ArraySize &&
        x.Format == y.Format && x.SampleDesc.Count == y.SampleDesc.Count && x.SampleDesc.Quality == y.SampleDesc.Quality &&
        x.Usage == y.Usage && x.BindFlags == y.BindFlags && x.CPUAccessFlags == y.CPUAccessFlags && x.MiscFlags == y.MiscFlags;
}
bool sameRtv(const D3D11_RENDER_TARGET_VIEW_DESC& a, const D3D11_RENDER_TARGET_VIEW_DESC& b) {
    if (a.Format != b.Format || a.ViewDimension != b.ViewDimension) return false;
    if (a.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) return a.Texture2D.MipSlice == b.Texture2D.MipSlice;
    if (a.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY) return a.Texture2DArray.MipSlice == b.Texture2DArray.MipSlice &&
        a.Texture2DArray.FirstArraySlice == b.Texture2DArray.FirstArraySlice && a.Texture2DArray.ArraySize == b.Texture2DArray.ArraySize;
    return false;
}
bool sameDsv(const D3D11_DEPTH_STENCIL_VIEW_DESC& a, const D3D11_DEPTH_STENCIL_VIEW_DESC& b) {
    if (a.Format != b.Format || a.ViewDimension != b.ViewDimension || a.Flags != b.Flags) return false;
    if (a.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D) return a.Texture2D.MipSlice == b.Texture2D.MipSlice;
    if (a.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY) return a.Texture2DArray.MipSlice == b.Texture2DArray.MipSlice &&
        a.Texture2DArray.FirstArraySlice == b.Texture2DArray.FirstArraySlice && a.Texture2DArray.ArraySize == b.Texture2DArray.ArraySize;
    return false;
}
// Pair only the first opaque submissions of one native-resolution frame.
// The live renderer starts each view with D24=1, S8=0. Prove that premise
// against the archives before substituting a clear for the main upload.
void depthPair(const frozen::Draw& pip, const frozen::Draw& main) {
    require(pip.view == 0 && main.view == 1 && pip.frame == main.frame &&
        pip.ordinal == 0 && main.ordinal == 0, "expected same-frame PiP and main ordinal zero");
    stationaryProfile(main);
    require(sameDsv(pip.dsv, main.dsv) && sameTexture(pip.depthBefore, pip.depthAfter) &&
        sameTexture(pip.depthAfter, main.depthBefore) && sameTexture(main.depthBefore, main.depthAfter),
        "cross-view depth descriptors differ");
    const auto& data = main.depthBefore.data.front();
    require(data.size() == 2560u * 1440 * 4 && pip.depthBefore.data == main.depthBefore.data &&
        pip.depthAfter.data != main.depthBefore.data, "missing observable PiP depth transition");
    for (size_t i = 0; i < data.size(); i += 4)
        require(data[i] == 255 && data[i+1] == 255 && data[i+2] == 255 && !data[i+3],
            "archive does not start with the expected D24S8 clear");
}
void sequence(const std::vector<frozen::Draw>& draws) {
    for (size_t i = 0; i < draws.size(); ++i) {
        const auto& d = draws[i];
        require(d.ordinal < UINT_MAX - 2, "sequence requires opaque ordinals");
        if (!i) continue;
        const auto& prev = draws[i - 1];
        require(prev.ordinal < UINT_MAX - 1 && d.ordinal == prev.ordinal + 1 && d.frame == prev.frame && d.view == prev.view, "sequence frame, view or ordinal mismatch");
        require(d.targets.size() == prev.targets.size(), "sequence target count changed");
        for (size_t j = 0; j < d.targets.size(); ++j) {
            const auto& a = prev.targets[j]; const auto& b = d.targets[j];
            require(sameRtv(a.view, b.view) && sameTexture(a.before, a.after) && sameTexture(a.after, b.before) && sameTexture(b.before, b.after), "sequence target descriptor changed");
            require(a.after.data == b.before.data, "sequence target bytes differ");
        }
        const bool hasDepth = !prev.depthBefore.data.empty();
        require(hasDepth == !d.depthBefore.data.empty(), "sequence depth presence changed");
        if (hasDepth) {
            require(sameDsv(prev.dsv, d.dsv) && sameTexture(prev.depthBefore, prev.depthAfter) && sameTexture(prev.depthAfter, d.depthBefore) && sameTexture(d.depthBefore, d.depthAfter), "sequence depth descriptor changed");
            require(prev.depthAfter.data == d.depthBefore.data, "sequence depth bytes differ");
        } else require(prev.depthAfter.data.empty() && d.depthAfter.data.empty(), "sequence depth presence changed");
    }
}
void sourceProfile(const frozen::Draw& source, const frozen::Draw& lens, UINT slot) {
    require(source.frame == lens.frame && source.view == 0 && source.ordinal == UINT_MAX - 2 && source.targets.size() == 1, "invalid source capture");
    require(lens.view == 1 && lens.ordinal == UINT_MAX - 1 && !lens.gs.code.empty(), "invalid lens capture");
    const frozen::Resource* selected = nullptr;
    for (const auto& r : lens.ps.resources) if (r.slot == slot) { require(!selected, "duplicate lens PS slot"); selected = &r; }
    require(selected != nullptr, "lens PS slot not captured");
    const auto& target = source.targets[0];
    require(sameTexture(target.before, target.after) && sameTexture(target.after, selected->texture) && target.after.data == selected->texture.data, "source and lens texture differ");
}
void colourProfile(const frozen::Draw& d) {
    require(d.targets.size() == 1, "linked colour requires one target per stage");
    const auto& t = d.targets[0];
    const auto valid = [](const frozen::Texture& x) {
        const auto& d = x.desc;
        return d.Width == 2560 && d.Height == 1440 && d.MipLevels == 1 && d.ArraySize == 1 &&
            d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT && d.SampleDesc.Count == 1 &&
            d.SampleDesc.Quality == 0 && x.data.size() == 1 && x.data[0].size() == size_t(2560) * 1440 * 8;
    };
    require(valid(t.before) && valid(t.after) && t.view.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
        t.view.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && t.view.Texture2D.MipSlice == 0,
        "linked colour target profile mismatch");
    require(t.before.data != t.after.data, "linked colour original pass unchanged");
}
void runIteration(const std::vector<frozen::Draw>& draws, bool skip, bool stationaryVelocity, bool movingVelocity, ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Fence* fence, HANDLE event, UINT64& serial, bool sourceMode, UINT slot, bool poison, bool linkedColour, bool reuseDepth, bool omitClear, UINT iteration, LONGLONG frequency, const frozen::IndirectFile* indirectFile = nullptr, const std::vector<int>* indirectRows = nullptr, const std::vector<frozen::IndirectExpect>* indirectExpect = nullptr, ID3DBlob* cullCode = nullptr) {
    const auto& first = draws.front();
    ComPtr<ID3D12CommandAllocator> allocator; check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "create allocator");
    ComPtr<ID3D12GraphicsCommandList> list; check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create command list");
    frozen::Transfers t{device, list.Get()};
    ComPtr<ID3D12DescriptorHeap> rh, dh, sourceRtvHeap;
    std::vector<frozen::Gpu> targets; std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> handles;
    frozen::Gpu depth, sourceTexture; D3D12_CPU_DESCRIPTOR_HANDLE depthHandle{};
    auto initOutputs = [&](const frozen::Draw& d, bool retainDepth = false) {
        targets.clear(); handles.clear(); rh.Reset();
        if (!retainDepth) { depth.Reset(); dh.Reset(); }
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = static_cast<UINT>(d.targets.size());
        if (hd.NumDescriptors) check(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rh)), "create RTV heap");
        for (const auto& target : d.targets) { auto view = rtv(target); auto tex = t.upload(target.before, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET); auto handle = rh->GetCPUDescriptorHandleForHeapStart(); handle.ptr += SIZE_T(handles.size()) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); device->CreateRenderTargetView(tex.Get(), &view, handle); targets.push_back(tex); handles.push_back(handle); }
        if (!retainDepth && !d.depthBefore.data.empty()) { auto view = dsv(d); hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV; hd.NumDescriptors = 1; check(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dh)), "create DSV heap"); depth = t.upload(d.depthBefore, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE); depthHandle = dh->GetCPUDescriptorHandleForHeapStart(); device->CreateDepthStencilView(depth.Get(), &view, depthHandle); }
    };
    initOutputs(first);
    // The cull kernel runs once per iteration before any graphics state is
    // bound. Its output buffer stays in INDIRECT_ARGUMENT state for the
    // whole draw loop and is copied back only after the last draw.
    std::unique_ptr<frozen::IndirectState> indirect;
    ComPtr<ID3D12CommandSignature> indirectSig;
    if (indirectFile) {
        require(indirectRows && indirectExpect && cullCode, "missing indirect cull resources");
        require(indirectRows->size() == draws.size(), "indirect row map does not cover every draw");
        indirect = std::make_unique<frozen::IndirectState>(device, list.Get(), *indirectFile, *indirectExpect, cullCode);
    }
    std::vector<unsigned char> previousVelocity;
    for (size_t index = 0; index < draws.size(); ++index) {
        const auto& draw = draws[index];
        geometry(draw); require(draw.targets.size() <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT, "too many targets"); require(!draw.targets.empty() || !draw.depthBefore.data.empty(), "no outputs"); require(!draw.depthBefore.data.empty() || draw.depthAfter.data.empty(), "missing initial depth");
        std::cout << "draw ordinal=" << draw.ordinal << " view=" << draw.view << " GS bytes=" << draw.gs.code.size() << '\n';
        frozen::Pipeline p;
        auto vb = buffer(device, draw.vb), ib = buffer(device, draw.ib);
        D3D12_VERTEX_BUFFER_VIEW vv{vb->GetGPUVirtualAddress() + draw.vbOffset, static_cast<UINT>(draw.vb.size() - draw.vbOffset), draw.stride};
        D3D12_INDEX_BUFFER_VIEW iv{ib->GetGPUVirtualAddress() + draw.ibOffset, static_cast<UINT>(draw.ib.size() - draw.ibOffset), draw.indexFormat}; list->IASetVertexBuffers(0, 1, &vv); list->IASetIndexBuffer(&iv);
        list->OMSetRenderTargets(static_cast<UINT>(handles.size()), handles.data(), FALSE, depth ? &depthHandle : nullptr);
        LONGLONG psoTicks = 0;
        p.bind(t, draw, sourceMode && index == 1 ? sourceTexture.Get() : nullptr, slot, frequency ? &psoTicks : nullptr);
        if (frequency) std::cout << "diagnostic_pso iteration=" << iteration << " draw_index=" << index << " ordinal=" << draw.ordinal << " view=" << draw.view << " ticks=" << psoTicks << " frequency=" << frequency << '\n';
        // Requested draws replay through ExecuteIndirect at their original
        // state boundary; every other draw keeps the direct path. --skip-draw
        // zeroes the final requested draw's index count up front, so the
        // indirect call still issues once but renders nothing.
        const int indirectRow = indirect ? (*indirectRows)[index] : -1;
        if (indirectRow >= 0) {
            if (!indirectSig) indirectSig = frozen::make_indirect_signature(device);
            indirect->execute(list.Get(), static_cast<size_t>(indirectRow), indirectSig.Get());
        }
        else if (!(skip && index + 1 == draws.size())) list->DrawIndexedInstanced(draw.count, 1, draw.start, draw.base, 0);
        for (size_t i = 0; i < targets.size(); ++i) t.readback(targets[i].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, draw.targets[i].before, draw.targets[i].after, "target " + std::to_string(i));
        if (depth) t.readback(depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, draw.depthBefore, draw.depthAfter, "depth");
        if (reuseDepth && index == 0) {
            // readback() restores DEPTH_WRITE. Copy the reset result before any
            // main draw can overwrite stale PiP pixels and hide a missed clear.
            if (!omitClear) list->ClearDepthStencilView(depthHandle,
                D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.f, 0, 0, nullptr);
            t.readback(depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
                draw.depthAfter, draws[1].depthBefore, "view reset");
        }
        if (indirect && index + 1 == draws.size()) indirect->finish(list.Get());
        check(list->Close(), "close command list"); ID3D12CommandList* lists[]{list.Get()}; queue->ExecuteCommandLists(1, lists); native12::retire(queue, fence, device, event, ++serial);
        // Every requested draw must be visible with archived arguments before
        // the pixel comparison runs; under --skip-draw the suppressed final
        // draw still validates here and faults on the pixels instead.
        if (indirect && index + 1 == draws.size()) indirect->validate();
        t.compare(stationaryVelocity, stationaryVelocity ? &previousVelocity : nullptr, movingVelocity && (!reuseDepth || index == 1), linkedColour ? &draw : nullptr);
        if (index + 1 < draws.size()) {
            t.outputs.clear(); t.keep.clear();
            check(allocator->Reset(), "reset allocator"); check(list->Reset(allocator.Get(), nullptr), "reset command list");
            if (reuseDepth) initOutputs(draws[1], true);
            if (sourceMode && index == 0) {
                sourceTexture = targets[0]; sourceRtvHeap = rh;
                if (poison) { const FLOAT magenta[]{1, 0, 1, 1}; list->ClearRenderTargetView(handles[0], magenta, 0, nullptr); }
                D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition.pResource = sourceTexture.Get(); barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                list->ResourceBarrier(1, &barrier);
                initOutputs(draws[1]);
            }
        }
    }
}
void run(const std::vector<frozen::Draw>& draws, bool skip, bool stationaryVelocity, bool movingVelocity, ID3D12Device* device, ID3D12InfoQueue* info, IDXGIAdapter1* adapter, UINT repeat, bool sourceMode, UINT slot, bool poison, bool linkedColour, bool reuseDepth, bool omitClear, const frozen::IndirectFile* indirectFile = nullptr, const std::vector<int>* indirectRows = nullptr, const std::vector<frozen::IndirectExpect>* indirectExpect = nullptr) {
    ComPtr<ID3D12CommandQueue> queue; D3D12_COMMAND_QUEUE_DESC q{}; q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT; check(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "create queue");
    ComPtr<ID3D12Fence> fence; check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create fence");
    Event event; require(event.value != nullptr, "create fence event failed");
    ComPtr<IDXGIAdapter3> memoryAdapter; LARGE_INTEGER frequency{};
    if (repeat > 1) {
        check(adapter->QueryInterface(IID_PPV_ARGS(&memoryAdapter)), "IDXGIAdapter3 required for repeat measurements");
        require(QueryPerformanceFrequency(&frequency) != 0 && frequency.QuadPart > 0, "QueryPerformanceFrequency failed");
    }
    UINT completed = 0; UINT64 serial = 0;
    // Compile once per run so shader typos fail before any draw executes.
    ComPtr<ID3DBlob> cull;
    if (indirectFile) cull = frozen::compile_indirect_cull();
    try {
        for (UINT i = 0; i < repeat; ++i) {
            std::cout << "iteration " << (i + 1) << "/" << repeat << '\n';
            runIteration(draws, skip, stationaryVelocity, movingVelocity, device, queue.Get(), fence.Get(), event.value, serial, sourceMode, slot, poison, linkedColour, reuseDepth, omitClear, i + 1, frequency.QuadPart, indirectFile, indirectRows, indirectExpect, cull.Get());
            if (repeat > 1) {
                const UINT64 completedFence = fence->GetCompletedValue();
                require(completedFence != UINT64_MAX && completedFence >= serial, "completed fence unavailable after iteration release");
                PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb = sizeof(memory);
                require(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != 0, "GetProcessMemoryInfo failed");
                DXGI_QUERY_VIDEO_MEMORY_INFO local{}, nonlocal{};
                check(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local), "query local video memory");
                check(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonlocal), "query nonlocal video memory");
                std::cout << "diagnostic_memory iteration=" << (i + 1) << " completed_fence=" << completedFence
                    << " private_bytes=" << memory.PrivateUsage << " local_bytes=" << local.CurrentUsage
                    << " nonlocal_bytes=" << nonlocal.CurrentUsage << '\n';
            }
            ++completed;
            const bool bad = debug(info);
            info->ClearStoredMessages();
            require(!bad, "D3D12 debug errors after iteration release");
        }
    } catch (...) {
        std::cout << "iterations completed=" << completed << "/" << repeat << " final fence=" << serial << '\n';
        throw;
    }
    std::cout << "iterations completed=" << completed << "/" << repeat << " final fence=" << serial << '\n';
}
}
int wmain(int argc, wchar_t** argv) {
    const wchar_t* variant = nullptr;
    bool gbv = false, lensOnly = false;
    bool skip = false, history = false, stationaryVelocity = false, valid = argc >= 2, poison = false, hasSlot = false, linkedColour = false, movingVelocity = false;
    const wchar_t* pipPath = nullptr; bool omitClear = false;
    const wchar_t* indirectPath = nullptr;
    const wchar_t* sourcePath = nullptr; UINT slot = 0, repeat = 1; bool hasRepeat = false;
    std::vector<const wchar_t*> paths; if (argc >= 2) paths.push_back(argv[1]);
    for (int i = 2; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--lens-ps") {
            if (variant || i+1 >= argc || std::wstring(argv[i+1]).rfind(L"--",0)==0) valid=false;
            else variant=argv[++i];
            continue;
        }
        if (arg == L"--repeat") { if (hasRepeat || i + 1 >= argc) { valid = false; continue; } hasRepeat = true; std::wstring value = argv[++i]; if (value.empty() || value.find_first_not_of(L"0123456789") != std::wstring::npos || value.size() > 2) valid = false; else { repeat = static_cast<UINT>(std::stoul(value)); if (repeat < 1 || repeat > 32) valid = false; } continue; }
        if (arg == L"--pip-depth") {
            if (pipPath || i + 1 >= argc || std::wstring(argv[i + 1]).rfind(L"--", 0) == 0) valid = false;
            else pipPath = argv[++i];
            continue;
        }
        if (arg == L"--indirect") {
            if (indirectPath || i + 1 >= argc || std::wstring(argv[i + 1]).rfind(L"--", 0) == 0) valid = false;
            else indirectPath = argv[++i];
            continue;
        }
        if (arg == L"--source") { if (sourcePath || i + 1 >= argc || std::wstring(argv[i + 1]).rfind(L"--", 0) == 0) valid = false; else sourcePath = argv[++i]; continue; }
        if (arg == L"--slot") { if (hasSlot || i + 1 >= argc) { valid = false; continue; } hasSlot = true; std::wstring value = argv[++i]; if (value.empty() || value.find_first_not_of(L"0123456789") != std::wstring::npos || value.size() > 3) valid = false; else { slot = static_cast<UINT>(std::stoul(value)); if (slot >= 128) valid = false; } continue; }
        if (arg == L"--next") { if (i + 1 >= argc || paths.size() >= 8 || std::wstring(argv[i + 1]).rfind(L"--", 0) == 0) valid = false; else paths.push_back(argv[++i]); continue; }
        bool* flag = arg == L"--lens-colour" ? &lensOnly : arg == L"--gbv" ? &gbv : arg == L"--omit-clear" ? &omitClear : arg == L"--poison-source" ? &poison : arg == L"--skip-draw" ? &skip : arg == L"--current-as-history" ? &history : arg == L"--stationary-velocity" ? &stationaryVelocity : arg == L"--moving-velocity" ? &movingVelocity : arg == L"--linked-colour" ? &linkedColour : nullptr;
        if (!flag || *flag) valid = false; else *flag = true;
    }
    if (lensOnly && (paths.size()!=1 || sourcePath || pipPath || linkedColour || stationaryVelocity || movingVelocity || history)) valid=false;
    if (variant && (!linkedColour || poison || skip)) valid=false;
    if (!valid || (omitClear && !pipPath) || (pipPath && (sourcePath || stationaryVelocity || history || skip || paths.size()!=1)) || (skip && history) || (sourcePath != nullptr) != hasSlot || (poison && (!sourcePath || skip)) || (sourcePath && (paths.size() != 1 || history || stationaryVelocity || movingVelocity)) || (linkedColour && !sourcePath) || (movingVelocity && (stationaryVelocity || paths.size() != 1)) || (indirectPath && (lensOnly || variant || pipPath || sourcePath || hasSlot || poison || linkedColour || history || movingVelocity || omitClear))) { std::wcerr << L"usage: frozen12 <lens> --lens-colour [--skip-draw] | frozen12 <main> --pip-depth <pip> [--moving-velocity] [--omit-clear] | <file> [--next <file> ...] [--skip-draw | --current-as-history] [--stationary-velocity | --moving-velocity] | <lens> --source <file> --slot <N> [--linked-colour [--lens-ps <donor>]] [--poison-source | --skip-draw] [--repeat <1..32>] [--gbv] | <file> [--next <file> ...] --indirect <slots> [--skip-draw] [--stationary-velocity] [--gbv] [--repeat <1..32>]\n"; return 2; }
    ComPtr<ID3D12InfoQueue> info; int result = 1;
    try {
        if (repeat > 1) {
            SetLastError(ERROR_SUCCESS);
            const DWORD dumpLength = GetEnvironmentVariableW(L"OGSR_COLOUR_DUMP_BASE", nullptr, 0);
            require(!dumpLength && GetLastError() == ERROR_ENVVAR_NOT_FOUND, "--repeat greater than 1 is incompatible with OGSR_COLOUR_DUMP_BASE");
        }
        std::vector<frozen::Draw> draws; for (const auto* path : paths) draws.push_back(frozen::read(path));
        if (lensOnly) {
            const auto& lens=draws.front();
            require(lens.view==1 && lens.ordinal==UINT_MAX-1 && !lens.gs.code.empty(), "standalone lens archive required");
            linkedColour=true; // Same pixel limits, without replacing the archived input.
        }
        if (variant) frozen::substitute_lens(draws.front(), frozen::read(variant));
        if (sourcePath) { auto source = frozen::read(sourcePath); sourceProfile(source, draws[0], slot); draws.insert(draws.begin(), std::move(source)); }
        else if (draws.size() > 1) sequence(draws);
        for (auto& draw : draws) { if (stationaryVelocity || movingVelocity) stationaryProfile(draw); if (linkedColour) colourProfile(draw); if (history) frozen::current_as_history(draw); }
        if (pipPath) {
            auto pip = frozen::read(pipPath);
            depthPair(pip, draws.front());
            draws.insert(draws.begin(), std::move(pip));
        }
        // The slot manifest names a contiguous static range by archive frame
        // and ordinals; it must match before the device is even created.
        frozen::IndirectFile indirectFile; std::vector<int> indirectRows; std::vector<frozen::IndirectExpect> indirectExpect;
        if (indirectPath) {
            indirectFile = frozen::parse_indirect(frozen::read_ascii(indirectPath));
            std::vector<std::uint32_t> archived;
            for (const auto& draw : draws) archived.push_back(draw.ordinal);
            indirectRows = frozen::match_indirect(indirectFile, draws.front().frame, archived);
            for (std::size_t r = 0; r < indirectFile.rows.size(); ++r) {
                const auto& row = indirectFile.rows[r];
                const frozen::Draw* found = nullptr;
                for (const auto& draw : draws) if (draw.ordinal == row.ordinal) { found = &draw; break; }
                require(found != nullptr, "indirect ordinal has no archived draw");
                frozen::IndirectExpect expect;
                expect.ordinal = row.ordinal; expect.leaf = row.leaf;
                expect.indexCount = found->count; expect.instanceCount = 1;
                expect.startIndex = found->start; expect.baseVertex = found->base; expect.startInstance = 0;
                // --skip-draw suppresses the final draw by issuing it with a
                // zero index count, so the pixel comparison faults instead.
                if (skip && found == &draws.back()) expect.indexCount = 0;
                indirectExpect.push_back(expect);
            }
        }
        ComPtr<ID3D12Debug> layer; check(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "D3D12 debug layer required"); layer->EnableDebugLayer();
        if (gbv) {
            ComPtr<ID3D12Debug1> validation;
            check(layer.As(&validation), "GPU-based validation unavailable");
            validation->SetEnableGPUBasedValidation(TRUE);
            std::cout << "D3D12 GPU-based validation enabled (exclude from timing)\n";
        }
        ComPtr<IDXGIFactory4> factory; check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory"); ComPtr<IDXGIAdapter1> adapter; ComPtr<ID3D12Device> device;
        for (UINT i = 0;; ++i) { ComPtr<IDXGIAdapter1> candidate; HRESULT hr = factory->EnumAdapters1(i, &candidate); if (hr == DXGI_ERROR_NOT_FOUND) break; check(hr, "enumerate adapters"); DXGI_ADAPTER_DESC1 desc{}; check(candidate->GetDesc1(&desc), "adapter description"); if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue; if (SUCCEEDED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) { adapter = candidate; std::wcout << L"adapter: " << desc.Description << L'\n'; break; } }
        require(device != nullptr, "no hardware D3D12 adapter"); check(device.As(&info), "D3D12 info queue required"); run(draws, skip, stationaryVelocity, movingVelocity, device.Get(), info.Get(), adapter.Get(), repeat, sourcePath != nullptr, slot, poison, linkedColour, pipPath != nullptr, omitClear, indirectPath ? &indirectFile : nullptr, indirectPath ? &indirectRows : nullptr, indirectPath ? &indirectExpect : nullptr); result = 0;
    } catch (const std::exception& e) { std::cerr << "replay failed: " << e.what() << '\n'; }
    // Also inspect messages when comparison throws before the iteration drain.
    if (info) try {
        const bool bad = debug(info.Get());
        std::cout << "D3D12 final queue errors=" << (bad ? "yes" : "no") << '\n';
        if (bad) result = 1;
    } catch (const std::exception& e) { std::cerr << "debug queue failed: " << e.what() << '\n'; result = 1; }
    return result;
}

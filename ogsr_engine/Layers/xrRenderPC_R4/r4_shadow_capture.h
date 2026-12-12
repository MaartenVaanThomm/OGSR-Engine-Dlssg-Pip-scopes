// Included once from the non-PCH freeze bridge, alongside the proof registry.
#include "r4_shadow_inputs.h"
#include <array>
namespace r4shadow {
namespace {
using Microsoft::WRL::ComPtr;
struct Probe {
    frozen::Draw draw;
    unsigned ordinal = 0;
    bool active = false, pending = false, copied = false, failed = false;
    ComPtr<ID3D11Buffer> vb, ib, cb[14];
    ComPtr<ID3D11Texture2D> original, before, after;
    std::string proof;
};
std::array<Probe, 64> probes;
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void stageBuffer(ID3D11DeviceContext* ctx, ID3D11Device* dev, ID3D11Buffer* src, ComPtr<ID3D11Buffer>& out) {
    D3D11_BUFFER_DESC desc{};
    src->GetDesc(&desc);
    check(desc.ByteWidth && desc.ByteWidth <= 256u*1024*1024, "buffer size");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = desc.StructureByteStride = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(SUCCEEDED(dev->CreateBuffer(&desc, nullptr, &out)), "buffer staging");
    ctx->CopyResource(out.Get(), src);
}
frozen::Bytes read(ID3D11DeviceContext* ctx, ID3D11Resource* src, size_t width, size_t height) {
    frozen::Bytes out(width * height);
    D3D11_MAPPED_SUBRESOURCE map{};
    check(SUCCEEDED(ctx->Map(src, 0, D3D11_MAP_READ, 0, &map)), "readback");
    bool valid = height == 1 || map.RowPitch >= width;
    if (valid) for (size_t y=0; y<height; ++y)
        std::memcpy(out.data()+y*width, static_cast<const unsigned char*>(map.pData)+y*map.RowPitch, width);
    ctx->Unmap(src, 0);
    check(valid, "row pitch");
    return out;
}
frozen::Bytes readBuffer(ID3D11DeviceContext* ctx, ID3D11Buffer* src) {
    D3D11_BUFFER_DESC desc{};
    src->GetDesc(&desc);
    return read(ctx, src, desc.ByteWidth, 1);
}
}
void begin(unsigned id, unsigned frame, bool pip) {
    if (id >= probes.size() || !vkproof::active() || !frozen::enabled() ||
        r4freeze::environment(L"OGSR_VK_SHADOW") != L"1") return;
    auto& p = probes[id];
    p = Probe{};
    p.active = true;
    p.draw.frame = frame;
    p.draw.view = pip ? 0 : 1;
}
bool wanted(unsigned id) { return id < probes.size() && probes[id].active; }
void reject(unsigned id, const char* reason) {
    auto& p = probes[id];
    p.active = false;
    p.failed = true;
    Msg("R4SHADOW error %u %u %s", p.draw.frame, p.draw.view, reason);
}
bool record(unsigned id, const Inputs& in) {
    auto& p = probes[id];
    auto& d = p.draw;
    try {
        d.ordinal = p.ordinal++;
        if (in.count < 300) return false;
        check(in.context->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED && in.dsv, "context or DSV");
        check(frozen::shader(in.vs,d.vs.code) && frozen::shader(in.ps,d.ps.code), "shader metadata");
        const auto ps = vkproof::stage(id,'p',in.ps,&d.ps.code);
        if (ps.find("stage\tdumb\t") != 0) return false;
        p.proof = vkproof::snapshot(id,in.vs,in.ps,nullptr,&d);
        check(frozen::layout(in.layout,d.elements), "layout metadata");
        d.count=in.count; d.start=in.start; d.base=in.base; d.stride=in.stride;
        d.indexFormat=DXGI_FORMAT_R16_UINT; d.topology=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        d.depth=in.depth; d.reference=in.stencil; d.blend=in.blend; d.mask=in.mask;
        std::memcpy(d.factor,in.factor,sizeof(d.factor));
        d.raster=in.raster; d.viewport=in.viewport; d.scissor=in.scissor;
        in.dsv->GetDesc(&d.dsv);
        ComPtr<ID3D11Resource> src;
        in.dsv->GetResource(&src);
        check(SUCCEEDED(src.As(&p.original)), "depth resource");
        D3D11_TEXTURE2D_DESC desc{};
        p.original->GetDesc(&desc);
        check(desc.Format == DXGI_FORMAT_R24G8_TYPELESS && desc.Width == 2048 && desc.Height == 2048 &&
            desc.ArraySize == 1 && desc.MipLevels == 1 && desc.SampleDesc.Count == 1 &&
            d.dsv.Format == DXGI_FORMAT_D24_UNORM_S8_UINT && d.dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D &&
            !d.dsv.Flags && !d.dsv.Texture2D.MipSlice, "unexpected sun0 depth");
        check(!d.viewport.TopLeftX && !d.viewport.TopLeftY && d.viewport.Width == desc.Width &&
              d.viewport.Height == desc.Height && !d.viewport.MinDepth && d.viewport.MaxDepth == 1, "viewport");
        d.depthBefore.desc = d.depthAfter.desc = desc;
        desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Device> dev;
        in.context->GetDevice(&dev);
        check(SUCCEEDED(dev->CreateTexture2D(&desc,nullptr,&p.before)) &&
              SUCCEEDED(dev->CreateTexture2D(&desc,nullptr,&p.after)), "depth staging");
        stageBuffer(in.context,dev.Get(),in.vb,p.vb);
        stageBuffer(in.context,dev.Get(),in.ib,p.ib);
        for (unsigned i=0;i<14;++i)
            if (in.constants[i]) stageBuffer(in.context,dev.Get(),in.constants[i],p.cb[i]);
        in.context->CopyResource(p.before.Get(),p.original.Get());
        p.active = false;
        p.pending = true;
        return true;
    } catch (const std::exception& e) { reject(id,e.what()); return false; }
}
void after(unsigned id, ID3D11DeviceContext* ctx) {
    auto& p = probes[id];
    if (!p.pending) { reject(id,"unexpected post-draw"); return; }
    ctx->CopyResource(p.after.Get(),p.original.Get());
    p.pending = false;
    p.copied = true;
}
void finish(unsigned id, ID3D11DeviceContext* ctx) {
    if (id >= probes.size()) return;
    auto& p = probes[id];
    if (p.active || p.pending) reject(id,"no complete draw");
    if (p.copied && !p.failed) try {
        auto& d = p.draw;
        d.vb = readBuffer(ctx,p.vb.Get()); d.ib = readBuffer(ctx,p.ib.Get());
        for (unsigned i=0;i<14;++i)
            if (p.cb[i]) d.vs.constants.push_back({i,readBuffer(ctx,p.cb[i].Get())});
        d.depthBefore.data.push_back(read(ctx,p.before.Get(),2048*4,2048));
        d.depthAfter.data.push_back(read(ctx,p.after.Get(),2048*4,2048));
        check(d.depthBefore.data != d.depthAfter.data, "no depth change");
        check(r4freeze::absolute(r4freeze::path),"missing path");
        auto output = r4freeze::path + (d.view ? L".sun-main" : L".sun-pip");
        HANDLE file = CreateFileW(output.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        check(file != INVALID_HANDLE_VALUE, "cannot reserve shadow output");
        CloseHandle(file);
        frozen::write(output.c_str(),d);
        vkproof::write(output,p.proof);
        Msg("R4SHADOW ok %u %u %u %d %u %u",d.frame,d.view,d.ordinal,d.base,d.start,d.count);
    } catch (const std::exception& e) { reject(id,e.what()); }
    p = Probe{};
}
}

#include "colour.h"
#include "transfer12.h"
#include "depth_planes.h"
#include "velocity.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <limits>
#include <stdexcept>

namespace frozen
{
namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void check(HRESULT hr, const char* message)
{
    if (FAILED(hr)) throw std::runtime_error(std::string(message) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr)));
}
bool depth(DXGI_FORMAT f) { return f == DXGI_FORMAT_R24G8_TYPELESS || f == DXGI_FORMAT_D24_UNORM_S8_UINT; }
D3D12_RESOURCE_DESC description(const Texture& t, D3D12_RESOURCE_FLAGS flags)
{
    const auto& d = t.desc;
    require(d.Width && d.Height && d.MipLevels && d.MipLevels <= 32 && d.ArraySize &&
        d.MipLevels <= UINT16_MAX && d.ArraySize <= UINT16_MAX && d.SampleDesc.Count == 1 && d.SampleDesc.Quality == 0,
        "invalid or multisampled texture");
    require(t.data.size() == size_t(d.MipLevels) * d.ArraySize, "texture subresource count mismatch");
    D3D12_RESOURCE_DESC r{};
    r.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; r.Width = d.Width; r.Height = d.Height;
    r.DepthOrArraySize = static_cast<UINT16>(d.ArraySize); r.MipLevels = static_cast<UINT16>(d.MipLevels);
    r.Format = d.Format; r.SampleDesc = {1, 0}; r.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; r.Flags = flags;
    return r;
}
struct Footprints
{
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layout;
    std::vector<UINT> rows;
    std::vector<UINT64> bytes;
    UINT64 size{};
};
Footprints footprints(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, const Texture& t)
{
    D3D12_FEATURE_DATA_FORMAT_INFO info{}; info.Format = desc.Format;
    check(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_INFO, &info, sizeof(info)), "format plane count");
    require(info.PlaneCount == (depth(desc.Format) ? 2 : 1), "unsupported planar texture format");
    const size_t base = t.data.size();
    require(base <= UINT_MAX / info.PlaneCount, "too many subresources");
    const UINT count = static_cast<UINT>(base * info.PlaneCount);
    Footprints f; f.layout.resize(count); f.rows.resize(count); f.bytes.resize(count);
    device->GetCopyableFootprints(&desc, 0, count, 0, f.layout.data(), f.rows.data(), f.bytes.data(), &f.size);
    require(f.size && f.size != UINT64_MAX && f.size <= SIZE_MAX, "invalid texture footprints");
    for (size_t i = 0; i < base; ++i)
    {
        require(f.rows[i] && f.bytes[i] && f.bytes[i] <= f.layout[i].Footprint.RowPitch &&
            f.bytes[i] <= SIZE_MAX / f.rows[i], "invalid texture footprint");
        require(t.data[i].size() == size_t(f.bytes[i]) * f.rows[i], "texture data length mismatch");
        if (depth(desc.Format))
        {
            size_t j = i + base;
            require(f.layout[i].Footprint.Format == DXGI_FORMAT_R32_TYPELESS &&
                f.layout[j].Footprint.Format == DXGI_FORMAT_R8_TYPELESS &&
                f.rows[j] == f.rows[i] && f.bytes[i] % 4 == 0 &&
                f.bytes[j] == f.bytes[i] / 4 && f.bytes[j] <= f.layout[j].Footprint.RowPitch,
                "unsupported depth plane footprint");
        }
    }
    return f;
}
Gpu buffer(ID3D12Device* device, UINT64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = type; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size;
    d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Gpu result; check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&result)), "create transfer buffer");
    return result;
}
void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    if (from == to) return;
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = resource; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from; b.Transition.StateAfter = to; list->ResourceBarrier(1, &b);
}
D3D12_TEXTURE_COPY_LOCATION placed(ID3D12Resource* resource, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp)
{
    D3D12_TEXTURE_COPY_LOCATION l{}; l.pResource = resource; l.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; l.PlacedFootprint = fp; return l;
}
D3D12_TEXTURE_COPY_LOCATION subresource(ID3D12Resource* resource, UINT index)
{
    D3D12_TEXTURE_COPY_LOCATION l{}; l.pResource = resource; l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; l.SubresourceIndex = index; return l;
}
}
Gpu Transfers::upload(const Texture& t, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES finalState)
{
    require(device && list, "missing transfer device or command list");
    auto desc = description(t, flags); auto f = footprints(device, desc, t);
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    // The full-view reset uses a typed D24S8 view over this typeless allocation.
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    clear.DepthStencil.Depth = 1.f;
    const bool resetDepth = (flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) && desc.Format == DXGI_FORMAT_R24G8_TYPELESS;
    Gpu texture; check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, resetDepth ? &clear : nullptr, IID_PPV_ARGS(&texture)), "create texture");
    auto staging = buffer(device, f.size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    unsigned char* mapped = nullptr; D3D12_RANGE noRead{0, 0};
    check(staging->Map(0, &noRead, reinterpret_cast<void**>(&mapped)), "map upload");
    std::memset(mapped, 0, static_cast<size_t>(f.size));
    const size_t base = t.data.size();
    for (size_t i = 0; i < f.layout.size(); ++i)
    {
        const size_t source = i % base; const bool stencil = i >= base;
        for (size_t y = 0; y < f.rows[i]; ++y)
        {
            auto* dst = mapped + f.layout[i].Offset + y * f.layout[i].Footprint.RowPitch;
            const auto* src = t.data[source].data() + y * size_t(f.bytes[source]);
            if (!depth(desc.Format)) std::memcpy(dst, src, size_t(f.bytes[i]));
            else splitDepthStencilRow(src, dst, size_t(f.bytes[source]) / 4, stencil);
        }
    }
    staging->Unmap(0, nullptr);
    keep.push_back(staging); keep.push_back(texture);
    for (UINT i = 0; i < f.layout.size(); ++i)
    {
        auto dst = subresource(texture.Get(), i); auto src = placed(staging.Get(), f.layout[i]);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    transition(list, texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
    return texture;
}
void Transfers::readback(ID3D12Resource* source, D3D12_RESOURCE_STATES current, const Texture& before, const Texture& after, const std::string& name)
{
    require(device && list && source, "missing readback resource");
    auto desc = description(before, D3D12_RESOURCE_FLAG_NONE); auto other = description(after, D3D12_RESOURCE_FLAG_NONE);
    require(desc.Width == other.Width && desc.Height == other.Height && desc.DepthOrArraySize == other.DepthOrArraySize &&
        desc.MipLevels == other.MipLevels && desc.Format == other.Format, "output descriptors differ");
    auto actual = source->GetDesc();
    require(actual.Dimension == desc.Dimension && actual.Width == desc.Width && actual.Height == desc.Height &&
        actual.DepthOrArraySize == desc.DepthOrArraySize && actual.MipLevels == desc.MipLevels && actual.Format == desc.Format &&
        actual.SampleDesc.Count == 1 && actual.SampleDesc.Quality == 0, "readback resource descriptor differs");
    require(desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        desc.Format == DXGI_FORMAT_R16G16_FLOAT || depth(desc.Format), "unsupported output format");
    auto f = footprints(device, desc, before); (void)footprints(device, desc, after);
    Output out; out.buffer = buffer(device, f.size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    out.before = before; out.after = after; out.name = name; out.footprints = std::move(f.layout);
    out.rows = std::move(f.rows); out.rowBytes = std::move(f.bytes); out.size = f.size;
    outputs.push_back(std::move(out)); keep.emplace_back(source); keep.push_back(outputs.back().buffer);
    transition(list, source, current, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (UINT i = 0; i < outputs.back().footprints.size(); ++i)
    {
        auto dst = placed(outputs.back().buffer.Get(), outputs.back().footprints[i]); auto src = subresource(source, i);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE, current);
}
void Transfers::compare(bool stationaryVelocity, std::vector<unsigned char>* previousVelocity, bool movingVelocity, const Draw* linkedColour)
{
    const bool velocityMode = stationaryVelocity || movingVelocity;
    const Output* oracleDepth = nullptr;
    if (velocityMode)
    {
        const char* names[] = {"target 0", "target 1", "target 2", "target 3", "depth"};
        const DXGI_FORMAT formats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM,
            DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R24G8_TYPELESS};
        require(outputs.size() == 5, "stationary velocity output count mismatch");
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            const auto& out = outputs[i];
            require(out.name == names[i], "stationary velocity output order mismatch");
            for (const auto* t : {&out.before, &out.after})
            {
                const auto& d = t->desc;
                require(d.Width == 2560 && d.Height == 1440 && d.MipLevels == 1 && d.ArraySize == 1 &&
                    d.Format == formats[i] && d.SampleDesc.Count == 1 && d.SampleDesc.Quality == 0 &&
                    t->data.size() == 1, "stationary velocity output profile mismatch");
                const size_t unit = i == 0 ? 8 : 4;
                require(t->data[0].size() == size_t(d.Width) * d.Height * unit,
                    "stationary velocity output byte count mismatch");
            }
            require(!out.rows.empty() && !out.rowBytes.empty() && out.rows[0] == 1440 &&
                out.rowBytes[0] == 2560 * (i == 0 ? 8 : 4), "stationary velocity footprint mismatch");
        }
        oracleDepth = &outputs[4];
    }
    const bool subsequent = stationaryVelocity && previousVelocity && !previousVelocity->empty();
    if (subsequent) require(previousVelocity->size() == outputs[2].after.data[0].size(), "previous velocity byte count mismatch");
    std::vector<unsigned char> currentVelocity;
    if (stationaryVelocity && previousVelocity) currentVelocity.resize(outputs[2].after.data[0].size());
    size_t totalChanged = 0, totalMismatch = 0, exactMismatch = 0;
    bool positionChanged = false, depthChanged = false, velocityAccepted = true, colourAccepted = true;
    for (const auto& out : outputs)
    {
        unsigned char* mapped = nullptr; D3D12_RANGE range{0, static_cast<SIZE_T>(out.size)};
        check(out.buffer->Map(0, &range, reinterpret_cast<void**>(&mapped)), "map readback");
        size_t changed = 0, mismatch = 0; const size_t base = out.before.data.size();
        const bool ds = depth(out.before.desc.Format);
        const bool velocity = out.before.desc.Format == DXGI_FORMAT_R16G16_FLOAT;
        VelocityStats velocityStats;
        ColourStats colourStats;
        const bool colour = out.before.desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
        ColourDump dump(colour);
        const size_t unit = out.before.desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
        for (size_t i = 0; i < base; ++i)
            for (size_t y = 0; y < out.rows[i]; ++y)
            {
                const auto* row = mapped + out.footprints[i].Offset + y * out.footprints[i].Footprint.RowPitch;
                const auto* stencil = ds ? mapped + out.footprints[i + base].Offset + y * out.footprints[i + base].Footprint.RowPitch : nullptr;
                const auto* initial = out.before.data[i].data() + y * size_t(out.rowBytes[i]);
                const auto* expected = out.after.data[i].data() + y * size_t(out.rowBytes[i]);
                for (size_t x = 0; x < out.rowBytes[i]; x += unit)
                {
                    if (colour) {
                        const auto px = x / unit;
                        const bool inside = !linkedColour || !linkedColour->raster.ScissorEnable ||
                            (int64_t(px) >= linkedColour->scissor.left && int64_t(px) < linkedColour->scissor.right &&
                             int64_t(y) >= linkedColour->scissor.top && int64_t(y) < linkedColour->scissor.bottom);
                        colourStats.add(row + x, expected + x, initial + x, i, px, y, inside);
                        dump.add(row + x, expected + x);
                    }
                    if (velocity)
                    {
                        const auto mip = i % out.before.desc.MipLevels;
                        const size_t width = (std::max)(size_t(1), size_t(out.before.desc.Width) >> mip);
                        const size_t height = (std::max)(size_t(1), size_t(out.before.desc.Height) >> mip);
                        const bool covered = !velocityMode || out.name != "target 2" ||
                            depthCovered(oracleDepth->before.data[0].data() + y * size_t(oracleDepth->rowBytes[0]) + x,
                                oracleDepth->after.data[0].data() + y * size_t(oracleDepth->rowBytes[0]) + x);
                        const size_t offset = y * size_t(out.rowBytes[i]) + x;
                        velocityStats.add(row + x, expected + x, i, x / 4, y, width, height, covered,
                            subsequent ? previousVelocity->data() + offset : nullptr,
                            subsequent ? initial + x : nullptr);
                        if (stationaryVelocity && previousVelocity && out.name == "target 2")
                            std::memcpy(currentVelocity.data() + offset, row + x, 4);
                    }
                    bool differs = false;
                    for (size_t k = 0; k < unit; ++k)
                    {
                        unsigned char value = ds ? depthStencilByte(row, stencil, x / 4, k) : row[x + k];
                        differs |= value != initial[x + k]; mismatch += value != expected[x + k];
                    }
                    changed += differs;
                }
            }
        dump.finish();
        D3D12_RANGE noWrite{0, 0}; out.buffer->Unmap(0, &noWrite);
        std::cout << out.name << ": changed pixels=" << changed << " mismatched bytes=" << mismatch << '\n';
        if (colour) colourStats.print();
        if (velocity)
        {
            const auto& v = velocityStats;
            std::cout << std::scientific << std::setprecision(17)
                << "  velocity pixels=" << v.pixels << " differing=" << v.differing
                << " nonfinite=" << v.nonfinite << " signed-zero-only=" << v.signedZeroOnly
                << " above-1/256-pixel=" << v.aboveThreshold
                << " unchanged-pixel-mismatches=" << v.unchangedMismatch << '\n'
                << "  max abs NDC=(" << v.maxNdc[0] << ", " << v.maxNdc[1]
                << ") pixels=(" << v.maxPixels[0] << ", " << v.maxPixels[1]
                << ") RMS NDC=(" << std::sqrt(v.sumNdcSquares[0] / v.pixels) << ", "
                << std::sqrt(v.sumNdcSquares[1] / v.pixels) << ") pixels=(" << std::sqrt(v.sumSquares[0] / v.pixels) << ", "
                << std::sqrt(v.sumSquares[1] / v.pixels) << ")\n";
            const auto printSample = [](const char* label, const VelocitySample& s) {
                std::cout << "  " << label << " subresource=" << s.subresource << " (" << s.x << ", " << s.y
                    << ") actual=(" << s.actual[0] << ", " << s.actual[1] << ") expected=("
                    << s.expected[0] << ", " << s.expected[1] << ")\n";
            };
            if (v.hasFirst) printSample("first difference", v.first);
            if (v.hasWorst) printSample("worst", v.worst);
            std::cout << std::defaultfloat;
        }
        totalChanged += changed; totalMismatch += mismatch;
        if (linkedColour && out.name == "target 0")
            colourAccepted = colour && colourStats.accepted() && changed != 0;
        else if (velocityMode && out.name == "target 2")
            velocityAccepted = velocity && velocityStats.nonfinite == 0 && velocityStats.aboveThreshold == 0 && velocityStats.unchangedMismatch == 0;
        else exactMismatch += mismatch;
        if (out.name == "target 0") positionChanged = changed != 0;
        if (out.name == "depth") depthChanged = changed != 0;
    }
    if (velocityMode)
    {
        std::cout << (movingVelocity ? "moving velocity tolerance: " : "stationary velocity tolerance: ") << " target 2 finite components, absolute error <= 1/256 pixel per component; unchanged pixels preserve previous actual and reference bytes (first draw byte-exact); other outputs byte-exact. Total mismatched bytes=" << totalMismatch << ", exact-required mismatched bytes=" << exactMismatch << '\n';
        require(exactMismatch == 0 && velocityAccepted, "velocity output mismatch");
        if (movingVelocity) std::cout << "moving velocity requires separate external motion verification of camera and history ledger\n";
        if (!subsequent) require(positionChanged && depthChanged, "stationary velocity requires changed position and depth pixels");
        if (previousVelocity) *previousVelocity = std::move(currentVelocity);
    }
    else if (linkedColour) {
        std::cout << "linked colour tolerance: per-channel max <= 1/512, RMS <= 1/65536, half distance <= 8; outside scissor and other outputs exact\n";
        require(exactMismatch == 0 && colourAccepted, "linked colour output mismatch");
    }
    else require(totalMismatch == 0, "output mismatch");
    if (!subsequent) require(totalChanged != 0, "all outputs unchanged");
}
}

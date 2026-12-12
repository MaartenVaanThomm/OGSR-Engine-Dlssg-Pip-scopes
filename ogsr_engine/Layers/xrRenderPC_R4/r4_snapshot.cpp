#include "stdafx.h"
#include "r4_snapshot.h"
#include <wrl/client.h>
#include <array>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

namespace r4snapshot
{
namespace
{
using Microsoft::WRL::ComPtr;
constexpr unsigned slotLimit = 8192;
constexpr unsigned slotBits = 14; // slot + 1, leaving zero invalid
constexpr unsigned slotMask = (1u << slotBits) - 1;

struct Snapshot
{
    ComPtr<ID3D11Buffer> vb, ib;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11GeometryShader> gs;
    ComPtr<ID3D11RenderTargetView> rt[4];
    ComPtr<ID3D11DepthStencilView> dsv;
    Fmatrix matrices[6];
    unsigned stride, topology, baseV, startI, count, vertexCount, vbBytes, ibBytes;
    bool shadow;
};
struct Context { std::vector<Snapshot> snapshots; };
std::array<std::unique_ptr<Context>, R__NUM_CONTEXTS> contexts;
std::unordered_map<IUnknown*, unsigned> objectIds;

unsigned objectId(IUnknown* object)
{
    if (!object) return 0;
    ComPtr<IUnknown> identity;
    if (FAILED(object->QueryInterface(IID_PPV_ARGS(identity.GetAddressOf())))) return 0;
    auto found = objectIds.find(identity.Get());
    if (found != objectIds.end()) return found->second;
    const unsigned id = static_cast<unsigned>(objectIds.size()) + 1;
    objectIds.emplace(identity.Get(), id);
    return id;
}
void matrix(const char* name, const Fmatrix& value)
{
    static_assert(sizeof(Fmatrix) == 16 * sizeof(unsigned), "Unexpected matrix layout");
    unsigned bits[16];
    std::memcpy(bits, &value, sizeof(bits));
    Msg("R4SNAP matrix %s %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x",
        name, bits[0], bits[1], bits[2], bits[3], bits[4], bits[5], bits[6], bits[7],
        bits[8], bits[9], bits[10], bits[11], bits[12], bits[13], bits[14], bits[15]);
}
}

unsigned capture(const CBackend& backend, ID3D11Buffer* vb, ID3D11Buffer* ib,
    ID3D11VertexShader* vs, ID3D11PixelShader* ps, ID3D11GeometryShader* gs,
    unsigned stride, unsigned topology, unsigned baseV, unsigned startI,
    unsigned count, unsigned vertexCount, bool shadow)
{
    const unsigned ctx = backend.context_id;
    if (ctx >= contexts.size() || ctx >= (1u << (32 - slotBits))) return 0;
    auto& bank = contexts[ctx];
    if (!bank) bank = std::make_unique<Context>();
    if (bank->snapshots.size() >= slotLimit) return 0;
    Snapshot s{};
    s.vb = vb; s.ib = ib; s.layout = backend.m_pInputLayout;
    s.vs = vs; s.ps = ps; s.gs = gs;
    for (unsigned i = 0; i != 4; ++i) s.rt[i] = backend.get_RT(i);
    s.dsv = backend.get_ZB();
    s.matrices[0] = backend.xforms.m_w; s.matrices[1] = backend.xforms.m_v; s.matrices[2] = backend.xforms.m_p;
    if (!shadow) {
        s.matrices[3] = backend.xforms.m_w_old; s.matrices[4] = backend.xforms.m_v_old; s.matrices[5] = backend.xforms.m_p_old;
    }
    s.stride = stride; s.topology = topology; s.baseV = baseV; s.startI = startI;
    s.count = count; s.vertexCount = vertexCount; s.shadow = shadow;
    D3D11_BUFFER_DESC desc{};
    if (vb) { vb->GetDesc(&desc); s.vbBytes = desc.ByteWidth; }
    if (ib) { ib->GetDesc(&desc); s.ibBytes = desc.ByteWidth; }
    bank->snapshots.push_back(std::move(s));
    return (ctx << slotBits) | static_cast<unsigned>(bank->snapshots.size());
}

void emit(unsigned handle, unsigned object, unsigned material, unsigned passIndex)
{
    const unsigned ctx = handle >> slotBits, slot = handle & slotMask;
    if (!slot || ctx >= contexts.size() || !contexts[ctx] || slot > contexts[ctx]->snapshots.size()) {
        Msg("R4SNAP error %s", handle ? "invalid_handle" : "capture_failed_or_overflow");
        return;
    }
    const auto& s = contexts[ctx]->snapshots[slot - 1];
    const unsigned vb = objectId(s.vb.Get()), ib = objectId(s.ib.Get()), layout = objectId(s.layout.Get());
    const unsigned vs = objectId(s.vs.Get()), ps = objectId(s.ps.Get()), gs = objectId(s.gs.Get());
    unsigned rt[4];
    for (unsigned i = 0; i != 4; ++i) rt[i] = objectId(s.rt[i].Get());
    const unsigned dsv = objectId(s.dsv.Get());
    Msg("R4SNAP draw %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",
        object, material, passIndex, vb, ib, layout, vs, ps, gs, rt[0], rt[1], rt[2], rt[3], dsv,
        s.stride, s.topology, s.baseV, s.startI, s.count, s.vertexCount, s.vbBytes, s.ibBytes);
    static const char* names[] = {"W", "V", "P", "Wold", "Vold", "Pold"};
    for (unsigned i = 0; i != (s.shadow ? 3u : 6u); ++i) matrix(names[i], s.matrices[i]);
}

void reset()
{
    objectIds.clear();
    for (auto& bank : contexts) bank.reset();
}
}

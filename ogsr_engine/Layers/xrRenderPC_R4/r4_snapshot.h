#pragma once

// Include after the D3D11 type declarations. Captures are limited to 8192
// draws per renderer context and retain their COM objects until reset().
// One writer may capture per context; join all writers before emit() or reset().
// Handles are unique within one reset interval and become invalid at reset;
// callers must not reuse them across frames. Emit on the controlling thread in
// opaque, then shadow playback order. A zero capture result indicates failure;
// pass it to emit() to report the failure. reset() also resets object IDs.
class CBackend;
namespace r4snapshot
{
unsigned capture(const CBackend& backend, ID3D11Buffer* vb, ID3D11Buffer* ib,
    ID3D11VertexShader* vs, ID3D11PixelShader* ps, ID3D11GeometryShader* gs,
    unsigned stride, unsigned topology, unsigned baseV, unsigned startI,
    unsigned count, unsigned vertexCount, bool shadow);
// Only a valid packet from this context can be replayed. Replay is synchronous:
// the caller has already applied all live bindings and constants, and must not
// alter them or the view matrices between capture and this call.
// Exact -r4_rebind with -r4_ordered reconstructs VB0 (offset 0), R16 IB
// (offset 0), layout, topology and VS/PS/GS without class instances. It does
// not restore other pipeline state, constants, matrices or resource contents.
// -r4_rebind_stress additionally clears those bindings before each reapply.
// With -r4_compact, equal consecutive replay bindings, stride and topology on
// the same context skip reapplication; this relies on the caller's live state
// being correct even if other draws intervened. Reset logs R4BIND packet,
// applied group, skipped group and stress clear totals for nonempty frames.
bool replay(unsigned handle, unsigned context, ID3D11DeviceContext* device);
void issued(unsigned handle, unsigned context, bool ordered, unsigned baseV,
    unsigned startI, unsigned count, bool shadow);
void emit(unsigned handle, unsigned object, unsigned material, unsigned passIndex);
bool complete();
void reset();
}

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
bool replay(unsigned handle, unsigned context, ID3D11DeviceContext* device);
void issued(unsigned handle, unsigned context, bool ordered, unsigned baseV,
    unsigned startI, unsigned count, bool shadow);
void emit(unsigned handle, unsigned object, unsigned material, unsigned passIndex);
void reset();
}

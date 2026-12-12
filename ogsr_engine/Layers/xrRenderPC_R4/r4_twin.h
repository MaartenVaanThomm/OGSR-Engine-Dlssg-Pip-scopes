#pragma once
class CBackend;

// Release diagnostic, authored by GPT-6.1 Terra. The caller selects -r4_twin
// frames and calls begin once per context/scope, after the original attachments
// are bound. Before each original draw call bind, issue the twin draw only if
// it returns true, then restore and issue the original draw. No backend state may change between those calls.
// seal ends recording; compare runs on the controlling thread after deferred
// command-list submission, before the original attachments are modified.
// Contexts are independently owned; do not reuse one until compare finishes.
// Copies cover entire resources; comparison covers the selected view subresource
// and raw logical pixels (including stencil, excluding row-pitch padding).
// Single-sample 2D views and a limited set of uncompressed formats are supported.
// This stalls the GPU and does not isolate shader side effects or input hazards.
// -r4_twin_fault clears cloned depth before comparison as a negative control.
// -r4_marker counts RGBA (17,103,229,191) in format 28 RT1 readbacks.
// R4MARK: frame view original-count twin-count.
// R4TWIN diff: frame view role width height resource-format draws differing-pixels
// first-x first-y; equal images report 0 0. Failures use R4TWIN error.
namespace r4twin {
void begin(unsigned context, unsigned frame, bool pip, int cascade);
bool bind(CBackend& cmd);
void restore(unsigned context);
void seal(unsigned context);
void compare(unsigned context);
}

// Independent final-colour diagnostic. Only immediate draws to the exact base
// RTV are mirrored; non-draw writes and shader side effects are not replayed.
// Single-sample 2D, typed RGBA/BGRA 8-bit targets, no MRT, DSV or OM UAVs.
// Full logical pixels are compared after flash; Map stalls the GPU. Copy and
// draw failures without HRESULT require the D3D debug layer/device checks.
namespace r4final {
void begin(CBackend& cmd, ID3D11RenderTargetView* base, unsigned frame);
bool bind(CBackend& cmd);
void restore();
void compare();
void reset();
}

namespace r4shadow {
void begin(unsigned context, unsigned frame, bool pip);
bool wanted(unsigned context);
bool before(CBackend&, ID3D11Buffer* vb, ID3D11Buffer* ib, unsigned stride, ID3D11VertexShader* vs,
            ID3D11PixelShader* ps, unsigned count, unsigned start, int base);
void after(unsigned context, ID3D11DeviceContext*);
void finish(unsigned context, ID3D11DeviceContext*);
}

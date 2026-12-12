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
// Shadow caster faults, authored by muse-spark-1.3 (Muse Code). Opt-in negative
// controls for eligible shadow indexed static mirrored draws
// (eligible && shadow && packet) inside an active cascade twin bind only:
// exact -r4_caster_skip omits the twin draw, exact -r4_caster_matrix translates
// the twin world +100000 on X through the backend (CBackend::set_xform_world
// plus constants.flush()) before the twin draw, then restores the saved world
// and flushes again before production. The backend drives the shader change and
// restores state, so production and fallback draws are untouched. Both switches
// together are a conflict error and apply no fault. R4TWIN draws still count
// visited slots on faults. Each compared sun cascade also reports one line:
// R4CASTTEST <frame> <pip|main> <cascade> <normal|skip|matrix> <eligible>,
// where <eligible> counts affected calls (normal mode counts eligible visits too).
namespace r4twin {
void begin(unsigned context, unsigned frame, bool pip, int cascade);
bool bind(CBackend& cmd);
void restore(unsigned context);
void seal(unsigned context);
void compare(unsigned context);
// Fault to apply to one twin-bound eligible shadow draw. Call only inside an
// active bind scope; counts the eligible visit on cascade scopes in every mode
// (including Normal and Conflict) and returns what the caller must do.
// Conflict means both switches were given: report error, apply no fault.
enum class CasterFault { Normal, Skip, Matrix, Conflict };
CasterFault noteCasterDraw(unsigned context, bool eligibleShadow);
bool casterSkipEnabled();
bool casterMatrixEnabled();
bool casterConflict();
const char* casterModeName();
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

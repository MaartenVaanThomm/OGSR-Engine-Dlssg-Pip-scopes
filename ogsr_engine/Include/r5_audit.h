#pragma once
// r5_audit.h - opt-in (-r5_audit) whole-process submission audit and no-legacy probe gate.
//
// Pure C++ declarations (no Windows or engine headers) so standalone TUs like
// r5_device.cpp and engine TUs share one process-local audit table linked
// statically into xrEngine.exe. Implementation: Layers/xrRenderDX10/r5_audit.cpp.
// Without -r5_audit every entry point is a flag test and nothing is hooked.

#include <atomic>
#include <cstdint>

namespace r5_audit
{
enum class Id : unsigned
{
    On12 = 0,
    Device11,
    Deferred,
    Quad,
    Shader,
    LevelVb,
    UiDraw,
    Occq,
    Flush,
    Unwrap,
    Execute12,
    Present,
    Count
};

inline constexpr unsigned kRowCount = static_cast<unsigned>(Id::Count);

enum class Phase : unsigned { Startup = 0, Loading, Menu, Game, Pause, Resize, Shutdown };
enum class View : unsigned { Outside = 0, Main, Pip };

// Exact case-sensitive command-line token checks (cached once, thread-safe).
bool enabled();           // true iff exact -r5_audit is present
bool noLegacyRequested(); // true iff exact -r5_no_legacy is present
// True iff exact -r5_native_only is present. This is the real 2G cutover;
// -r5_no_legacy remains the earlier CPU-only probe.
bool nativeOnlyRequested();
// Set by the engine while a text overlay or the console is on screen.
inline std::atomic<bool> textOverlay{false};
// true iff exact -r5_audit, -r5_no_legacy, -r5_native, -level_live and
// -level_live_no_import are all present and selectionOk (no conflict/invalid).
bool noLegacyFlagsValid(bool selectionOk);
// Native-only requires the native/live/no-import selection, but not -r5_audit:
// clean uninstrumented qualification uses the same device path.
bool nativeOnlyFlagsValid(bool selectionOk);

// Process-local, lock-free, thread-safe increment (no-op unless -r5_audit).
void count(Id id);
std::uint64_t read(Id id);

// Hooks. All are no-ops unless -r5_audit. installD3D12 must run before the
// first queue is created; it patches the queue and device vtables through a
// throwaway WARP device. Calling thread of installD3D12 is the "main" class.
void installD3D12();
void installQueue(void* d3d12Queue);
// Patches the vtables of an ID3D11Device / immediate ID3D11DeviceContext.
void installD3D11(void* device, void* immediateContext);
// Engine-owned deferred contexts (id >= 1). Unregistered contexts are "other".
void registerContext(void* context, unsigned id);

// Deferred context of an isolated diagnostic capture pass (reported apart),
// registered only while the capture runs.
void registerDiagnosticContext(void* context);
void releaseDiagnosticContext(void* context);
struct DiagnosticContextScope
{
    explicit DiagnosticContextScope(void* context);
    ~DiagnosticContextScope();
    void* context;
};

// Phase/view attribution.
void setPhase(Phase phase);
void setView(View view);
View view();
// Once per present: applies the phase, re-checks patched slots and runs an
// armed -r5_audit_inject.
void frameEnd(Phase phase);

struct PhaseScope // override for resize; restores on exit
{
    explicit PhaseScope(Phase phase);
    ~PhaseScope();
    unsigned previous;
};
struct ViewScope
{
    explicit ViewScope(View view);
    ~ViewScope();
    View previous;
};
// Tags an engine ExecuteCommandLists call; untagged engine submissions are
// reported as unattributed.
struct SubmitScope
{
    explicit SubmitScope(const char* site);
    ~SubmitScope();
    const char* previous;
};
// Wraps the engine's IDXGISwapChain::Present calls: DXGI's own submission made
// inside is "present-internal", another module's is tool work.
struct PresentScope
{
    PresentScope();
    ~PresentScope();
};
// Wraps the engine's swapchain creation and ResizeBuffers calls: D3D11 work
// dxgi.dll does inside is "runtime-swapchain".
struct SwapchainScope
{
    SwapchainScope();
    ~SwapchainScope();
};
// Tags tool work (ImGui, Tracy, PIX) on the calling thread.
struct ToolScope
{
    explicit ToolScope(const char* tool);
    ~ToolScope();
    const char* previous;
};

// Exact log-line emission (at most once per process). Normal timestamp prefix
// added by the caller's Msg wrapper is expected.
using LogFn = void (*)(const char* line);
// Emits the v=2 block: begin, 12 rows, events, stacks, hooks, total, end.
void emitCompleted(LogFn logFn, const char* mode);
// Emits begin v=1 mode=probe, all 12 rows (including zeros), and stop <id>
// with NO end line, and marks stopped() == true.
void emitStop(LogFn logFn, const char* stopId);
// Native-only unsupported caller: emit the stop and raw return addresses so
// CDB can resolve the exact stack without changing the old probe log contract.
void emitStopWithStack(LogFn logFn, const char* stopId);
// Emits "R5AUDIT late count=<n>": hooked calls seen after emitCompleted.
// No-op unless a completed block was emitted.
void emitLate(LogFn logFn);

bool stopped();
} // namespace r5_audit

// r5_audit.cpp - opt-in (-r5_audit) whole-process submission audit.
//
// Standalone TU: Windows SDK only, no PCH, no engine includes. C++20.
//
// Coverage (only with -r5_audit, nothing is patched otherwise):
//  * ID3D12CommandQueue::ExecuteCommandLists on every queue that shares a
//    patched vtable, including D3D11On12's internal submissions. Queue vtables
//    are patched from a throwaway WARP device at startup, from every queue the
//    process creates through a patched device and from installQueue().
//  * ID3D12Device::CreateCommandList/1: records which module created each list.
//  * State and work calls on the immediate context passed to installD3D11, on
//    engine and diagnostic deferred contexts and on contexts made by a patched
//    CreateDeferredContext, plus D3D11 device creation methods. The immediate
//    context of a device the engine did not create is NOT hooked; the external
//    CDB creation count rejects such a device.
// Each call is attributed to (slot, phase, context, thread class, view, origin).
// Tables are bounded; anything that does not fit is counted in `dropped`.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define CINTERFACE // vtable layouts as C structs: slot index = offsetof / 8
#define D3D11_NO_HELPERS // the CD3D11_* helpers need the C++ interfaces

#include <windows.h>
#include "../../Include/r5_diag_gate.h"
#include <shellapi.h>
#include <bcrypt.h>
#include <intrin.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <thread>

#include "../../Include/r5_audit.h"

namespace r5_audit
{
void NTAPI tailThunk(PVOID module, DWORD reason, PVOID reserved); // TLS callback, bottom of file
}

#pragma comment(lib, "bcrypt.lib")

namespace r5_audit
{
namespace
{
// ---------------------------------------------------------------- flags
struct Flags
{
    bool audit = false;
    bool noLegacy = false;
    bool nativeOnly = false;
    bool nativeExact = false;
    bool levelLive = false;
    bool levelLiveNoImport = false;
    bool injectSubmit = false;
    bool injectD3D11 = false;
    bool injectQuery = false;
    bool injectList = false;
};

const Flags& flags()
{
    static const Flags f = [] {
        Flags out;
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv)
            return out;
        for (int i = 1; i < argc; ++i)
        {
            if (std::wcscmp(argv[i], L"-r5_audit") == 0)
                out.audit = true;
            else if (std::wcscmp(argv[i], L"-r5_no_legacy") == 0)
                out.noLegacy = true;
            else if (std::wcscmp(argv[i], L"-r5_native_only") == 0)
                out.nativeOnly = true;
            else if (std::wcscmp(argv[i], L"-r5_native") == 0)
                out.nativeExact = true;
            else if (std::wcscmp(argv[i], L"-level_live") == 0)
                out.levelLive = true;
            else if (std::wcscmp(argv[i], L"-level_live_no_import") == 0)
                out.levelLiveNoImport = true;
            else if (std::wcscmp(argv[i], L"-r5_audit_inject") == 0 && i + 1 < argc)
            {
                if (std::wcscmp(argv[i + 1], L"bg_submit") == 0)
                    out.injectSubmit = true;
                else if (std::wcscmp(argv[i + 1], L"d3d11_call") == 0)
                    out.injectD3D11 = true;
                else if (std::wcscmp(argv[i + 1], L"both") == 0)
                    out.injectSubmit = out.injectD3D11 = true;
                else if (std::wcscmp(argv[i + 1], L"query") == 0)
                    out.injectQuery = true;
                else if (std::wcscmp(argv[i + 1], L"deferred_list") == 0)
                    out.injectList = true;
                else if (std::wcscmp(argv[i + 1], L"translated") == 0)
                    out.injectQuery = out.injectList = true;
            }
        }
        LocalFree(argv);
        return out;
    }();
    return f;
}

// ---------------------------------------------------------------- legacy rows
constexpr const char* kRowNames[kRowCount] = {
    "on12", "device11", "deferred", "quad", "shader", "level_vb",
    "ui_draw", "occq", "flush", "unwrap", "execute12", "present",
};

std::atomic<std::uint64_t> g_counts[kRowCount]{};
std::atomic<bool> g_emitted{false};
std::atomic<bool> g_completed{false};
std::atomic<bool> g_stopped{false};
std::atomic<std::uint64_t> g_late{0};
std::atomic<std::uint64_t> g_dropped{0};
std::atomic<std::uint64_t> g_lost{0};
std::atomic<std::uint64_t> g_lists{0};

std::atomic<unsigned> g_phase{static_cast<unsigned>(Phase::Startup)};
std::atomic<unsigned> g_phaseOverride{0}; // Phase + 1, 0 = none
std::atomic<unsigned> g_view{static_cast<unsigned>(View::Outside)};
std::atomic<DWORD> g_mainThread{0};

// Reentrancy depth per hooked layer. D3D11On12 submits to the queue from inside
// a hooked D3D11 call, so the layers must not suppress each other.
thread_local unsigned t_depth11 = 0;
thread_local unsigned t_depthQueue = 0;
thread_local unsigned t_depth12 = 0;
thread_local const char* t_site = nullptr;
thread_local const char* t_tool = nullptr;
thread_local unsigned t_present = 0; // inside an engine IDXGISwapChain::Present
thread_local unsigned t_swapchain = 0; // inside an engine CreateSwapChain*/ResizeBuffers

struct Outer // counts only the outermost hooked call of a thread
{
    unsigned& level;
    bool outer;
    explicit Outer(unsigned& counter) : level(counter), outer(counter++ == 0) {}
    ~Outer() { --level; }
};

SRWLOCK g_lock = SRWLOCK_INIT;
struct Lock
{
    Lock() { AcquireSRWLockExclusive(&g_lock); }
    ~Lock() { ReleaseSRWLockExclusive(&g_lock); }
};

// ---------------------------------------------------------------- strings
constexpr unsigned kMaxStrings = 96;
constexpr unsigned kStringLen = 80;
char g_strings[kMaxStrings][kStringLen]{};
std::atomic<unsigned> g_stringCount{0};

unsigned intern(const char* text)
{
    char clean[kStringLen]{};
    for (unsigned i = 0; i + 1 < kStringLen && text[i]; ++i)
        clean[i] = static_cast<unsigned char>(text[i]) <= ' ' ? '_' : text[i];
    const unsigned known = g_stringCount.load(std::memory_order_acquire);
    for (unsigned i = 0; i < known; ++i)
        if (std::strcmp(g_strings[i], clean) == 0)
            return i;
    Lock lock;
    const unsigned n = g_stringCount.load(std::memory_order_relaxed);
    for (unsigned i = known; i < n; ++i)
        if (std::strcmp(g_strings[i], clean) == 0)
            return i;
    if (n == kMaxStrings)
    {
        g_dropped.fetch_add(1);
        return 0;
    }
    std::memcpy(g_strings[n], clean, kStringLen);
    g_stringCount.store(n + 1, std::memory_order_release);
    return n;
}

// ---------------------------------------------------------------- modules
enum class Who : unsigned { Exe, On12, Runtime, Tool, Driver, Foreign };

struct ModuleInfo
{
    HMODULE handle;
    Who who;
    unsigned name; // interned lower-case base name
    const char* end; // image end; lets hot calls skip the loader lookup
};
constexpr unsigned kMaxModules = 48;
ModuleInfo g_modules[kMaxModules]{};
std::atomic<unsigned> g_moduleCount{0};

ModuleInfo moduleOf(const void* address)
{
    const unsigned cached = g_moduleCount.load(std::memory_order_acquire);
    for (unsigned i = 0; i < cached; ++i)
        if (static_cast<const char*>(address) >= reinterpret_cast<const char*>(g_modules[i].handle)
            && static_cast<const char*>(address) < g_modules[i].end)
            return g_modules[i];
    HMODULE handle = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCWSTR>(address), &handle)
        || !handle)
        return {nullptr, Who::Foreign, intern("unknown"), nullptr};
    char path[MAX_PATH]{};
    GetModuleFileNameA(handle, path, MAX_PATH);
    const char* base = std::strrchr(path, '\\');
    base = base ? base + 1 : path;
    char name[kStringLen]{};
    for (unsigned i = 0; i + 1 < kStringLen && base[i]; ++i)
        name[i] = (base[i] >= 'A' && base[i] <= 'Z') ? static_cast<char>(base[i] + 32) : base[i];
    const char* const base_address = reinterpret_cast<const char*>(handle);
    const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base_address);
    const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base_address + dos->e_lfanew);
    ModuleInfo info{handle, Who::Foreign, 0, base_address + nt->OptionalHeader.SizeOfImage};
    if (handle == GetModuleHandleW(nullptr))
        info.who = Who::Exe;
    else if (std::strcmp(name, "d3d11on12.dll") == 0)
        info.who = Who::On12;
    else if (std::strcmp(name, "d3d11.dll") == 0 || std::strncmp(name, "d3d12", 5) == 0 || std::strcmp(name, "dxgi.dll") == 0)
        info.who = Who::Runtime;
    else if (std::strcmp(name, "renderdoc.dll") == 0 || std::strcmp(name, "winpixgpucapturer.dll") == 0
        || std::strncmp(name, "gameoverlayrenderer", 19) == 0 || std::strncmp(name, "nvperf", 6) == 0
        || std::strcmp(name, "rtsshooks64.dll") == 0 || std::strcmp(name, "rtsshooks.dll") == 0)
        info.who = Who::Tool; // overlays and capture tools
    else if (std::strcmp(name, "nvapi64_impl.dll") == 0 || std::strcmp(name, "nvapi64.dll") == 0
        || std::strcmp(name, "nvwgf2umx.dll") == 0)
        info.who = Who::Driver;
    info.name = intern(name);
    Lock lock;
    const unsigned n = g_moduleCount.load(std::memory_order_relaxed);
    for (unsigned i = 0; i < n; ++i)
        if (g_modules[i].handle == handle)
            return g_modules[i];
    if (n < kMaxModules)
    {
        g_modules[n] = info;
        g_moduleCount.store(n + 1, std::memory_order_release);
    }
    return info;
}

// Caller class of a hooked call: engine, tool:<x>, on12, runtime:<dll>, foreign:<dll>.
void describeCaller(const void* caller, char (&out)[kStringLen])
{
    const ModuleInfo m = moduleOf(caller);
    switch (m.who)
    {
    case Who::Exe:
        if (t_tool)
            std::snprintf(out, sizeof(out), "tool:%s", t_tool);
        else
            std::snprintf(out, sizeof(out), "engine");
        break;
    case Who::On12: std::snprintf(out, sizeof(out), "on12"); break;
    case Who::Runtime: std::snprintf(out, sizeof(out), "runtime:%s", g_strings[m.name]); break;
    case Who::Tool: std::snprintf(out, sizeof(out), "tool:%s", g_strings[m.name]); break;
    case Who::Driver: std::snprintf(out, sizeof(out), "driver:%s", g_strings[m.name]); break;
    default: std::snprintf(out, sizeof(out), "foreign:%s", g_strings[m.name]); break;
    }
}

// ---------------------------------------------------------------- queues / contexts / lists
constexpr unsigned kMaxQueues = 32;
struct QueueInfo
{
    std::atomic<void*> queue;
    unsigned type;
    unsigned creator; // interned
};
QueueInfo g_queues[kMaxQueues]{};
std::atomic<unsigned> g_queueCount{0};

unsigned queueId(void* queue)
{
    const unsigned n = g_queueCount.load(std::memory_order_acquire);
    for (unsigned i = 0; i < n; ++i)
        if (g_queues[i].queue.load(std::memory_order_relaxed) == queue)
            return i;
    ID3D12CommandQueue* q = static_cast<ID3D12CommandQueue*>(queue);
    D3D12_COMMAND_QUEUE_DESC desc{};
    q->lpVtbl->GetDesc(q, &desc);
    const unsigned creator = intern("unobserved");
    Lock lock;
    const unsigned count = g_queueCount.load(std::memory_order_relaxed);
    for (unsigned i = 0; i < count; ++i)
        if (g_queues[i].queue.load(std::memory_order_relaxed) == queue)
            return i;
    if (count == kMaxQueues)
    {
        g_dropped.fetch_add(1);
        return kMaxQueues;
    }
    g_queues[count].queue.store(queue, std::memory_order_relaxed);
    g_queues[count].type = static_cast<unsigned>(desc.Type);
    g_queues[count].creator = creator;
    g_queueCount.store(count + 1, std::memory_order_release);
    return count;
}

constexpr unsigned kMaxContexts = 64;
// Context ids: 0 immediate, 1.. engine pool, kDiagnosticContext.. diagnostic
// capture (isolated UI/level reference passes), negative = unregistered.
constexpr int kDiagnosticContext = 1000;
std::atomic<int> g_diagnosticContexts{0};
struct ContextInfo
{
    std::atomic<void*> context;
    std::atomic<int> id; // 0 imm, >0 engine deferred, <0 unregistered
};
ContextInfo g_contexts[kMaxContexts]{};
std::atomic<unsigned> g_contextCount{0};
std::atomic<int> g_otherContexts{0};

void setContext(void* context, int id, bool overwrite)
{
    Lock lock;
    const unsigned n = g_contextCount.load(std::memory_order_relaxed);
    for (unsigned i = 0; i < n; ++i)
        if (g_contexts[i].context.load(std::memory_order_relaxed) == context)
        {
            if (overwrite)
                g_contexts[i].id.store(id, std::memory_order_relaxed);
            return;
        }
    if (n == kMaxContexts)
    {
        g_dropped.fetch_add(1);
        return;
    }
    g_contexts[n].context.store(context, std::memory_order_relaxed);
    g_contexts[n].id.store(id, std::memory_order_relaxed);
    g_contextCount.store(n + 1, std::memory_order_release);
}

int contextId(void* context)
{
    const unsigned n = g_contextCount.load(std::memory_order_acquire);
    for (unsigned i = 0; i < n; ++i)
        if (g_contexts[i].context.load(std::memory_order_relaxed) == context)
            return g_contexts[i].id.load(std::memory_order_relaxed);
    const int id = -(g_otherContexts.fetch_add(1) + 1);
    setContext(context, id, false);
    return id;
}

// Command list -> creator (interned caller class). Open addressing; a reused
// address is overwritten by the next CreateCommandList.
constexpr unsigned kMaxLists = 4096;
struct ListInfo
{
    std::atomic<void*> list;
    std::atomic<unsigned> creator;
};
ListInfo g_listInfo[kMaxLists]{};

unsigned listSlot(const void* list) { return static_cast<unsigned>((reinterpret_cast<std::uintptr_t>(list) >> 4) * 2654435761u); }

void noteList(void* list, unsigned creator)
{
    for (unsigned probe = 0; probe < 64; ++probe)
    {
        ListInfo& e = g_listInfo[(listSlot(list) + probe) % kMaxLists];
        void* expected = nullptr;
        if (e.list.compare_exchange_strong(expected, list) || expected == list)
        {
            e.creator.store(creator);
            return;
        }
    }
    g_dropped.fetch_add(1);
}

const char* listOrigin(const void* list)
{
    for (unsigned probe = 0; probe < 64; ++probe)
    {
        const ListInfo& e = g_listInfo[(listSlot(list) + probe) % kMaxLists];
        void* const found = e.list.load();
        if (!found)
            break;
        if (found != list)
            continue;
        const char* const creator = g_strings[e.creator.load()];
        if (std::strcmp(creator, "engine") == 0)
            return "ours";
        if (std::strcmp(creator, "on12") == 0)
            return "on12";
        if (std::strcmp(creator, "runtime:dxgi.dll") == 0)
            return "dxgi";
        return "foreign";
    }
    return "unknown";
}

// ---------------------------------------------------------------- events
enum class Family : unsigned { Queue = 1, Context = 2, Device = 3 };

// key: family(2) slot(9) phase(3) context(16) thread(1) view(2) origin(8)
constexpr unsigned kMaxEvents = 8192;
struct Event
{
    std::atomic<std::uint64_t> key;
    std::atomic<std::uint64_t> count;
};
Event g_events[kMaxEvents]{};

constexpr unsigned kMaxStacks = 1024;
constexpr unsigned kMaxFrames = 16;
struct Stack
{
    std::atomic<std::uint32_t> key; // family, slot, phase, origin
    std::atomic<bool> ready;
    unsigned frames;
    unsigned module[kMaxFrames];
    std::uint32_t rva[kMaxFrames];
};
Stack g_stacks[kMaxStacks]{};

std::uint32_t stackKey(Family family, unsigned slot, unsigned phase, unsigned origin)
{
    return 0x80000000u | (static_cast<unsigned>(family) << 24) | (slot << 12) | (phase << 8) | origin;
}

void captureStack(std::uint32_t key)
{
    for (unsigned probe = 0; probe < 64; ++probe)
    {
        Stack& s = g_stacks[(key * 2654435761u + probe) % kMaxStacks];
        std::uint32_t expected = 0;
        if (s.key.compare_exchange_strong(expected, key))
        {
            void* frames[kMaxFrames]{};
            const unsigned n = CaptureStackBackTrace(2, kMaxFrames, frames, nullptr);
            for (unsigned i = 0; i < n; ++i)
            {
                const ModuleInfo m = moduleOf(frames[i]);
                s.module[i] = m.name;
                s.rva[i] = static_cast<std::uint32_t>(
                    static_cast<const char*>(frames[i]) - reinterpret_cast<const char*>(m.handle));
            }
            s.frames = n;
            s.ready.store(true, std::memory_order_release);
            return;
        }
        if (expected == key)
            return;
    }
    g_dropped.fetch_add(1);
}

// Teardown tail: hooked calls made after the "late" line. They cannot be logged,
// so tailReport() hands them to the debugger when the process detaches. No
// locks and no loader calls on this path.
constexpr unsigned kTailEntries = 8;
struct TailEntry
{
    std::atomic<std::uint32_t> key; // family and slot, 0 = free
    std::atomic<const void*> caller; // first one
    std::atomic<std::uint32_t> count;
};
TailEntry g_tailEntries[kTailEntries]{};
std::atomic<bool> g_tail{false};
std::atomic<std::uint32_t> g_tailD3D11{0};
std::atomic<std::uint32_t> g_tailD3D12{0};

bool tailCall(Family family, unsigned slot, const void* caller)
{
    if (!g_tail.load(std::memory_order_acquire))
        return false;
    (family == Family::Queue ? g_tailD3D12 : g_tailD3D11).fetch_add(1);
    const std::uint32_t key = (static_cast<std::uint32_t>(family) << 16) | (slot + 1);
    for (TailEntry& e : g_tailEntries)
    {
        std::uint32_t found = 0;
        if (e.key.compare_exchange_strong(found, key))
            e.caller.store(caller);
        if (found == 0 || found == key)
        {
            e.count.fetch_add(1);
            break;
        }
    }
    return true;
}

bool sealed()
{
    if (!g_completed.load(std::memory_order_relaxed))
        return false;
    g_late.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void record(Family family, unsigned slot, unsigned context, unsigned origin)
{
    if (sealed())
        return;
    const unsigned over = g_phaseOverride.load(std::memory_order_relaxed);
    const unsigned phase = over ? over - 1 : g_phase.load(std::memory_order_relaxed);
    const unsigned view = g_view.load(std::memory_order_relaxed);
    const unsigned thread = GetCurrentThreadId() == g_mainThread.load(std::memory_order_relaxed) ? 0u : 1u;
    const std::uint64_t key = (static_cast<std::uint64_t>(family) << 39) | (static_cast<std::uint64_t>(slot) << 30)
        | (static_cast<std::uint64_t>(phase) << 27) | (static_cast<std::uint64_t>(context & 0xffff) << 11)
        | (static_cast<std::uint64_t>(thread) << 10) | (static_cast<std::uint64_t>(view) << 8) | (origin & 0xff);
    const std::uint64_t hash = (key * 0x9E3779B97F4A7C15ull) >> 40;
    for (unsigned probe = 0; probe < 64; ++probe)
    {
        Event& e = g_events[(hash + probe) % kMaxEvents];
        std::uint64_t found = e.key.load(std::memory_order_acquire);
        if (found == 0 && e.key.compare_exchange_strong(found, key))
        {
            captureStack(stackKey(family, slot, phase, origin));
            found = key;
        }
        if (found == key)
        {
            e.count.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_dropped.fetch_add(1);
}

// ---------------------------------------------------------------- vtable patching
constexpr unsigned kMaxSlots = 192;
constexpr unsigned kMaxTables = 16;
enum TableKind : unsigned { TableQueue, TableDevice12, TableDevice11, TableKinds, TableContext11 };

// D3D11 contexts keep their vtable in private heap memory and the runtime
// rewrites draw slots at Flush/ExecuteCommandList, so patching it in place
// loses calls. Each context object instead gets a shadow table of thunks;
// a thunk calls through the live original slot, table[-1].
constexpr unsigned kMaxShadows = 96;
struct Shadow
{
    void* object;
    void* table[1 + kMaxSlots];
};
Shadow g_shadows[kMaxShadows]{};
std::atomic<unsigned> g_shadowCount{0};

// table[-1] is the live original table; written and read atomically.
void* originalSlot(void* const* shadow, unsigned slot)
{
    void* const table = std::atomic_ref<void*>(const_cast<void*&>(shadow[-1])).load(std::memory_order_acquire);
    return static_cast<void**>(table)[slot];
}

void* contextOriginal(const void* object, unsigned slot)
{
    void** const vtable = *static_cast<void** const*>(object);
    const auto address = reinterpret_cast<std::uintptr_t>(vtable);
    if (address >= reinterpret_cast<std::uintptr_t>(g_shadows)
        && address < reinterpret_cast<std::uintptr_t>(g_shadows + kMaxShadows))
        return originalSlot(vtable, slot);
    // Another hooker gave the object its own copy of a shadow table.
    const unsigned n = g_shadowCount.load(std::memory_order_acquire);
    for (unsigned i = 0; i < n; ++i)
        if (g_shadows[i].object == object)
            return originalSlot(g_shadows[i].table + 1, slot);
    // Unknown object with a copied table: only the stock runtime's functions are
    // interchangeable between contexts. Count it (the run is rejected), and
    // stop rather than forward into a wrapper's implementation.
    void* const fallback = n ? originalSlot(g_shadows[0].table + 1, slot) : nullptr;
    HMODULE module = nullptr;
    if (!fallback
        || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCWSTR>(fallback), &module)
        || module != GetModuleHandleW(L"d3d11.dll"))
        __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    g_lost.fetch_add(1);
    return fallback;
}

struct Table // read without g_lock on the hooked paths
{
    std::atomic<void**> vtable;
    std::atomic<void*> original[kMaxSlots];
    std::atomic<void*> thunk[kMaxSlots];
};
Table g_tables[TableKinds][kMaxTables]{};
std::atomic<unsigned> g_tableCount[TableKinds]{};

void* originalOf(TableKind kind, const void* object, unsigned slot)
{
    if (kind == TableContext11)
        return contextOriginal(object, slot);
    void** const vtable = *static_cast<void** const*>(object);
    const unsigned n = g_tableCount[kind].load(std::memory_order_acquire);
    for (unsigned i = 0; i < n; ++i)
        if (g_tables[kind][i].vtable.load(std::memory_order_relaxed) == vtable)
            return g_tables[kind][i].original[slot].load(std::memory_order_acquire);
    // Another hooker copied our patched table: use the first original.
    for (unsigned i = 0; i < n; ++i)
        if (void* const original = g_tables[kind][i].original[slot].load(std::memory_order_acquire))
            return original;
    __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    return nullptr;
}

bool writeSlot(void** address, void* value)
{
    DWORD protect = 0;
    if (!VirtualProtect(address, sizeof(void*), PAGE_EXECUTE_READWRITE, &protect))
        return false;
    InterlockedExchangePointer(address, value);
    VirtualProtect(address, sizeof(void*), protect, &protect);
    return true;
}

// Caller holds g_lock.
void patchSlot(TableKind kind, void** vtable, unsigned slot, void* thunk)
{
    unsigned n = g_tableCount[kind].load(std::memory_order_relaxed);
    unsigned i = 0;
    while (i < n && g_tables[kind][i].vtable.load(std::memory_order_relaxed) != vtable)
        ++i;
    if (i == kMaxTables)
    {
        g_dropped.fetch_add(1);
        return;
    }
    Table& t = g_tables[kind][i];
    if (i == n)
    {
        t.vtable.store(vtable, std::memory_order_relaxed);
        g_tableCount[kind].store(n + 1, std::memory_order_release);
    }
    if (vtable[slot] == thunk)
        return;
    t.original[slot].store(vtable[slot], std::memory_order_release); // before the thunk is reachable
    t.thunk[slot].store(thunk, std::memory_order_release);
    if (!writeSlot(&vtable[slot], thunk))
        g_dropped.fetch_add(1);
}

void verifyTables()
{
    Lock lock;
    // Only the immediate and engine-owned contexts are known to be alive.
    for (unsigned i = 0, n = g_shadowCount.load(); i < n; ++i)
    {
        void* const object = g_shadows[i].object;
        for (unsigned c = 0, m = g_contextCount.load(); c < m; ++c)
            if (g_contexts[c].context.load() == object && g_contexts[c].id.load() >= 0 && g_contexts[c].id.load() < kDiagnosticContext
                && *static_cast<void***>(object) != g_shadows[i].table + 1)
            {
                g_lost.fetch_add(1);
                InterlockedExchangePointer(&g_shadows[i].table[0], *static_cast<void***>(object));
                writeSlot(static_cast<void**>(object), g_shadows[i].table + 1);
            }
    }
    for (unsigned kind = 0; kind < TableKinds; ++kind)
        for (unsigned i = 0, n = g_tableCount[kind].load(); i < n; ++i)
        {
            Table& t = g_tables[kind][i];
            void** const vtable = t.vtable.load();
            MEMORY_BASIC_INFORMATION info{};
            if (!VirtualQuery(vtable, &info, sizeof(info)) || info.State != MEM_COMMIT)
                continue;
            for (unsigned slot = 0; slot < kMaxSlots; ++slot)
            {
                void* const thunk = t.thunk[slot].load(std::memory_order_acquire);
                if (thunk && vtable[slot] != thunk)
                {
                    g_lost.fetch_add(1);
                    t.original[slot].store(vtable[slot], std::memory_order_release);
                    writeSlot(&vtable[slot], thunk);
                }
            }
        }
}

#define R5_SLOT(Vtbl, Name) static_cast<unsigned>(offsetof(Vtbl, Name) / sizeof(void*))

// ---------------------------------------------------------------- D3D11 thunks
// Context state/work methods (getters are not submissions and are omitted).
#define R5_CONTEXT_METHODS(X) \
    X(VSSetConstantBuffers) X(PSSetShaderResources) X(PSSetShader) X(PSSetSamplers) X(VSSetShader) \
    X(DrawIndexed) X(Draw) X(Map) X(Unmap) X(PSSetConstantBuffers) X(IASetInputLayout) \
    X(IASetVertexBuffers) X(IASetIndexBuffer) X(DrawIndexedInstanced) X(DrawInstanced) \
    X(GSSetConstantBuffers) X(GSSetShader) X(IASetPrimitiveTopology) X(VSSetShaderResources) \
    X(VSSetSamplers) X(Begin) X(End) X(GetData) X(SetPredication) X(GSSetShaderResources) \
    X(GSSetSamplers) X(OMSetRenderTargets) X(OMSetRenderTargetsAndUnorderedAccessViews) \
    X(OMSetBlendState) X(OMSetDepthStencilState) X(SOSetTargets) X(DrawAuto) \
    X(DrawIndexedInstancedIndirect) X(DrawInstancedIndirect) X(Dispatch) X(DispatchIndirect) \
    X(RSSetState) X(RSSetViewports) X(RSSetScissorRects) X(CopySubresourceRegion) X(CopyResource) \
    X(UpdateSubresource) X(CopyStructureCount) X(ClearRenderTargetView) \
    X(ClearUnorderedAccessViewUint) X(ClearUnorderedAccessViewFloat) X(ClearDepthStencilView) \
    X(GenerateMips) X(SetResourceMinLOD) X(ResolveSubresource) X(ExecuteCommandList) \
    X(HSSetShaderResources) X(HSSetShader) X(HSSetSamplers) X(HSSetConstantBuffers) \
    X(DSSetShaderResources) X(DSSetShader) X(DSSetSamplers) X(DSSetConstantBuffers) \
    X(CSSetShaderResources) X(CSSetUnorderedAccessViews) X(CSSetShader) X(CSSetSamplers) \
    X(CSSetConstantBuffers) X(ClearState) X(Flush) X(FinishCommandList)
#define R5_CONTEXT4_METHODS(X) \
    X(CopySubresourceRegion1) X(UpdateSubresource1) X(DiscardResource) X(DiscardView) \
    X(VSSetConstantBuffers1) X(HSSetConstantBuffers1) X(DSSetConstantBuffers1) \
    X(GSSetConstantBuffers1) X(PSSetConstantBuffers1) X(CSSetConstantBuffers1) X(ClearView) \
    X(DiscardView1) X(Flush1) X(Signal) X(Wait)
#define R5_DEVICE_METHODS(X) \
    X(CreateBuffer) X(CreateTexture1D) X(CreateTexture2D) X(CreateTexture3D) \
    X(CreateShaderResourceView) X(CreateUnorderedAccessView) X(CreateRenderTargetView) \
    X(CreateDepthStencilView) X(CreateInputLayout) X(CreateVertexShader) X(CreateGeometryShader) \
    X(CreateGeometryShaderWithStreamOutput) X(CreatePixelShader) X(CreateHullShader) \
    X(CreateDomainShader) X(CreateComputeShader) X(CreateClassLinkage) X(CreateBlendState) \
    X(CreateDepthStencilState) X(CreateRasterizerState) X(CreateSamplerState) X(CreateQuery) \
    X(CreatePredicate) X(CreateCounter) X(OpenSharedResource)
#define R5_DEVICE5_METHODS(X) \
    X(CreateTexture2D1) X(CreateShaderResourceView1) X(CreateRenderTargetView1) X(CreateFence) \
    X(OpenSharedFence)

const char* g_contextNames[kMaxSlots]{};
const char* g_deviceNames[kMaxSlots]{};

unsigned callerId(const void* caller)
{
    if (!t_tool && moduleOf(caller).who == Who::Exe)
    {
        static const unsigned engine = intern("engine");
        return engine;
    }
    char who[kStringLen];
    const bool dxgi = (t_present || t_swapchain) && std::strcmp(g_strings[moduleOf(caller).name], "dxgi.dll") == 0;
    if (dxgi && t_present)
        std::snprintf(who, sizeof(who), "present-internal"); // DXGI's own D3D11 work for this Present
    else if (dxgi)
        std::snprintf(who, sizeof(who), "runtime-swapchain"); // ... for a swapchain create or resize
    else
        describeCaller(caller, who);
    return intern(who);
}

void recordContext(unsigned slot, void* self, const void* caller)
{
    if (tailCall(Family::Context, slot, caller))
        return;
    record(Family::Context, slot, static_cast<unsigned>(contextId(self)), callerId(caller));
}

void recordDevice(unsigned slot, const void* caller)
{
    if (tailCall(Family::Device, slot, caller))
        return;
    record(Family::Device, slot, 0, callerId(caller));
}

template <unsigned Slot, TableKind Kind, class Fn>
struct Thunk;

template <unsigned Slot, TableKind Kind, class R, class Self, class... A>
struct Thunk<Slot, Kind, R(STDMETHODCALLTYPE*)(Self*, A...)>
{
    static R STDMETHODCALLTYPE call(Self* self, A... a)
    {
        const auto original = reinterpret_cast<R(STDMETHODCALLTYPE*)(Self*, A...)>(originalOf(Kind, self, Slot));
        Outer depth(t_depth11);
        if (depth.outer)
        {
            if constexpr (Kind == TableContext11)
                recordContext(Slot, self, _ReturnAddress());
            else
                recordDevice(Slot, _ReturnAddress());
        }
        return original(self, a...);
    }
};

void patchContext(void* context);

// CreateDeferredContext: record, then register the new context as unowned
// until the engine claims it with registerContext().
template <unsigned Slot, class Fn>
struct CreateContextThunk;

template <unsigned Slot, class Self, class Out>
struct CreateContextThunk<Slot, HRESULT(STDMETHODCALLTYPE*)(Self*, UINT, Out**)>
{
    static HRESULT STDMETHODCALLTYPE call(Self* self, UINT flags, Out** context)
    {
        const auto original = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(Self*, UINT, Out**)>(
            originalOf(TableDevice11, self, Slot));
        Outer depth(t_depth11);
        if (depth.outer)
            recordDevice(Slot, _ReturnAddress());
        const HRESULT hr = original(self, flags, context);
        if (SUCCEEDED(hr) && context && *context)
        {
            setContext(*context, -(g_otherContexts.fetch_add(1) + 1), true);
            patchContext(*context);
        }
        return hr;
    }
};

// Command list ownership: which context recorded each list, and how often the
// lists of each owner were executed. A reused address is overwritten by the
// next FinishCommandList.
constexpr int kUnknownOwner = 0x7fffffff;
constexpr unsigned kMaxRecorded = 256;
struct RecordedList
{
    const void* list;
    int owner;
};
RecordedList g_recorded[kMaxRecorded]{};
struct Executed
{
    int owner;
    std::uint64_t count;
};
constexpr unsigned kMaxExecuted = 64;
Executed g_executed[kMaxExecuted]{};
unsigned g_executedCount = 0;

void noteRecorded(const void* list, int owner)
{
    Lock lock;
    RecordedList* free = nullptr;
    for (RecordedList& e : g_recorded)
    {
        if (e.list == list)
        {
            e.owner = owner;
            return;
        }
        if (!free && !e.list)
            free = &e;
    }
    if (free)
        *free = {list, owner};
    else
        g_dropped.fetch_add(1);
}

void noteExecuted(const void* list)
{
    Lock lock;
    int owner = kUnknownOwner;
    for (const RecordedList& e : g_recorded)
        if (e.list == list)
            owner = e.owner;
    for (unsigned i = 0; i < g_executedCount; ++i)
        if (g_executed[i].owner == owner)
        {
            ++g_executed[i].count;
            return;
        }
    if (g_executedCount == kMaxExecuted)
    {
        g_dropped.fetch_add(1);
        return;
    }
    g_executed[g_executedCount++] = {owner, 1};
}

template <unsigned Slot>
HRESULT STDMETHODCALLTYPE finishThunk(ID3D11DeviceContext4* self, BOOL restore, ID3D11CommandList** list)
{
    const auto original = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext4*, BOOL,
        ID3D11CommandList**)>(originalOf(TableContext11, self, Slot));
    Outer depth(t_depth11);
    if (depth.outer)
        recordContext(Slot, self, _ReturnAddress());
    const HRESULT hr = original(self, restore, list);
    if (depth.outer && SUCCEEDED(hr) && list && *list)
        noteRecorded(*list, contextId(self));
    return hr;
}

template <unsigned Slot>
void STDMETHODCALLTYPE executeListThunk(ID3D11DeviceContext4* self, ID3D11CommandList* list, BOOL restore)
{
    const auto original = reinterpret_cast<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext4*, ID3D11CommandList*, BOOL)>(
        originalOf(TableContext11, self, Slot));
    Outer depth(t_depth11);
    if (depth.outer)
    {
        if (!g_tail.load() && !g_completed.load())
            noteExecuted(list);
        recordContext(Slot, self, _ReturnAddress());
    }
    original(self, list, restore);
}

// Gives one context object its shadow table (idempotent).
void patchContext(void* context)
{
    ID3D11DeviceContext* const c = static_cast<ID3D11DeviceContext*>(context);
    ID3D11DeviceContext4* c4 = nullptr;
    c->lpVtbl->QueryInterface(c, IID_ID3D11DeviceContext4, reinterpret_cast<void**>(&c4));
    const bool extended = c4 && static_cast<void*>(c4) == context;
    if (c4)
        c4->lpVtbl->Release(c4);
    const unsigned slots = extended ? sizeof(ID3D11DeviceContext4Vtbl) / sizeof(void*)
                                    : sizeof(ID3D11DeviceContextVtbl) / sizeof(void*);
    static_assert(sizeof(ID3D11DeviceContext4Vtbl) / sizeof(void*) <= kMaxSlots);

    Lock lock;
    unsigned n = g_shadowCount.load(std::memory_order_relaxed);
    unsigned i = 0;
    while (i < n && g_shadows[i].object != context)
        ++i;
    void** const current = *static_cast<void***>(context);
    if (i < n && current == g_shadows[i].table + 1)
        return;
    if (i == kMaxShadows)
    {
        g_dropped.fetch_add(1);
        return;
    }
    Shadow& s = g_shadows[i];
    s.object = context;
    InterlockedExchangePointer(&s.table[0], current);
    std::memcpy(s.table + 1, current, slots * sizeof(void*));
#define X(Name) \
    g_contextNames[R5_SLOT(ID3D11DeviceContext4Vtbl, Name)] = #Name; \
    s.table[1 + R5_SLOT(ID3D11DeviceContext4Vtbl, Name)] = \
        reinterpret_cast<void*>(&Thunk<R5_SLOT(ID3D11DeviceContext4Vtbl, Name), TableContext11, \
            decltype(ID3D11DeviceContext4Vtbl::Name)>::call);
    R5_CONTEXT_METHODS(X)
    if (extended)
    {
        R5_CONTEXT4_METHODS(X)
    }
#undef X
    s.table[1 + R5_SLOT(ID3D11DeviceContext4Vtbl, FinishCommandList)] =
        reinterpret_cast<void*>(&finishThunk<R5_SLOT(ID3D11DeviceContext4Vtbl, FinishCommandList)>);
    s.table[1 + R5_SLOT(ID3D11DeviceContext4Vtbl, ExecuteCommandList)] =
        reinterpret_cast<void*>(&executeListThunk<R5_SLOT(ID3D11DeviceContext4Vtbl, ExecuteCommandList)>);
    if (i == n)
        g_shadowCount.store(n + 1, std::memory_order_release);
    if (!writeSlot(static_cast<void**>(context), s.table + 1))
        g_dropped.fetch_add(1);
}

void patchDevice11(void* device, bool extended)
{
    void** const vtable = *static_cast<void***>(device);
    Lock lock;
#define X(Name) \
    g_deviceNames[R5_SLOT(ID3D11Device5Vtbl, Name)] = #Name; \
    patchSlot(TableDevice11, vtable, R5_SLOT(ID3D11Device5Vtbl, Name), \
        reinterpret_cast<void*>(&Thunk<R5_SLOT(ID3D11Device5Vtbl, Name), TableDevice11, \
            decltype(ID3D11Device5Vtbl::Name)>::call));
#define Y(Name) \
    g_deviceNames[R5_SLOT(ID3D11Device5Vtbl, Name)] = #Name; \
    patchSlot(TableDevice11, vtable, R5_SLOT(ID3D11Device5Vtbl, Name), \
        reinterpret_cast<void*>(&CreateContextThunk<R5_SLOT(ID3D11Device5Vtbl, Name), \
            decltype(ID3D11Device5Vtbl::Name)>::call));
    R5_DEVICE_METHODS(X)
    Y(CreateDeferredContext)
    if (extended)
    {
        R5_DEVICE5_METHODS(X)
        Y(CreateDeferredContext1) Y(CreateDeferredContext2) Y(CreateDeferredContext3)
    }
#undef X
#undef Y
}

// ---------------------------------------------------------------- D3D12 thunks
constexpr unsigned kExecuteSlot = R5_SLOT(ID3D12CommandQueueVtbl, ExecuteCommandLists);
constexpr unsigned kCreateQueueSlot = R5_SLOT(ID3D12DeviceVtbl, CreateCommandQueue);
constexpr unsigned kCreateListSlot = R5_SLOT(ID3D12DeviceVtbl, CreateCommandList);
constexpr unsigned kCreateList1Slot = R5_SLOT(ID3D12Device4Vtbl, CreateCommandList1);

void STDMETHODCALLTYPE executeThunk(ID3D12CommandQueue* self, UINT count, ID3D12CommandList* const* lists)
{
    const auto original = reinterpret_cast<decltype(&executeThunk)>(originalOf(TableQueue, self, kExecuteSlot));
    Outer depth(t_depthQueue);
    if (depth.outer && !tailCall(Family::Queue, kExecuteSlot, _ReturnAddress()))
    {
        char who[kStringLen];
        const ModuleInfo module = moduleOf(_ReturnAddress());
        if (module.who == Who::Exe)
        {
            if (t_tool)
                std::snprintf(who, sizeof(who), "tool:%s", t_tool);
            else if (t_site)
                std::snprintf(who, sizeof(who), "engine:%s", t_site);
            else
                std::snprintf(who, sizeof(who), "untagged");
        }
        else if (t_present && std::strcmp(g_strings[module.name], "dxgi.dll") == 0)
            std::snprintf(who, sizeof(who), "present-internal"); // DXGI's own submission for this Present
        else if (t_present && module.who == Who::Foreign)
            std::snprintf(who, sizeof(who), "tool:%s", g_strings[module.name]); // a third-party Present hook
        else
            describeCaller(_ReturnAddress(), who);
        // An outermost call made by the debug layer is its deferred replay
        // (from its own thread) of a submission already recorded above.
        const bool replay = std::strcmp(who, "runtime:d3d12sdklayers.dll") == 0;
        if (replay)
            std::snprintf(who, sizeof(who), "replay");
        const char* provenance = "none";
        for (UINT i = 0; i < count; ++i)
        {
            const char* const one = listOrigin(lists[i]);
            if (i == 0)
                provenance = one;
            else if (std::strcmp(provenance, one) != 0)
                provenance = "mixed";
        }
        char origin[kStringLen];
        std::snprintf(origin, sizeof(origin), "%.60s/%s", who, replay ? "debuglayer" : provenance);
        if (!replay && !g_completed.load(std::memory_order_relaxed))
            g_lists.fetch_add(count, std::memory_order_relaxed);
        record(Family::Queue, kExecuteSlot, queueId(self), intern(origin));
    }
    original(self, count, lists);
}

void patchQueue(void* queue)
{
    void** const vtable = *static_cast<void***>(queue);
    Lock lock;
    patchSlot(TableQueue, vtable, kExecuteSlot, reinterpret_cast<void*>(&executeThunk));
}

HRESULT STDMETHODCALLTYPE createQueueThunk(ID3D12Device* self, const D3D12_COMMAND_QUEUE_DESC* desc, REFIID riid, void** queue)
{
    const auto original = reinterpret_cast<decltype(&createQueueThunk)>(originalOf(TableDevice12, self, kCreateQueueSlot));
    Outer depth(t_depth12);
    const HRESULT hr = original(self, desc, riid, queue);
    if (depth.outer && SUCCEEDED(hr) && queue && *queue)
    {
        char who[kStringLen];
        describeCaller(_ReturnAddress(), who);
        patchQueue(*queue);
        const unsigned id = queueId(*queue);
        if (id < kMaxQueues)
        {
            g_queues[id].creator = intern(who);
            g_queues[id].type = static_cast<unsigned>(desc->Type); // a recycled address
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE createListThunk(ID3D12Device* self, UINT node, D3D12_COMMAND_LIST_TYPE type,
    ID3D12CommandAllocator* allocator, ID3D12PipelineState* state, REFIID riid, void** list)
{
    const auto original = reinterpret_cast<decltype(&createListThunk)>(originalOf(TableDevice12, self, kCreateListSlot));
    Outer depth(t_depth12);
    const HRESULT hr = original(self, node, type, allocator, state, riid, list);
    if (depth.outer && SUCCEEDED(hr) && list && *list)
    {
        char who[kStringLen];
        describeCaller(_ReturnAddress(), who);
        noteList(*list, intern(who));
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE createList1Thunk(ID3D12Device4* self, UINT node, D3D12_COMMAND_LIST_TYPE type,
    D3D12_COMMAND_LIST_FLAGS listFlags, REFIID riid, void** list)
{
    const auto original = reinterpret_cast<decltype(&createList1Thunk)>(originalOf(TableDevice12, self, kCreateList1Slot));
    Outer depth(t_depth12);
    const HRESULT hr = original(self, node, type, listFlags, riid, list);
    if (depth.outer && SUCCEEDED(hr) && list && *list)
    {
        char who[kStringLen];
        describeCaller(_ReturnAddress(), who);
        noteList(*list, intern(who));
    }
    return hr;
}

void patchDevice12(void* device)
{
    ID3D12Device* const d = static_cast<ID3D12Device*>(device);
    ID3D12Device4* d4 = nullptr;
    d->lpVtbl->QueryInterface(d, IID_ID3D12Device4, reinterpret_cast<void**>(&d4));
    {
        Lock lock;
        void** const vtable = *static_cast<void***>(device);
        patchSlot(TableDevice12, vtable, kCreateQueueSlot, reinterpret_cast<void*>(&createQueueThunk));
        patchSlot(TableDevice12, vtable, kCreateListSlot, reinterpret_cast<void*>(&createListThunk));
        if (d4)
            patchSlot(TableDevice12, *reinterpret_cast<void***>(d4), kCreateList1Slot,
                reinterpret_cast<void*>(&createList1Thunk));
    }
    if (d4)
        d4->lpVtbl->Release(d4);
}

// ---------------------------------------------------------------- injection
void* g_injectDevice11 = nullptr;
void* g_injectImmediate = nullptr;
int g_injectQueryOk = -1;
int g_injectListOk = -1;
std::atomic<void*> g_engineQueue{nullptr};
std::atomic<bool> g_injected{false};
int g_injectSubmitOk = -1;
int g_injectD3D11Ok = -1;

bool warpDevice(ID3D12Device** device)
{
    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory4, reinterpret_cast<void**>(&factory))))
        return false;
    IDXGIAdapter* adapter = nullptr;
    HRESULT hr = factory->lpVtbl->EnumWarpAdapter(factory, IID_IDXGIAdapter, reinterpret_cast<void**>(&adapter));
    factory->lpVtbl->Release(factory);
    if (FAILED(hr))
        return false;
    hr = D3D12CreateDevice(reinterpret_cast<IUnknown*>(adapter), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device,
        reinterpret_cast<void**>(device));
    adapter->lpVtbl->Release(adapter);
    return SUCCEEDED(hr);
}

// One empty list submitted from a new thread with no SubmitScope.
bool submitStray()
{
    ID3D12CommandQueue* queue = static_cast<ID3D12CommandQueue*>(g_engineQueue.load());
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* own = nullptr;
    if (queue)
    {
        if (FAILED(queue->lpVtbl->GetDevice(queue, IID_ID3D12Device, reinterpret_cast<void**>(&device))))
            return false;
    }
    else
    {
        D3D12_COMMAND_QUEUE_DESC desc{};
        if (!warpDevice(&device)
            || FAILED(device->lpVtbl->CreateCommandQueue(device, &desc, IID_ID3D12CommandQueue,
                reinterpret_cast<void**>(&own))))
        {
            if (device)
                device->lpVtbl->Release(device);
            return false;
        }
        queue = own;
    }
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool ok = event
        && SUCCEEDED(device->lpVtbl->CreateCommandAllocator(device, D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_ID3D12CommandAllocator, reinterpret_cast<void**>(&allocator)))
        && SUCCEEDED(device->lpVtbl->CreateCommandList(device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
            nullptr, IID_ID3D12GraphicsCommandList, reinterpret_cast<void**>(&list)))
        && SUCCEEDED(device->lpVtbl->CreateFence(device, 0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence,
            reinterpret_cast<void**>(&fence)))
        && SUCCEEDED(list->lpVtbl->Close(list));
    if (ok)
    {
        ID3D12CommandList* const lists[] = {reinterpret_cast<ID3D12CommandList*>(list)};
        queue->lpVtbl->ExecuteCommandLists(queue, 1, lists);
        ok = SUCCEEDED(queue->lpVtbl->Signal(queue, fence, 1))
            && SUCCEEDED(fence->lpVtbl->SetEventOnCompletion(fence, 1, event))
            && WaitForSingleObject(event, 5000) == WAIT_OBJECT_0;
    }
    if (fence)
        fence->lpVtbl->Release(fence);
    if (list)
        list->lpVtbl->Release(list);
    if (allocator)
        allocator->lpVtbl->Release(allocator);
    if (own)
        own->lpVtbl->Release(own);
    device->lpVtbl->Release(device);
    if (event)
        CloseHandle(event);
    return ok;
}

// One ClearState on a context nobody registered, so no engine state changes.
bool strayD3D11()
{
    ID3D11Device* const device = static_cast<ID3D11Device*>(g_injectDevice11);
    if (!device)
        return false;
    ID3D11DeviceContext* context = nullptr;
    if (FAILED(device->lpVtbl->CreateDeferredContext(device, 0, &context)))
        return false;
    context->lpVtbl->ClearState(context);
    context->lpVtbl->Release(context);
    return true;
}

// Translated work a native frame must not contain, issued like engine code:
// from the main thread, on the engine's device and its first pool context.
bool injectedQuery()
{
    ID3D11Device* const device = static_cast<ID3D11Device*>(g_injectDevice11);
    ID3D11DeviceContext* const imm = static_cast<ID3D11DeviceContext*>(g_injectImmediate);
    if (!device || !imm)
        return false;
    D3D11_QUERY_DESC desc{};
    desc.Query = D3D11_QUERY_OCCLUSION;
    ID3D11Query* query = nullptr;
    if (FAILED(device->lpVtbl->CreateQuery(device, &desc, &query)))
        return false;
    ID3D11Asynchronous* const async = reinterpret_cast<ID3D11Asynchronous*>(query);
    imm->lpVtbl->Begin(imm, async);
    imm->lpVtbl->End(imm, async);
    query->lpVtbl->Release(query);
    return true;
}

bool injectedList()
{
    ID3D11DeviceContext* const imm = static_cast<ID3D11DeviceContext*>(g_injectImmediate);
    ID3D11DeviceContext* pool = nullptr;
    for (unsigned i = 0, n = g_contextCount.load(); i < n && !pool; ++i)
        if (g_contexts[i].id.load() == 1)
            pool = static_cast<ID3D11DeviceContext*>(g_contexts[i].context.load());
    if (!imm || !pool)
        return false;
    pool->lpVtbl->ClearState(pool);
    ID3D11CommandList* list = nullptr;
    if (FAILED(pool->lpVtbl->FinishCommandList(pool, FALSE, &list)))
        return false;
    imm->lpVtbl->ExecuteCommandList(imm, list, TRUE); // keeps the immediate state
    list->lpVtbl->Release(list);
    return true;
}

void runInjection()
{
    if (g_injected.exchange(true))
        return;
    std::thread worker([] {
        if (flags().injectSubmit)
            g_injectSubmitOk = submitStray() ? 1 : 0;
        if (flags().injectD3D11)
            g_injectD3D11Ok = strayD3D11() ? 1 : 0;
    });
    worker.join();
    if (flags().injectQuery)
        g_injectQueryOk = injectedQuery() ? 1 : 0;
    if (flags().injectList)
        g_injectListOk = injectedList() ? 1 : 0;
}

// ---------------------------------------------------------------- emission
void exeHash(char (&out)[17])
{
    std::snprintf(out, sizeof(out), "unavailable");
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH))
        return;
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0
        && BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0)
    {
        static unsigned char buffer[1 << 16];
        DWORD read = 0;
        bool ok = true;
        while (ok && ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read)
            ok = BCryptHashData(hash, buffer, read, 0) >= 0;
        unsigned char digest[32]{};
        if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0)
            for (unsigned i = 0; i < 8; ++i)
                std::snprintf(out + i * 2, 3, "%02x", digest[i]);
    }
    if (hash)
        BCryptDestroyHash(hash);
    if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
}

void emitRows(LogFn logFn)
{
    char line[128];
    for (unsigned i = 0; i < kRowCount; ++i)
    {
        const unsigned long long v = g_counts[i].load(std::memory_order_relaxed);
        std::snprintf(line, sizeof(line), "R5AUDIT row %s %llu", kRowNames[i], v);
        logFn(line);
    }
}

// ---------------------------------------------------------------- teardown tail
struct TailLine
{
    char text[200]{};
    unsigned used = 0;
    void add(const char* part)
    {
        while (*part && used + 2 < sizeof(text))
            text[used++] = *part++;
    }
    void add(std::uint64_t value, unsigned base = 10)
    {
        char digits[24]{};
        unsigned n = 22;
        do
            digits[n--] = "0123456789abcdef"[value % base];
        while (value /= base);
        add(digits + n + 1);
    }
    void send()
    {
        text[used] = '\n';
        OutputDebugStringA(text);
        *this = {};
    }
};

// Exe TLS callbacks get DLL_PROCESS_DETACH after atexit handlers, static
// destructors and every DLL's detach: the last user code of the process.
void NTAPI tailReport(PVOID, DWORD reason, PVOID)
{
    if (reason != DLL_PROCESS_DETACH || !g_tail.load())
        return;
    TailLine line;
    line.add("R5TAIL d3d11=");
    line.add(g_tailD3D11.load());
    line.add(" d3d12=");
    line.add(g_tailD3D12.load());
    line.send();
    for (const TailEntry& e : g_tailEntries)
    {
        const std::uint32_t key = e.key.load();
        if (!key)
            continue;
        const Family family = static_cast<Family>(key >> 16);
        const unsigned slot = (key & 0xffff) - 1;
        const char* const name = family == Family::Queue ? "ExecuteCommandLists"
            : family == Family::Context ? g_contextNames[slot] : g_deviceNames[slot];
        const char* const caller = static_cast<const char*>(e.caller.load());
        line.add("R5TAIL call ");
        line.add(family == Family::Queue ? "d3d12 " : family == Family::Context ? "d3d11ctx " : "d3d11dev ");
        line.add(name ? name : "?");
        line.add(" ");
        bool known = false;
        for (unsigned i = 0, n = g_moduleCount.load(); i < n && !known; ++i)
        {
            const char* const base = reinterpret_cast<const char*>(g_modules[i].handle);
            if (caller >= base && caller < g_modules[i].end)
            {
                line.add(g_strings[g_modules[i].name]);
                line.add("+0x");
                line.add(static_cast<std::uint64_t>(caller - base), 16);
                known = true;
            }
        }
        if (!known)
        {
            line.add("0x");
            line.add(reinterpret_cast<std::uintptr_t>(caller), 16);
        }
        line.add(" x");
        line.add(e.count.load());
        line.send();
    }
}

constexpr const char* kPhaseNames[] = {"startup", "loading", "menu", "game", "pause", "resize", "shutdown", "?"};
constexpr const char* kViewNames[] = {"outside", "main", "pip", "?"};

const char* queueType(unsigned type)
{
    return type == 0 ? "direct" : type == 2 ? "compute" : type == 3 ? "copy" : "other";
}

void nameContext(int context, char (&out)[32])
{
    if (context == 0)
        std::snprintf(out, sizeof(out), "imm");
    else if (context >= kDiagnosticContext)
        std::snprintf(out, sizeof(out), "diag%d", context - kDiagnosticContext + 1);
    else if (context > 0)
        std::snprintf(out, sizeof(out), "def%d", context);
    else
        std::snprintf(out, sizeof(out), "other%d", -context);
}

// "tool:<x>.dll" / "driver:<x>.dll": another module, not a tagged engine tool.
bool isExternal(const char* who, const char* kind)
{
    const size_t length = std::strlen(who);
    return std::strncmp(who, kind, std::strlen(kind)) == 0 && length > 4 && std::strcmp(who + length - 4, ".dll") == 0;
}

void emitEvents(LogFn logFn, unsigned& events)
{
    struct Totals
    {
        unsigned long long ecl, engine, on12, untagged, foreign, tool, imm, def, other, dev, exec, finish, replay,
            present, driver, diag, extTool, extDriver, present11, swapchain11;
    } t{};
    char line[768];
    const unsigned queues = g_queueCount.load();
    for (unsigned i = 0; i < queues; ++i)
    {
        std::snprintf(line, sizeof(line), "R5AUDIT queue q%u %s %s", i, queueType(g_queues[i].type),
            g_strings[g_queues[i].creator]);
        logFn(line);
    }
    events = 0;
    for (const Event& e : g_events)
    {
        const std::uint64_t key = e.key.load();
        if (!key)
            continue;
        const unsigned long long count = e.count.load();
        const Family family = static_cast<Family>(key >> 39);
        const unsigned slot = static_cast<unsigned>(key >> 30) & 0x1ff;
        const unsigned phase = static_cast<unsigned>(key >> 27) & 7;
        const int context = static_cast<std::int16_t>(static_cast<std::uint16_t>(key >> 11));
        const unsigned thread = static_cast<unsigned>(key >> 10) & 1;
        const unsigned view = static_cast<unsigned>(key >> 8) & 3;
        const unsigned origin = static_cast<unsigned>(key) & 0xff;
        const char* familyName = "d3d12";
        const char* slotName = "ExecuteCommandLists";
        char contextName[32];
        if (family == Family::Queue)
        {
            std::snprintf(contextName, sizeof(contextName), "q%d", context);
            const char* const who = g_strings[origin];
            const bool replayed = std::strncmp(who, "replay/", 7) == 0;
            if (replayed)
                t.replay += count;
            else
                t.ecl += count;
            if (replayed)
                ;
            else if (std::strncmp(who, "engine:", 7) == 0)
                t.engine += count;
            else if (std::strncmp(who, "on12/", 5) == 0)
                t.on12 += count;
            else if (std::strncmp(who, "untagged/", 9) == 0)
                t.untagged += count;
            else if (std::strncmp(who, "tool:", 5) == 0)
                t.tool += count;
            else if (std::strncmp(who, "driver:", 7) == 0)
                t.driver += count;
            else if (std::strncmp(who, "present-internal/", 17) == 0)
                t.present += count;
            else
                t.foreign += count;
        }
        else if (family == Family::Context)
        {
            familyName = "d3d11ctx";
            slotName = g_contextNames[slot] ? g_contextNames[slot] : "?";
            nameContext(context, contextName);
            // Overlay and driver modules are counted apart from engine work.
            const char* const who = g_strings[origin];
            if (isExternal(who, "tool:"))
                t.extTool += count;
            else if (isExternal(who, "driver:"))
                t.extDriver += count;
            else if (std::strcmp(who, "present-internal") == 0)
                t.present11 += count;
            else if (std::strcmp(who, "runtime-swapchain") == 0)
                t.swapchain11 += count;
            else if (context == 0)
                t.imm += count;
            else if (context >= kDiagnosticContext)
                t.diag += count;
            else if (context > 0)
                t.def += count;
            else
                t.other += count;
            if (std::strcmp(slotName, "ExecuteCommandList") == 0)
                t.exec += count;
            if (std::strcmp(slotName, "FinishCommandList") == 0)
                t.finish += count;
        }
        else
        {
            familyName = "d3d11dev";
            slotName = g_deviceNames[slot] ? g_deviceNames[slot] : "?";
            std::snprintf(contextName, sizeof(contextName), "dev");
            if (isExternal(g_strings[origin], "tool:"))
                t.extTool += count;
            else if (isExternal(g_strings[origin], "driver:"))
                t.extDriver += count;
            else if (std::strcmp(g_strings[origin], "present-internal") == 0)
                t.present11 += count;
            else if (std::strcmp(g_strings[origin], "runtime-swapchain") == 0)
                t.swapchain11 += count;
            else
                t.dev += count;
        }
        const std::uint32_t wanted = stackKey(family, slot, phase, origin);
        char stackId[16] = "-";
        for (unsigned probe = 0; probe < 64; ++probe)
            if (g_stacks[(wanted * 2654435761u + probe) % kMaxStacks].key.load() == wanted)
            {
                std::snprintf(stackId, sizeof(stackId), "%08x", wanted);
                break;
            }
        std::snprintf(line, sizeof(line), "R5AUDIT ev %s %s %s %s %s %s %s %llu %s", familyName, slotName,
            kPhaseNames[phase], contextName, thread ? "worker" : "main", kViewNames[view], g_strings[origin],
            count, stackId);
        logFn(line);
        ++events;
    }
    for (unsigned i = 0; i < g_executedCount; ++i)
    {
        char owner[32] = "unknown";
        if (g_executed[i].owner != kUnknownOwner)
            nameContext(g_executed[i].owner, owner);
        std::snprintf(line, sizeof(line), "R5AUDIT executed %s %llu", owner,
            static_cast<unsigned long long>(g_executed[i].count));
        logFn(line);
    }
    for (const Stack& s : g_stacks)
    {
        if (!s.ready.load(std::memory_order_acquire))
            continue;
        int used = std::snprintf(line, sizeof(line), "R5AUDIT stack %08x", s.key.load());
        for (unsigned i = 0; i < s.frames && used < static_cast<int>(sizeof(line)) - 100; ++i)
            used += std::snprintf(line + used, sizeof(line) - used, " %s+0x%x", g_strings[s.module[i]], s.rva[i]);
        logFn(line);
    }
    if (g_injected.load())
    {
        std::snprintf(line, sizeof(line), "R5AUDIT injected bg_submit=%d d3d11_call=%d query=%d deferred_list=%d",
            g_injectSubmitOk, g_injectD3D11Ok, g_injectQueryOk, g_injectListOk);
        logFn(line);
    }
    std::snprintf(line, sizeof(line), "R5AUDIT hooks queue=%u device12=%u context=%u device11=%u lost=%llu",
        g_tableCount[TableQueue].load(), g_tableCount[TableDevice12].load(), g_shadowCount.load(),
        g_tableCount[TableDevice11].load(), static_cast<unsigned long long>(g_lost.load()));
    logFn(line);
    std::snprintf(line, sizeof(line),
        "R5AUDIT total ecl=%llu lists=%llu ecl_engine=%llu ecl_on12=%llu ecl_untagged=%llu ecl_foreign=%llu "
        "ecl_tool=%llu d3d11_imm=%llu d3d11_def=%llu d3d11_other=%llu d3d11_dev=%llu d3d11_exec=%llu "
        "d3d11_finish=%llu ecl_replay=%llu ecl_present=%llu ecl_driver=%llu d3d11_diag=%llu d3d11_tool=%llu "
        "d3d11_driver=%llu d3d11_present=%llu d3d11_swapchain=%llu",
        t.ecl, static_cast<unsigned long long>(g_lists.load()), t.engine, t.on12, t.untagged, t.foreign, t.tool,
        t.imm, t.def, t.other, t.dev, t.exec, t.finish, t.replay, t.present,
        t.driver, t.diag, t.extTool, t.extDriver, t.present11, t.swapchain11);
    logFn(line);
}
} // namespace

bool enabled()
{
    return flags().audit;
}

bool noLegacyRequested()
{
    return flags().noLegacy;
}

bool noLegacyFlagsValid(bool selectionOk)
{
    const Flags& f = flags();
    return selectionOk && f.audit && f.noLegacy && f.nativeExact && f.levelLive && f.levelLiveNoImport;
}

bool nativeOnlyRequested()
{
    return flags().nativeOnly;
}

bool nativeOnlyFlagsValid(bool selectionOk)
{
    const Flags& f = flags();
    return selectionOk && f.nativeOnly && !f.noLegacy && f.nativeExact &&
        f.levelLive && f.levelLiveNoImport;
}

void count(Id id)
{
    if (!flags().audit)
        return;
    const unsigned idx = static_cast<unsigned>(id);
    if (idx < kRowCount)
        g_counts[idx].fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t read(Id id)
{
    const unsigned idx = static_cast<unsigned>(id);
    return (idx < kRowCount) ? g_counts[idx].load(std::memory_order_relaxed) : 0;
}

void installD3D12()
{
    if (!flags().audit)
        return;
    g_mainThread.store(GetCurrentThreadId());
    intern("?");
    Outer depth(t_depth12); // the throwaway device and queues are not process activity
    ID3D12Device* device = nullptr;
    if (!warpDevice(&device))
        return; // hooks row then reports queue=0 and the checker rejects
    patchDevice12(device);
    constexpr D3D12_COMMAND_LIST_TYPE types[] = {
        D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_LIST_TYPE_COPY};
    for (const auto type : types)
    {
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = type;
        ID3D12CommandQueue* queue = nullptr;
        if (SUCCEEDED(device->lpVtbl->CreateCommandQueue(device, &desc, IID_ID3D12CommandQueue,
                reinterpret_cast<void**>(&queue))))
        {
            patchQueue(queue);
            queue->lpVtbl->Release(queue);
        }
    }
    device->lpVtbl->Release(device);
}

void installQueue(void* queue)
{
    if (!flags().audit || !queue)
        return;
    patchQueue(queue);
    ID3D12CommandQueue* const q = static_cast<ID3D12CommandQueue*>(queue);
    ID3D12Device* device = nullptr;
    if (SUCCEEDED(q->lpVtbl->GetDevice(q, IID_ID3D12Device, reinterpret_cast<void**>(&device))))
    {
        patchDevice12(device); // a debug-layer wrapper has its own tables
        device->lpVtbl->Release(device);
    }
    const unsigned id = queueId(queue);
    if (id < kMaxQueues && std::strcmp(g_strings[g_queues[id].creator], "unobserved") == 0)
        g_queues[id].creator = intern("engine");
    g_engineQueue.store(queue);
}

void installD3D11(void* device, void* immediateContext)
{
    if (!flags().audit || !device || !immediateContext)
        return;
    g_injectDevice11 = device;
    g_injectImmediate = immediateContext;
    ID3D11Device* const d = static_cast<ID3D11Device*>(device);
    ID3D11DeviceContext* const c = static_cast<ID3D11DeviceContext*>(immediateContext);
    setContext(c, 0, true);
    patchContext(c);
    patchDevice11(d, false);
    ID3D11Device5* d5 = nullptr;
    if (SUCCEEDED(d->lpVtbl->QueryInterface(d, IID_ID3D11Device5, reinterpret_cast<void**>(&d5))))
    {
        patchDevice11(d5, true);
        d5->lpVtbl->Release(d5);
    }
}

void registerContext(void* context, unsigned id)
{
    if (!flags().audit || !context)
        return;
    setContext(context, static_cast<int>(id), true);
    patchContext(context);
}

void registerDiagnosticContext(void* context)
{
    if (!flags().audit || !context)
        return;
    setContext(context, kDiagnosticContext + g_diagnosticContexts.fetch_add(1), true);
    patchContext(context);
}

// The capture ended: the context (and whatever is later allocated at its
// address) is unregistered again, so further use of it is rejected.
void releaseDiagnosticContext(void* context)
{
    if (!flags().audit || !context)
        return;
    setContext(context, -(g_otherContexts.fetch_add(1) + 1), true);
}

DiagnosticContextScope::DiagnosticContextScope(void* next) : context(next) { registerDiagnosticContext(next); }
DiagnosticContextScope::~DiagnosticContextScope() { releaseDiagnosticContext(context); }

void setPhase(Phase phase)
{
    g_phase.store(static_cast<unsigned>(phase), std::memory_order_relaxed);
}

void setView(View view)
{
    g_view.store(static_cast<unsigned>(view), std::memory_order_relaxed);
}

View view()
{
    return static_cast<View>(g_view.load(std::memory_order_relaxed));
}

void frameEnd(Phase phase)
{
    if (!flags().audit)
        return;
    setPhase(phase);
    verifyTables();
    if (phase == Phase::Game
        && (flags().injectSubmit || flags().injectD3D11 || flags().injectQuery || flags().injectList))
        runInjection();
}

PhaseScope::PhaseScope(Phase phase)
    : previous(g_phaseOverride.exchange(static_cast<unsigned>(phase) + 1))
{
}
PhaseScope::~PhaseScope() { g_phaseOverride.store(previous); }

ViewScope::ViewScope(View next) : previous(view()) { setView(next); }
ViewScope::~ViewScope() { setView(previous); }

SwapchainScope::SwapchainScope() { ++t_swapchain; }
SwapchainScope::~SwapchainScope() { --t_swapchain; }

PresentScope::PresentScope() { ++t_present; }
PresentScope::~PresentScope() { --t_present; }

SubmitScope::SubmitScope(const char* site) : previous(t_site) { t_site = site; }
SubmitScope::~SubmitScope() { t_site = previous; }

ToolScope::ToolScope(const char* tool) : previous(t_tool) { t_tool = tool; }
ToolScope::~ToolScope() { t_tool = previous; }

void emitCompleted(LogFn logFn, const char* mode)
{
    if (!logFn || !flags().audit)
        return;
    if (g_emitted.exchange(true, std::memory_order_acq_rel))
        return;
    g_completed.store(true, std::memory_order_release); // later calls are "late"
    char hash[17]{};
    exeHash(hash);
    char line[128];
    std::snprintf(line, sizeof(line), "R5AUDIT begin v=2 mode=%s exe=%s", mode ? mode : "unknown", hash);
    logFn(line);
    emitRows(logFn);
    unsigned events = 0;
    emitEvents(logFn, events);
    std::snprintf(line, sizeof(line), "R5AUDIT end rows=%u events=%u dropped=%llu", kRowCount, events,
        static_cast<unsigned long long>(g_dropped.load()));
    logFn(line);
}

void emitStop(LogFn logFn, const char* stopId)
{
    g_stopped.store(true, std::memory_order_release);
    if (!logFn)
        return;
    if (g_emitted.exchange(true, std::memory_order_acq_rel))
        return;
    logFn("R5AUDIT begin v=1 mode=probe");
    emitRows(logFn);
    char line[128];
    std::snprintf(line, sizeof(line), "R5AUDIT stop %s", stopId ? stopId : "unknown");
    logFn(line);
}

void emitStopWithStack(LogFn logFn, const char* stopId)
{
    void* frames[32]{};
    const USHORT count = CaptureStackBackTrace(0, 32, frames, nullptr);
    emitStop(logFn, stopId);
    if (!logFn)
        return;
    char line[160];
    for (USHORT i = 0; i < count; ++i)
    {
        std::snprintf(line, sizeof(line), "R5STACK %s %u %p",
            stopId ? stopId : "unknown", static_cast<unsigned>(i), frames[i]);
        logFn(line);
    }
}

void emitLate(LogFn logFn)
{
    if (!logFn || !g_completed.load())
        return;
    char line[64];
    std::snprintf(line, sizeof(line), "R5AUDIT late count=%llu", static_cast<unsigned long long>(g_late.load()));
    logFn(line);
    g_tail.store(true, std::memory_order_release); // tailReport() covers the rest
}

void NTAPI tailThunk(PVOID module, DWORD reason, PVOID reserved)
{
    tailReport(module, reason, reserved);
}

bool stopped()
{
    return g_stopped.load(std::memory_order_acquire);
}
} // namespace r5_audit

// Keeps the TLS directory and the callback in the image.
#pragma comment(linker, "/INCLUDE:_tls_used")
#pragma comment(linker, "/INCLUDE:r5AuditTailCallback")
#pragma section(".CRT$XLY", long, read)
extern "C" __declspec(allocate(".CRT$XLY")) extern const PIMAGE_TLS_CALLBACK r5AuditTailCallback = r5_audit::tailThunk;

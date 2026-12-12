#pragma once
#include <windows.h>
#include <d3d12.h>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace native12 {
enum class Retirement { complete, removed, pending };
constexpr Retirement classify(std::uint64_t completed, std::uint64_t target, bool removed) {
    return completed == UINT64_MAX || removed ? Retirement::removed
           : completed >= target              ? Retirement::complete
                                              : Retirement::pending;
}
static_assert(classify(4, 5, false) == Retirement::pending, "timeout with work in flight must not unwind");
static_assert(classify(5, 5, false) == Retirement::complete, "completed work can retire");
static_assert(classify(UINT64_MAX, 5, false) == Retirement::removed,
              "fence removal sentinel is not completion");
static_assert(classify(4, 5, true) == Retirement::removed, "confirmed removal permits cleanup");

// Keep the retirement decision in one place: CPU fakes inject failures into this
// same flow, while the public entry point below retains the D3D12 interface.
template <typename Operations>
inline void retire_impl(Operations &ops, UINT64 value) {
    HRESULT operation = ops.signal(value);
    const char *stage = "Signal";
    DWORD wait_result = WAIT_OBJECT_0;
    if (SUCCEEDED(operation) && ops.completed() < value) {
        stage = "SetEventOnCompletion";
        operation = ops.register_event(value);
        if (SUCCEEDED(operation)) {
            stage = "WaitForSingleObject";
            wait_result = ops.wait();
        }
    }
    const UINT64 completed = ops.completed();
    const HRESULT reason = ops.removal_reason();
    const auto state = classify(completed, value, FAILED(reason));
    if (state == Retirement::pending) {
        std::fprintf(stderr,
                     "FATAL: %s: hr=0x%08lX wait=0x%08lX completed=%llu target=%llu removal=0x%08lX; GPU "
                     "work may still be in flight\n",
                     stage, static_cast<unsigned long>(operation), static_cast<unsigned long>(wait_result),
                     static_cast<unsigned long long>(completed), static_cast<unsigned long long>(value),
                     static_cast<unsigned long>(reason));
        std::fflush(stderr);
        ExitProcess(EXIT_FAILURE);
    }
    if (state == Retirement::removed)
        throw std::runtime_error("D3D12 device removed during fence retirement");
    if (FAILED(operation) || wait_result != WAIT_OBJECT_0) {
        std::fprintf(stderr, "%s failed: hr=0x%08lX wait=0x%08lX; work completed\n", stage,
                     static_cast<unsigned long>(operation), static_cast<unsigned long>(wait_result));
        throw std::runtime_error("D3D12 fence operation failed");
    }
}
inline void retire(ID3D12CommandQueue *queue, ID3D12Fence *fence, ID3D12Device *device, HANDLE event,
                   UINT64 value) {
    struct Operations {
        ID3D12CommandQueue *queue;
        ID3D12Fence *fence;
        ID3D12Device *device;
        HANDLE event;
        HRESULT signal(UINT64 value) { return queue->Signal(fence, value); }
        UINT64 completed() { return fence->GetCompletedValue(); }
        HRESULT register_event(UINT64 value) { return fence->SetEventOnCompletion(value, event); }
        DWORD wait() { return WaitForSingleObject(event, 30000); }
        HRESULT removal_reason() { return device->GetDeviceRemovedReason(); }
    } ops{queue, fence, device, event};
    retire_impl(ops, value);
}
} // namespace native12

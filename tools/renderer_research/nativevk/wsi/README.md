# Native Vulkan Win32 WSI lifecycle (Phase 4B)

**Author — Claude Sonnet 5.5 (Claude Code)** · 13 December 2026

Diagnostic only. `vkwsi::Presenter` manages surface, swapchain, per-frame synchronization and resize/minimize/out-of-date recovery for one `HWND`. `vkwsi_test` drives it through a bounded, self-contained lifecycle with Khronos validation and synchronization validation. Nothing here is a renderer, and no timing or throughput claim follows from it.

## Files

| File | Role |
|---|---|
| `vkwsi.h`, `vkwsi.cpp` | The reusable class. Borrows `VkInstance/VkPhysicalDevice/VkDevice/VkQueue`; creates no windows, pumps no messages. Plain Vulkan C API, no `vulkan.hpp`. |
| `vkwsi_context.h`, `.cpp` | Test-only bootstrap: instance, validation + sync validation, debug messenger with error/warning counters, GPU pick. |
| `wsi_test.cpp` | The executable `vkwsi_test`. |
| `CMakeLists.txt` | Standalone project. Targets `vkwsi`, `vkwsi_context`, `vkwsi_test`. No `add_test`, so a stray `ctest` cannot open windows. |

## Build (offline, PowerShell 7, repository root)

```powershell
cmake -S tools/renderer_research/nativevk/wsi -B D:/Build/OGSR-vulkan-research/build-wsi -G "Visual Studio 18 2026" -A x64
cmake --build D:/Build/OGSR-vulkan-research/build-wsi --config Release
```

Needs Vulkan SDK 1.3+ (headers and `vulkan-1.lib`). No shaders, no `glslc`. Output: `D:/Build/OGSR-vulkan-research/build-wsi/Release/vkwsi_test.exe`. It built without warnings at `/W4`; it has not been run.

## Running

It opens windows and uses the GPU. Run it under the shared test lock after checking for existing test processes:

```powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "vulkan-research / vkwsi_test" -WaitSeconds 600 -Run {
  & D:/Build/OGSR-vulkan-research/build-wsi/Release/vkwsi_test.exe --log D:/Build/OGSR-vulkan-research/wsi-run.log
  if ($LASTEXITCODE) { throw "vkwsi_test failed ($LASTEXITCODE)" }
}
```

### CLI

| Option | Default | Meaning |
|---|---|---|
| `--frames N` | 60 | Frames in the steady phase (10..2000). |
| `--timeout-ms N` | 60000 | Soft deadline (5000..600000); a hard `TerminateProcess` follows 10 s later. |
| `--size WxH` | 640x360 | Initial client size (min 320x200). |
| `--present-mode M` | `fifo` | `fifo`, `mailbox`, `immediate`, `fifo-relaxed`. Unsupported modes fall back to FIFO (logged). |
| `--gpu N` | best | Physical device index; discrete preferred. |
| `--no-validation` | off | No layers. The final line says `(UNVALIDATED)`. |
| `--no-focus-phase` | off | Skip the second-window phase. |
| `--require-focus` | off | Fail if the main window never received `WM_ACTIVATE` inactive/active. Otherwise a refused foreground change only logs `WARN`. |
| `--require-ood` | off | Fail if the driver never reported a natural `VK_ERROR_OUT_OF_DATE_KHR`. |
| `--fault NAME` | none | Negative control, must exit 1: `bad-hwnd`, `window-lost`, `validation`. |
| `--log PATH` | none | Also write the log to PATH. |

Exit codes: 0 pass, 1 fail (check, validation error or warning, fault, exception), 2 usage, 3 environment unavailable (loader < 1.3, missing validation layer, no usable GPU), 4 hard watchdog.

## What a run does

Every phase draws a phase-colored background, a magenta border, red/green/blue/white corner squares and a moving white bar with `vkCmdClearAttachments` under dynamic rendering, so a human can see orientation and extent.

| Phase | Action | Evidence required |
|---|---|---|
| `error-create` | `create` with a null and a destroyed HWND. | Fatal `WindowLost`, nothing leaked, later calls propagate the error. |
| `steady` | N frames. | All presented; extent equals client rect; no recreation. |
| `resize` | `SetWindowPos` on five sizes, then 20 rapid sizes. | Frames presented at each size; swapchain extent equals the client rect; recreations counted; live swapchains <= 2. Natural OUT_OF_DATE and SUBOPTIMAL counts are logged as `EVIDENCE`. |
| `out-of-date` | Injected acquire and present OUT_OF_DATE. | Each counted once, one recreation each, frames recover, error is not latched. |
| `minimize/restore` | `SW_MINIMIZE`, 40 `beginFrame` calls, `SW_RESTORE`. | Every call returns `Minimized`, zero acquires and zero frames begun while iconic, `WM_SIZE(SIZE_MINIMIZED)` seen, rendering resumes at the client size. |
| `focus` | Own second window overlaps and takes foreground, then main regains it, then the peer is destroyed. | Frames keep presenting while unfocused and occluded and after refocus. Activation counts logged. |
| `retirement` | Five forced recreations, then three back-to-back. | One retired swapchain per recreation, reclaimed after `framesInFlight + 1` presents; created − destroyed == live. |
| `shutdown` | Destroy with a frame in flight, destroy again, re-create on the same HWND, 15 frames. | Idempotent destroy; `beginFrame` after destroy returns `Error`; re-creation works. |
| `window-lost` | `DestroyWindow` on the main window, then `beginFrame` twice. | Fatal `WindowLost`, identical latched error. |

After the Vulkan device is destroyed the test prints `VALIDATION errors=… warnings=…`, `CHECKS passed=… failed=…` and `RESULT PASS|FAIL`. Any validation error, or any warning of type VALIDATION, fails the run. Lines tagged `CHECK`, `EVIDENCE`, `STATS` and `PHASE` are the log evidence.

The test uses no `SendInput`, no hooks and no other process's windows. It only resizes, minimizes, restores and activates windows it created; the focus phase does take the foreground briefly (`--no-focus-phase` avoids that).

## Presenter contract (for game integration)

```cpp
vkwsi::CreateInfo ci;           // instance, physical, device, queue, queueFamily, hwnd
ci.queueMutex = &gameQueueMutex; // optional, if the host shares the queue
vkwsi::Presenter p;  p.create(ci);

vkwsi::Frame f;
vkwsi::Result r = p.beginFrame(f);   // Ok, Minimized, NotReady, or fatal
if (r.status == vkwsi::Status::Ok) {
    // f.cmd is recording; f.image is COLOR_ATTACHMENT_OPTIMAL (contents discarded)
    p.endFrame(f);                   // Ok, Suboptimal, OutOfDate (non-fatal) or fatal
}
```

- Status handling: `Ok`, `Suboptimal`, `OutOfDate`, `Minimized`, `NotReady` are routine. `WindowLost` and `Error` (`Result::fatal()`) latch: every later call returns the same `Result`, `lastError()` holds the text. `destroy()` always works.
- Resize is detected from `vkGetPhysicalDeviceSurfaceCapabilitiesKHR` each frame, not only from OUT_OF_DATE, so drivers that never return it still recreate.
- Synchronization: per-frame fence, command buffer and acquire semaphore; one render-finished semaphore per swapchain image; submit with `vkQueueSubmit2` and the acquire wait at `COLOR_ATTACHMENT_OUTPUT`.
- Retirement: the old swapchain becomes `oldSwapchain`, stays alive for `framesInFlight + 1` successful presents, then the queue is drained and it is destroyed. A second recreation in that window reclaims it at once.
- To adapt: replace the `Frame::cmd` ownership if the engine records into its own command buffers (use `image`, `view`, the acquire/render-finished semaphores and `imageIndex`), and pass the engine's device with `dynamicRendering` and `synchronization2` enabled (or port the two barriers and the render pass).

## Limitations

- Vulkan 1.3 only (dynamic rendering, synchronization2); no render-pass fallback.
- The swapchain image is always transitioned from `UNDEFINED`, so frame contents are never preserved.
- Retirement drains the queue (`vkQueueWaitIdle`) because presentation-engine completion cannot be observed without `VK_EXT_swapchain_maintenance1`, which is not used. On resize the host stalls once per recreation.
- No pixel readback: correct output is judged by validation, status/extent checks and a human looking at the window. The images are `COLOR_ATTACHMENT` only.
- Focus evidence depends on the OS granting `SetForegroundWindow`. Without `--require-focus` a refused change is a warning, not a failure.
- Natural OUT_OF_DATE may never occur on a given driver; the injected path covers the code, not the driver behavior. `--require-ood` makes it mandatory.
- Single window, single swapchain, single queue; HDR, exclusive fullscreen, multi-monitor moves, DPI changes and device loss recovery (the device is not rebuilt) are untested.
- See docs/renderer/vulkan/INTEGRATION.md for the FIFO failure and successful mailbox and AMD trials. The yard opts into a separate transfer-source readback path.

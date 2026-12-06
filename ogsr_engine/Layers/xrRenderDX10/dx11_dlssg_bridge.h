#pragma once

// D3D11 <-> D3D12 bridge for NVIDIA DLSS Frame Generation (NGX DLSSG) - v2 ("pacer v2")
//
// What changed against v1 (ping-pong + 0.96 pacer):
//  - 2x only (one generated frame per rendered frame); 3x/4x make no sense on a 120 Hz display.
//  - Two D3D12 queues: PRESENT queue (swapchain, ReShade, copies + Present) and WORK queue
//    (GPU waits for D3D11, DLSSG evaluation). A present can no longer get stuck behind the
//    evaluation of the next frame.
//  - One fence per signalling queue (D3D11, WORK, PRESENT) - values always grow monotonically.
//  - One clock: the pacer owns the timeline (generated frame, then the real frame half a period
//    later). The engine-side limiter (OnBeforeInputWait) starts each frame "just in time" against
//    that same timeline, so the base frame rate is r_dlssg_fps / 2 and mouse input is sampled late.
//  - ReShade ordering rule: the mid-frame ReShade pass of frame N runs only after the pacer has
//    submitted the last Present of frame N-1 (ReShade renders effects once per Present).
//  - Optional CSV timing log (r_dlssg_log 1) -> $logs$\dlssg_pacing.csv
//
// v3: D3D11 no longer waits for the DLSSG evaluation of frame N right after Present(N). The GPU
//     wait is deferred to BeforeBackbufferWrite(), called when frame N+1 first binds the base RT
//     (phase_pp), so the whole 3D scene of frame N+1 overlaps the evaluation of frame N.

#include <dxgi1_4.h>
#include <cstdint>
#include <cstdio>
#include <atomic>
#include "dlssg_ngx_wrapper.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Device5;
struct ID3D11DeviceContext4;
struct ID3D11Fence;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;
struct ID3D11UnorderedAccessView;
struct ID3D11ComputeShader;

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12CommandAllocator;
struct ID3D12GraphicsCommandList;
struct ID3D12Fence;
struct ID3D12Resource;

namespace reshade::api
{
struct effect_runtime;
}

class CDx11DlssGBridge
{
public:
    static constexpr UINT MAX_SWAPCHAIN_BUFFERS = DXGI_MAX_SWAP_CHAIN_BUFFERS;
    static constexpr UINT NUM_WORK_ALLOCATORS = 8;
    static constexpr UINT NUM_PRESENT_ALLOCATORS = 8;
    static constexpr UINT NUM_FG_SLOTS = 2; // frame N presented by the pacer while frame N+1 is rendered

    CDx11DlssGBridge() = default;
    ~CDx11DlssGBridge();

    CDx11DlssGBridge(const CDx11DlssGBridge&) = delete;
    CDx11DlssGBridge& operator=(const CDx11DlssGBridge&) = delete;

    bool InitDevice(IDXGIAdapter1* pAdapter, ID3D11Device* pDevice11, ID3D11DeviceContext* pImmCtx11);

    bool CreateSwapChain(
        IDXGIFactory2* pFactory2,
        HWND hWnd,
        const DXGI_SWAP_CHAIN_DESC1& baseDesc,
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC& fsDesc,
        IDXGISwapChain2** ppOutSwapChain,
        DXGI_SWAP_CHAIN_DESC* pOutChainDesc);

    bool IsActive() const { return m_bActive; }

    HRESULT AcquireBackBufferD3D11(ID3D11Texture2D** ppOutSurface);

    HRESULT ResizeBuffers(
        UINT width,
        UINT height,
        DXGI_SWAP_CHAIN_DESC* pInOutChainDesc);

    // Mid-frame ReShade HDR ITM pass + DLSSG.HUDLess capture
    void OnInitReShadeRuntime(reshade::api::effect_runtime* runtime);
    void OnDestroyReShadeRuntime(reshade::api::effect_runtime* runtime);
    void SetEffectsState(reshade::api::effect_runtime* runtime, bool state); // takes presentMutex
    bool RenderReShadeEffectsAndCaptureHudless(reshade::api::effect_runtime* runtime);

    // Per-frame 3D scene inputs from R4 main pass (Depth + Motion Vectors + Camera)
    bool CaptureSceneInputs(
        ID3D11Texture2D* pDepthTex11,
        ID3D11Texture2D* pVelocityTex11,
        const DlssGCameraData& camData);

    // Mode: 0 = Off, 1 = 2x (higher values are clamped to 2x)
    void SetFrameGenMode(uint32_t mode)
    {
        const uint32_t clamped = (mode > 1u) ? 1u : mode;
        if (m_fgMode != clamped)
        {
            m_fgMode = clamped;
            m_bRecreateFeatureRequested = true;
            m_bForceResetNextEval = true;
        }
    }
    uint32_t GetFrameGenMode() const { return m_fgMode; }
    uint32_t GetMaxFrameGenMode() const { return m_ngxDlssG.IsSupported() ? 1u : 0u; }
    bool IsFrameGenSupported() const { return m_ngxDlssG.IsSupported(); }
    void RequestHistoryReset() { m_bForceResetNextEval = true; }

    void OnBeforeInputWait();
    void OnFrameEndWait();
    void BeforeBackbufferWrite(); // render thread: deferred D3D11 wait for the previous DLSSG evaluation
    HRESULT Present(UINT syncInterval, UINT presentFlags);

    void WaitForGpuIdle();
    void PreSwapChainRelease();
    void Destroy();

    ID3D12Device* GetD3D12Device() const { return m_pDevice12; }
    ID3D12CommandQueue* GetD3D12Queue() const { return m_pPresentQueue12; }
    ID3D12Resource* GetHudlessResource12() const { return m_pDlssgHudless12; }
    bool WasHudlessCapturedThisFrame() const { return m_bHudlessCapturedThisFrame; }
    DXGI_FORMAT GetBackbufferFormat() const { return m_backbufferFormat; }
    UINT GetProxyWidth() const { return m_proxyWidth; }
    UINT GetProxyHeight() const { return m_proxyHeight; }

private:
    struct FgOutputSlot
    {
        ID3D12Resource* pInterp{};
        ID3D12Resource* pReal{};
        UINT64 presentDoneFenceValue{}; // PRESENT queue value after the last copy out of this slot
        bool inUseByPacer{};
    };

    struct PacerState;
    static void PacerThreadMain(CDx11DlssGBridge* self);

    void UpdateMonitorRefreshRate();
    void PrecisionWaitUntilQpc(HANDLE hTimer, HANDLE hWakeEvent, int64_t targetQpc) const;
    int64_t TargetFramePeriodQpc() const; // base (rendered) frame period from r_dlssg_fps

    bool InitDepthConvertShader();
    bool CreateSharedFence(ID3D12Fence** ppFence12, HANDLE* pHandle, ID3D11Fence** ppFence11);
    bool AcquireSwapChainBuffersAndCreateProxy();
    void ReleaseSwapChainBuffersAndProxy();
    bool EnsureSharedSceneBuffers(UINT renderW, UINT renderH, DXGI_FORMAT srcDepthFormat);
    void ReleaseSharedSceneBuffers();
    bool EnsureReShadeResources(reshade::api::effect_runtime* runtime);
    void ReleaseReShadeResources();

    UINT AcquireNextWorkAllocator();
    UINT AcquireNextPresentAllocator(); // caller holds presentMutex

    // Copy pSrcTex12 into the current swapchain buffer and Present (PRESENT queue).
    // Caller must hold m_pPacer->presentMutex. Returns PRESENT fence value signalled after the copy.
    HRESULT PresentTextureLocked(
        ID3D12Resource* pSrcTex12,
        UINT syncInterval,
        UINT presentFlags,
        bool suppressReShadeEffects,
        UINT64* pOutPresentFence);

    void DrainPendingPresents(bool expedite);
    void WaitCpuForFence(ID3D12Fence* pFence, UINT64 value, HANDLE hEvent, DWORD timeoutMs) const;

    void LogOpenIfNeeded();
    void LogClose();

    bool m_bActive{};
    bool m_bAllowTearing{};
    bool m_bTimerPeriodActive{};
    HWND m_hWnd{};
    UINT m_swapChainFlags{};
    UINT m_bufferCount{};
    UINT m_proxyWidth{};
    UINT m_proxyHeight{};
    DXGI_FORMAT m_backbufferFormat{DXGI_FORMAT_R8G8B8A8_UNORM};

    // ReShade HDR ITM state
    bool m_bHudlessCapturedThisFrame{};
    bool m_bReShadeRenderedThisFrame{};
    bool m_bReShadeResourcesValid{};
    reshade::api::effect_runtime* m_pActiveReShadeRuntime{};

    // DLSS-G state & per-frame scene data
    CNgxDlssGWrapper m_ngxDlssG{};
    uint32_t m_fgMode{1};
    bool m_bLastFrameUsedFg{};
    bool m_bSceneInputsValidThisFrame{};
    bool m_bForceResetNextEval{true};
    bool m_bRecreateFeatureRequested{true};
    uint32_t m_featureCreateFailures{};    // consecutive NGX feature creation failures
    int64_t m_nextFeatureRetryQpc{};    // no new creation attempt before this QPC time (backoff)
    uint32_t m_lastFeatDisplayW{};
    uint32_t m_lastFeatDisplayH{};
    uint32_t m_lastFeatRenderW{};
    uint32_t m_lastFeatRenderH{};
    DXGI_FORMAT m_lastFeatFormat{DXGI_FORMAT_UNKNOWN};
    uint64_t m_backbufferFrameId{};
    DlssGCameraData m_capturedCamera{};

    // Timing (main thread side); refresh is atomic: written at init/resize, read by the pacer thread
    std::atomic<UINT> m_monitorRefreshHz{120};
    int64_t m_qpcFreq{1};
    int64_t m_frameStartQpc{};       // QPC when the current frame started (input sampled right after)
    int64_t m_midFrameWaitQpc{};     // time spent waiting for the ReShade ordering rule in this frame
    uint64_t m_lastEnqueuedBatchId{};
    uint64_t m_batchCounter{};
    UINT64 m_lastEvalDoneFence{};
    UINT64 m_pendingD3D11WaitFence{}; // WORK fence value D3D11 still has to wait for (v3)
    HANDLE m_hMainWaitTimer{};
    HANDLE m_hWaitableLatencyObj{};
    PacerState* m_pPacer{};

    // Borrowed D3D11 pointers + D3D11.4 interfaces + Depth CS
    ID3D11Device* m_pDevice11{};
    ID3D11DeviceContext* m_pImmCtx11{};
    ID3D11Device5* m_pDevice11_5{};
    ID3D11DeviceContext4* m_pContext11_4{};
    ID3D11ComputeShader* m_pDepthConvertCS11{};

    // Shared scene buffers (RenderWidth x RenderHeight)
    UINT m_sharedRenderW{};
    UINT m_sharedRenderH{};
    DXGI_FORMAT m_depthInputFormat{DXGI_FORMAT_UNKNOWN};
    ID3D11Texture2D* m_pDepthInputCopy11{};
    ID3D11ShaderResourceView* m_pDepthInputSRV11{};
    ID3D11Texture2D* m_pDepthScratch11{};
    ID3D11UnorderedAccessView* m_pDepthScratchUAV11{};
    ID3D11Texture2D* m_pSharedDepth11{};
    ID3D12Resource* m_pSharedDepth12{};
    HANDLE m_hSharedDepth{};
    ID3D11Texture2D* m_pSharedMVecs11{};
    ID3D12Resource* m_pSharedMVecs12{};
    HANDLE m_hSharedMVecs{};

    // D3D12 device and the two queues
    ID3D12Device* m_pDevice12{};
    ID3D12CommandQueue* m_pPresentQueue12{}; // swapchain queue: ReShade pass, copies, Present
    ID3D12CommandQueue* m_pWorkQueue12{};    // waits for D3D11, DLSSG feature create/evaluate

    ID3D12CommandAllocator* m_workAllocators12[NUM_WORK_ALLOCATORS]{};
    UINT64 m_workAllocFenceValues[NUM_WORK_ALLOCATORS]{};
    UINT m_workAllocCursor{};
    ID3D12GraphicsCommandList* m_pWorkCmdList12{};

    ID3D12CommandAllocator* m_presentAllocators12[NUM_PRESENT_ALLOCATORS]{};
    UINT64 m_presentAllocFenceValues[NUM_PRESENT_ALLOCATORS]{};
    UINT m_presentAllocCursor{};
    ID3D12GraphicsCommandList* m_pPresentCmdList12{};

    IDXGISwapChain3* m_pSwapChain3{};
    ID3D12Resource* m_swapChainBuffers12[MAX_SWAPCHAIN_BUFFERS]{};

    // Display-sized shared backbuffer + double-buffered FG output slots
    ID3D11Texture2D* m_pSharedBackbuffer11{};
    ID3D12Resource* m_pSharedBackbuffer12{};
    HANDLE m_hSharedBackbuffer{};
    ID3D12Resource* m_pDlssgHudless12{};
    FgOutputSlot m_fgSlots[NUM_FG_SLOTS]{};
    UINT m_nextSlotIdx{};

    // Fences: one per signalling queue (all shared with D3D11)
    ID3D12Fence* m_pFence11To12_12{}; // signalled by D3D11, waited on by D3D12 queues
    ID3D11Fence* m_pFence11To12_11{};
    HANDLE m_hFence11To12{};
    UINT64 m_fence11Value{};

    ID3D12Fence* m_pWorkFence12{}; // signalled by WORK queue
    ID3D11Fence* m_pWorkFence11{};
    HANDLE m_hWorkFence{};
    UINT64 m_workFenceValue{};
    HANDLE m_hWorkFenceEventMain{};

    ID3D12Fence* m_pPresentFence12{}; // signalled by PRESENT queue (under presentMutex)
    ID3D11Fence* m_pPresentFence11{};
    HANDLE m_hPresentFence{};
    UINT64 m_presentFenceValue{};
    HANDLE m_hPresentFenceEventAlloc{};
    HANDLE m_hPresentFenceEventMain{};

    // CSV log (written by the pacer thread only)
    FILE* m_pLogFile{};
    int64_t m_logStartQpc{};
    uint32_t m_logLinesSinceFlush{};

    int64_t m_lastReShadeOrderWarnQpc{}; // rate limit (1/s) for the ReShade ordering timeout warning
};

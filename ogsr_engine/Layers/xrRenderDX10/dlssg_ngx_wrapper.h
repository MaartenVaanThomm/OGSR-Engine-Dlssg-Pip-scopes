#pragma once

#include <dxgi1_4.h>
#include <cstdint>

struct ID3D12Device;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;
struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;

struct DlssGCameraData
{
    float viewToClip[4][4]{};
    float clipToView[4][4]{};
    float clipToPrevClip[4][4]{};
    float prevClipToClip[4][4]{};

    float jitterOffset[2]{};
    float mvecScale[2]{-0.5f, 0.5f};
    float cameraPos[3]{};
    float cameraUp[3]{};
    float cameraRight[3]{};
    float cameraFwd[3]{};

    float cameraNear{0.1f};
    float cameraFar{1000.0f};
    float cameraFovRad{1.0f};
    float cameraAspect{1.7777778f};

    uint32_t renderWidth{};
    uint32_t renderHeight{};
    bool resetHistory{true};
    bool depthInverted{false};
    bool colorBuffersHdr{true};
};

class CNgxDlssGWrapper
{
public:
    CNgxDlssGWrapper() = default;
    ~CNgxDlssGWrapper();

    CNgxDlssGWrapper(const CNgxDlssGWrapper&) = delete;
    CNgxDlssGWrapper& operator=(const CNgxDlssGWrapper&) = delete;

    bool Initialize(ID3D12Device* pDevice12);
    void Shutdown();

    bool IsSupported() const { return m_bSupported; }
    bool IsFeatureCreated() const { return m_pHandle != nullptr; }
    uint32_t GetMaxMultiFrameCount() const { return m_maxMultiFrameCount; }

    bool EnsureFeature(
        ID3D12GraphicsCommandList* pOpenCmdList,
        uint32_t displayWidth,
        uint32_t displayHeight,
        uint32_t renderWidth,
        uint32_t renderHeight,
        DXGI_FORMAT backbufferFormat,
        uint32_t multiFrameCount,
        bool isHdr);

    void ReleaseFeature();

    bool EvaluateSingleFrame(
        ID3D12GraphicsCommandList* pOpenCmdList,
        ID3D12Resource* pBackbuffer,
        ID3D12Resource* pHudless,
        ID3D12Resource* pDepth,
        ID3D12Resource* pMVecs,
        ID3D12Resource* pOutputInterp,
        uint32_t multiFrameIndex,
        uint32_t multiFrameCount,
        uint64_t backbufferFrameId,
        const DlssGCameraData& cam);

private:
    ID3D12Device* m_pDevice12{};
    NVSDK_NGX_Parameter* m_pParams{};
    NVSDK_NGX_Handle* m_pHandle{};

    bool m_bInitialized{};
    bool m_bSupported{};
    uint32_t m_maxMultiFrameCount{1};

    uint32_t m_createdDisplayW{};
    uint32_t m_createdDisplayH{};
    uint32_t m_createdRenderW{};
    uint32_t m_createdRenderH{};
    DXGI_FORMAT m_createdFormat{DXGI_FORMAT_UNKNOWN};
    uint32_t m_createdMultiFrameCount{};
};
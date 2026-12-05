#include "stdafx.h"
#include "dlssg_ngx_wrapper.h"

#include <d3d12.h>
#include <cstring>
#include <algorithm>

#include <..\NVIDIA_DLSS\DLSS\include\nvsdk_ngx.h>
#include <..\NVIDIA_DLSS\DLSS\include\nvsdk_ngx_defs_dlssg.h>
#include <..\NVIDIA_DLSS\DLSS\include\nvsdk_ngx_params_dlssg.h>
#include <..\NVIDIA_DLSS\DLSS\include\nvsdk_ngx_helpers_dlssg.h>

#ifdef _DEBUG
#if _ITERATOR_DEBUG_LEVEL == 0
#pragma comment(lib, "nvsdk_ngx_s_dbg_iterator0")
#else
#pragma comment(lib, "nvsdk_ngx_s_dbg")
#endif
#else
#ifdef _DLL
#pragma comment(lib, "nvsdk_ngx_d")
#else
#pragma comment(lib, "nvsdk_ngx_s")
#endif
#endif

namespace
{
constexpr unsigned long long kOgsrNgxAppId = 20082024151405ull;

void SetIdentity4x4(float m[4][4])
{
    std::memset(m, 0, sizeof(float) * 16);
    m[0][0] = 1.0f;
    m[1][1] = 1.0f;
    m[2][2] = 1.0f;
    m[3][3] = 1.0f;
}
} // namespace

CNgxDlssGWrapper::~CNgxDlssGWrapper()
{
    Shutdown();
}

bool CNgxDlssGWrapper::Initialize(ID3D12Device* pDevice12)
{
    if (m_bInitialized)
        return m_bSupported;

    if (!pDevice12)
        return false;

    m_pDevice12 = pDevice12;

    NVSDK_NGX_Result res = NVSDK_NGX_D3D12_Init(kOgsrNgxAppId, L"", pDevice12);
    if (NVSDK_NGX_FAILED(res))
    {
        Msg("!![DLSS-G] NVSDK_NGX_D3D12_Init failed (0x%08X).", static_cast<unsigned int>(res));
        m_pDevice12 = nullptr;
        return false;
    }
    m_bInitialized = true;

    res = NVSDK_NGX_D3D12_GetCapabilityParameters(&m_pParams);
    if (NVSDK_NGX_FAILED(res) || !m_pParams)
    {
        Msg("!![DLSS-G] NVSDK_NGX_D3D12_GetCapabilityParameters failed (0x%08X).", static_cast<unsigned int>(res));
        Shutdown();
        return false;
    }

    int needsUpdatedDriver = 0;
    m_pParams->Get(NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &needsUpdatedDriver);
    if (needsUpdatedDriver)
    {
        Msg("!![DLSS-G] GPU driver update required for Frame Generation.");
    }

    int fgAvailable = 0;
    res = m_pParams->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &fgAvailable);
    if (NVSDK_NGX_FAILED(res) || fgAvailable == 0)
    {
        Msg("!![DLSS-G] Frame Generation not available on current setup (res=0x%08X, avail=%d).",
            static_cast<unsigned int>(res), fgAvailable);
        return false;
    }

    uint32_t maxMultiFrames = 1;
    if (NVSDK_NGX_SUCCEED(m_pParams->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &maxMultiFrames)) && maxMultiFrames >= 1)
    {
        m_maxMultiFrameCount = std::min<uint32_t>(maxMultiFrames, 3u);
    }
    else
    {
        m_maxMultiFrameCount = 1;
    }

    m_bSupported = true;
    Msg("* [DLSS-G] NGX D3D12 initialized. Max generated frames per real frame: %u (up to %ux mode).",
        m_maxMultiFrameCount, m_maxMultiFrameCount + 1u);
    return true;
}

bool CNgxDlssGWrapper::EnsureFeature(
    ID3D12GraphicsCommandList* pOpenCmdList,
    uint32_t displayWidth,
    uint32_t displayHeight,
    uint32_t renderWidth,
    uint32_t renderHeight,
    DXGI_FORMAT backbufferFormat,
    uint32_t multiFrameCount,
    bool isHdr)
{
    if (!m_bSupported || !m_pParams || !pOpenCmdList)
        return false;

    const uint32_t clampedMulti = std::clamp<uint32_t>(multiFrameCount, 1u, m_maxMultiFrameCount);

    if (m_pHandle &&
        m_createdDisplayW == displayWidth &&
        m_createdDisplayH == displayHeight &&
        m_createdRenderW == renderWidth &&
        m_createdRenderH == renderHeight &&
        m_createdFormat == backbufferFormat &&
        m_createdMultiFrameCount == clampedMulti)
    {
        return true;
    }

    ReleaseFeature();

    const uint32_t neverProvidedMask =
        NVSDK_NGX_DLSSG_ResourceFlags_UI |
        NVSDK_NGX_DLSSG_ResourceFlags_UIAlpha |
        NVSDK_NGX_DLSSG_ResourceFlags_BidirectionalDistortionField;

    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_Width, displayWidth);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_Height, displayHeight);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, clampedMulti);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, isHdr ? 1u : 0u);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, 0u);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_ResourceNeverProvided_Flags, neverProvidedMask);

    NVSDK_NGX_DLSSG_Create_Params createParams{};
    createParams.Width = displayWidth;
    createParams.Height = displayHeight;
    createParams.NativeBackbufferFormat = static_cast<unsigned int>(backbufferFormat);
    createParams.RenderWidth = renderWidth;
    createParams.RenderHeight = renderHeight;
    createParams.DynamicResolutionScaling = true;

    const NVSDK_NGX_Result res = NGX_D3D12_CREATE_DLSSG(
        pOpenCmdList, 1u, 1u, &m_pHandle, m_pParams, &createParams);

    if (NVSDK_NGX_FAILED(res) || !m_pHandle)
    {
        Msg("!![DLSS-G] NGX_D3D12_CREATE_DLSSG failed (0x%08X) [%ux%u, render %ux%u, fmt=%d, mult=%ux].",
            static_cast<unsigned int>(res), displayWidth, displayHeight, renderWidth, renderHeight,
            static_cast<int>(backbufferFormat), clampedMulti + 1u);
        m_pHandle = nullptr;
        return false;
    }

    m_createdDisplayW = displayWidth;
    m_createdDisplayH = displayHeight;
    m_createdRenderW = renderWidth;
    m_createdRenderH = renderHeight;
    m_createdFormat = backbufferFormat;
    m_createdMultiFrameCount = clampedMulti;

    Msg("* [DLSS-G] Created Feature: Display=%ux%u, Render=%ux%u, Format=%d, Mode=%ux.",
        displayWidth, displayHeight, renderWidth, renderHeight, static_cast<int>(backbufferFormat), clampedMulti + 1u);
    return true;
}

bool CNgxDlssGWrapper::EvaluateSingleFrame(
    ID3D12GraphicsCommandList* pOpenCmdList,
    ID3D12Resource* pBackbuffer,
    ID3D12Resource* pHudless,
    ID3D12Resource* pDepth,
    ID3D12Resource* pMVecs,
    ID3D12Resource* pOutputInterp,
    uint32_t multiFrameIndex,
    uint32_t multiFrameCount,
    uint64_t backbufferFrameId,
    const DlssGCameraData& cam)
{
    if (!m_pHandle || !m_pParams || !pOpenCmdList || !pBackbuffer || !pDepth || !pMVecs || !pOutputInterp)
        return false;

    const uint32_t clampedCount = std::clamp<uint32_t>(multiFrameCount, 1u, m_maxMultiFrameCount);
    const uint32_t clampedIndex = std::clamp<uint32_t>(multiFrameIndex, 1u, clampedCount);

    NVSDK_NGX_Parameter_SetULL(m_pParams, NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, backbufferFrameId);
    NVSDK_NGX_Parameter_SetUI(m_pParams, NVSDK_NGX_DLSSG_Parameter_MvecJittered, 0u);

    NVSDK_NGX_D3D12_DLSSG_Eval_Params evalParams{};
    evalParams.pBackbuffer = pBackbuffer;
    evalParams.pDepth = pDepth;
    evalParams.pMVecs = pMVecs;
    evalParams.pHudless = pHudless;
    evalParams.pUI = nullptr;
    evalParams.pUIAlpha = nullptr;
    evalParams.pBidirectionalDistortionField = nullptr;
    evalParams.pOutputInterpFrame = pOutputInterp;
    evalParams.pOutputRealFrame = nullptr;
    evalParams.pOutputDisableInterpolation = nullptr;

    NVSDK_NGX_DLSSG_Opt_Eval_Params opt{};
    opt.multiFrameCount = clampedCount;
    opt.multiFrameIndex = clampedIndex;

    std::memcpy(opt.cameraViewToClip, cam.viewToClip, sizeof(opt.cameraViewToClip));
    std::memcpy(opt.clipToCameraView, cam.clipToView, sizeof(opt.clipToCameraView));
    SetIdentity4x4(opt.clipToLensClip);
    std::memcpy(opt.clipToPrevClip, cam.clipToPrevClip, sizeof(opt.clipToPrevClip));
    std::memcpy(opt.prevClipToClip, cam.prevClipToClip, sizeof(opt.prevClipToClip));

    opt.jitterOffset[0] = cam.jitterOffset[0];
    opt.jitterOffset[1] = cam.jitterOffset[1];
    opt.mvecScale[0] = cam.mvecScale[0];
    opt.mvecScale[1] = cam.mvecScale[1];
    opt.cameraPinholeOffset[0] = 0.0f;
    opt.cameraPinholeOffset[1] = 0.0f;

    std::memcpy(opt.cameraPos, cam.cameraPos, sizeof(opt.cameraPos));
    std::memcpy(opt.cameraUp, cam.cameraUp, sizeof(opt.cameraUp));
    std::memcpy(opt.cameraRight, cam.cameraRight, sizeof(opt.cameraRight));
    std::memcpy(opt.cameraFwd, cam.cameraFwd, sizeof(opt.cameraFwd));

    opt.cameraNear = cam.cameraNear;
    opt.cameraFar = cam.cameraFar;
    opt.cameraFOV = cam.cameraFovRad;
    opt.cameraAspectRatio = cam.cameraAspect;

    opt.colorBuffersHDR = cam.colorBuffersHdr;
    opt.depthInverted = cam.depthInverted;
    opt.cameraMotionIncluded = true;
    opt.reset = cam.resetHistory;
    opt.automodeOverrideReset = false;
    opt.notRenderingGameFrames = false;
    opt.orthoProjection = false;

    opt.motionVectorsInvalidValue = 0.0f;
    opt.motionVectorsDilated = false;
    opt.menuDetectionEnabled = true;

    opt.mvecsSubrectBase = {0u, 0u};
    opt.mvecsSubrectSize = {cam.renderWidth, cam.renderHeight};
    opt.depthSubrectBase = {0u, 0u};
    opt.depthSubrectSize = {cam.renderWidth, cam.renderHeight};

    opt.hudLessSubrectBase = {0u, 0u};
    opt.hudLessSubrectSize = {pHudless ? m_createdDisplayW : 0u, pHudless ? m_createdDisplayH : 0u};
    opt.backbufferSubrectBase = {0u, 0u};
    opt.backbufferSubrectSize = {m_createdDisplayW, m_createdDisplayH};
    opt.outputInterpSubrectBase = {0u, 0u};
    opt.outputInterpSubrectSize = {m_createdDisplayW, m_createdDisplayH};

    const NVSDK_NGX_Result res = NGX_D3D12_EVALUATE_DLSSG(
        pOpenCmdList, m_pHandle, m_pParams, &evalParams, &opt);

    if (NVSDK_NGX_FAILED(res))
    {
        Msg("!![DLSS-G] NGX_D3D12_EVALUATE_DLSSG(idx=%u/%u) failed (0x%08X).",
            clampedIndex, clampedCount, static_cast<unsigned int>(res));
        return false;
    }

    return true;
}

void CNgxDlssGWrapper::ReleaseFeature()
{
    if (m_pHandle)
    {
        NVSDK_NGX_D3D12_ReleaseFeature(m_pHandle);
        m_pHandle = nullptr;
    }
    m_createdDisplayW = 0;
    m_createdDisplayH = 0;
    m_createdRenderW = 0;
    m_createdRenderH = 0;
    m_createdFormat = DXGI_FORMAT_UNKNOWN;
    m_createdMultiFrameCount = 0;
}

void CNgxDlssGWrapper::Shutdown()
{
    ReleaseFeature();

    if (m_pParams)
    {
        NVSDK_NGX_D3D12_DestroyParameters(m_pParams);
        m_pParams = nullptr;
    }

    if (m_bInitialized)
    {
        NVSDK_NGX_D3D12_Shutdown1(m_pDevice12);
        m_bInitialized = false;
    }

    m_bSupported = false;
    m_pDevice12 = nullptr;
}
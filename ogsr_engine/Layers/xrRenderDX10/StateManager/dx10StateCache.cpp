#include "stdafx.h"
#include "dx10StateCache.h"
#include "../../../Include/r5_audit.h"

dx10StateCache<ID3DRasterizerState, D3D_RASTERIZER_DESC> RSManager;
dx10StateCache<ID3DDepthStencilState, D3D_DEPTH_STENCIL_DESC> DSSManager;
dx10StateCache<ID3DBlendState, D3D_BLEND_DESC> BSManager;

template <class IDeviceState, class StateDecs>
dx10StateCache<IDeviceState, StateDecs>::dx10StateCache()
{
    constexpr size_t iMasRSStates = 10;
    m_StateArray.reserve(iMasRSStates);
}

template <class IDeviceState, class StateDecs>
dx10StateCache<IDeviceState, StateDecs>::~dx10StateCache()
{
    ClearStateArray();
    //	VERIFY(m_StateArray.empty());
}

template <class IDeviceState, class StateDecs>
void dx10StateCache<IDeviceState, StateDecs>::ClearStateArray()
{
    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        _RELEASE(m_StateArray[i].m_pState);
    }

    m_StateArray.clear();
}

template <>
void dx10StateCache<ID3DRasterizerState, D3D_RASTERIZER_DESC>::CreateState(const D3D_RASTERIZER_DESC& desc, ID3DRasterizerState** ppIState)
{
    if (HW.nativeOnly)
    {
        r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, "legacy_state");
        FATAL("R5 native-only: unsupported D3D11 rasterizer state");
    }
    CHK_DX(HW.pDevice->CreateRasterizerState(&desc, ppIState));

    //	TODO: DX10: Remove this.
#ifdef DEBUG
    Msg("ID3DRasterizerState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void dx10StateCache<ID3DDepthStencilState, D3D_DEPTH_STENCIL_DESC>::CreateState(const D3D_DEPTH_STENCIL_DESC& desc, ID3DDepthStencilState** ppIState)
{
    if (HW.nativeOnly)
    {
        r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, "legacy_state");
        FATAL("R5 native-only: unsupported D3D11 depth state");
    }
    CHK_DX(HW.pDevice->CreateDepthStencilState(&desc, ppIState));

    //	TODO: DX10: Remove this.
#ifdef DEBUG
    Msg("ID3DDepthStencilState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void dx10StateCache<ID3DBlendState, D3D_BLEND_DESC>::CreateState(const D3D_BLEND_DESC& desc, ID3DBlendState** ppIState)
{
    if (HW.nativeOnly)
    {
        r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, "legacy_state");
        FATAL("R5 native-only: unsupported D3D11 blend state");
    }
    CHK_DX(HW.pDevice->CreateBlendState(&desc, ppIState));

    //	TODO: DX10: Remove this.
#ifdef DEBUG
    Msg("ID3DBlendState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

#pragma once
// Fixed-function state capture for the deferred static sun shadow replay (Phase 3.2).
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5), 13 December 2026.
//
// Include after stdafx.h (needs CBackend, HW). Header only, no vcxproj change.
// Call from CBackend::Render AFTER StateManager.Apply(); it also works before Apply
// because pending descriptor edits are resolved on a copy.
//
// Sources (all read from the CBackend that records the draw, never from the immediate context):
//   raster, depth, blend : dx10StateManager::GetEffective*Desc (cached descs / bound state objects)
//   stencil              : dx10StateManager::GetStencilRef()
//   mask                 : dx10StateManager::GetSampleMask()
//   factor               : always 0,0,0,0 (Apply() passes a constexpr zero factor; nothing is cached)
//   viewport : value passed to CBackend::SetViewport. Only unscissored sun draws are supported.
#include <cstring>

namespace r4shadow {

struct State {
    D3D11_RASTERIZER_DESC raster;
    D3D11_DEPTH_STENCIL_DESC depth;
    UINT stencil;
    D3D11_BLEND_DESC blend;
    FLOAT factor[4];
    UINT mask;
    D3D11_VIEWPORT viewport;
    D3D11_RECT scissor;
};


inline bool readState(CBackend& cmd, State& out) {
    std::memset(&out, 0, sizeof(out));
    cmd.StateManager.GetEffectiveRasterizerDesc(out.raster);
    cmd.StateManager.GetEffectiveDepthStencilDesc(out.depth);
    cmd.StateManager.GetEffectiveBlendDesc(out.blend);
    out.stencil = cmd.StateManager.GetStencilRef();
    out.mask = cmd.StateManager.GetSampleMask();
    dx10StateManager::GetBlendFactor(out.factor);

    out.viewport = cmd.recordedViewport;
    return !out.raster.ScissorEnable && out.viewport.Width > 0 && out.viewport.Height > 0;
}
}

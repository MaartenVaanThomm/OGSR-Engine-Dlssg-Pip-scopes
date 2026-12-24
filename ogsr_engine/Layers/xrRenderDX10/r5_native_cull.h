#pragma once
// Cull state of the opaque scene G-buffer draws.
//
// R4 draws static, tree, rigid and skinned geometry with the pass rasterizer
// state, which is back-face culling (dx10StateUtils::ResetDescription; no
// G-buffer blender sets D3DRS_CULLMODE; render_item does not flip it for
// mirrored transforms). Drawing both faces lets the back face of coincident
// two-sided triangles win the depth test and write flipped normals.
//
// The native-only renderer follows R4. The hybrid renderer keeps the previous
// two-sided state so its M1 baseline output does not change.
//
// Grass (R4 culls nothing, DetailManager) and sky keep their own state.

#include <d3d12.h>

#include "../../Include/r5_audit.h"

namespace r5 {

inline D3D12_CULL_MODE sceneCullMode()
{
    return r5_audit::nativeOnlyRequested() ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
}

} // namespace r5

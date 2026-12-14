#pragma once

// N6.1 independent R4 control observer for the rigid issue row (-r4_rigid).
// Ported from DX12 N6 M1 06b78850d (Muse Spark 1.3) and adapted to the Vulkan
// native branch: the view bracket and the per-leaf bracket are driven by the
// R4 dynamic render graph (r__dsgraph_render.cpp), the CBackend tap reports the
// actual indexed range and the applied world matrix, and the closed view is
// handed to cordon_rigid.h as ordered 26-word key rows instead of being logged
// here, because the Vulkan route selects structurally (before shader
// selection) and the check is therefore "every really issued call equals a
// selected draw", not "both streams are identical".
//
// Only exact -r4_rigid runs observe; every other configuration is a silent
// no-op with no new work. A failure closes to a LEVELRIGIDISSUE error row, never
// to a silent wrong hash. Rows follow the DX12 key layout: ordinal, object,
// lifetime, model low/high, child, bone, first index, index count, vertex
// bound, then the 16 world floats as bits.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026,
// porting Muse Spark 1.3's DX12 interface.
#include <array>
#include <cstdint>
#include <vector>

class IRenderable;
class dxRender_Visual;

namespace r4rigid {
using Row = std::array<std::uint32_t, 26>;

// One closed view. `failed` carries a short token and no rows are trusted.
struct Observation {
    std::uint32_t dev = 0;
    bool pip = false;
    bool failed = false;
    const char* why = nullptr;
    std::vector<Row> rows;
};

// View bracket on the immediate context thread. dev is Device.dwFrame, pip is
// m_bRenderingPipScope.
void begin(std::uint32_t dev, bool pip);
// Narrow bracket around one pass0 item.pVisual->Render call, control only.
void leaf(IRenderable* object, dxRender_Visual* visual);
void endLeaf();
void end();
// Immediate-context CBackend tap, called after state is applied and before the
// actual indexed issuance (world is xforms.m_w, 16 floats), plus a confirmation
// immediately after each real draw. Non-indexed draws confirm through
// submitted() with no indexed() call.
void indexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world);
void submitted();
// Moves the last closed view out when it belongs to `dev`; false when no
// observation exists for that device frame.
bool take(std::uint32_t dev, Observation& out);
} // namespace r4rigid

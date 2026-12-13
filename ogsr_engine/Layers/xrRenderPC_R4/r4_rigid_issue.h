#pragma once

// N6 M1 G-owned: independent R4 control observer hooks for the rigid issue
// row. D (producer) calls begin/leaf/endLeaf/end from the R4 control path
// only; G taps CBackend itself for the actual indexed range, world matrix,
// and submission confirmation, and resolves object identity independently.
// Only exact -level_rigid runs observe; every other configuration is a
// silent no-op with no new work. Failures close to a LEVELRIGIDISSUE error
// row, never to silent wrong hashes.
// Implementation: Muse Spark 1.3.
#include <cstdint>

class IRenderable;
class dxRender_Visual;

namespace r4rigid {
// View bracket on the immediate context thread. dev is Device.dwFrame,
// pip is m_bRenderingPipScope.
void begin(std::uint32_t dev, bool pip);
// Narrow bracket around one pass0 item.pVisual->Render call, control only.
void leaf(IRenderable* object, dxRender_Visual* visual);
void endLeaf();
void end();
// Immediate-context CBackend tap, called after state is applied and before
// the actual indexed issuance (world is xforms.m_w, 16 floats), plus a
// confirmation immediately after each real draw. Non-indexed draws confirm
// through submitted() with no indexed() call.
void indexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world);
void submitted();
} // namespace r4rigid

#pragma once

// N6 M1 G-owned: independent R4 control observer hooks for the rigid issue
// row. D (producer) calls begin/leaf/endLeaf/end from the R4 control path
// only; G taps CBackend itself for the actual indexed range, world matrix,
// and submission confirmation, and resolves object identity independently.
// Only exact -level_rigid runs observe; every other configuration is a
// silent no-op with no new work. Failures close to a LEVELRIGIDISSUE error
// row, never to silent wrong hashes.
// N6 M2 G-owned: the same brackets carry the multi-bone skin observer.
// Active only on the exact -level_skin switch on top of the valid -level_rigid
// pairing. leaf() also accepts RM_SKINNING_1B..4B parts (identity via D's
// CSkeletonX::skinInfluences()/skinBones() plus rigidChild()); the actual CPU
// palette rows are captured by skinPalette() from CSkeletonX::_Render
// immediately after its successful fill_array, before flushing, on the
// immediate context only - never a mapped-upload read. endLeaf() hashes the
// frozen skin key (ordinal, object, lifetime, modelLo, modelHi, child, first,
// count, vertices, influences, boneCount, world[16], current palette) over one
// FNV-1a/64 stream across the ordered rows; end() emits one LEVELSKINISSUE
// <dev> <pip|main> <selected> <keyDigest16> row per view, error row on
// failure, and nothing at all without the skin switch (never on native).
// Implementation: Muse Spark 1.3.
#include <cstdint>

class IRenderable;
class dxRender_Visual;

// N6 M3 F-owned: independent R4 control observer for the first-person hands
// issue row. D brackets actual HUD hand draws with begin/leaf/endLeaf/end on
// the R4 control path only (main view, inside CHUDTransformHelper, after
// r4rigid::end and r4draw::endGraph); this TU feeds it from the existing
// r4rigid::indexed/submitted/skinPalette backend taps into a session separate
// from the rigid/skin world sessions, using the real fill_array palette only.
// Identity (arm slot 1/2, pair lifetime) is resolved here from G's
// levelHandSlot on the leaf's CKinematics parent, never from the producer.
// Only the exact -level_hands switch observes; every other configuration is
// a silent no-op. Failures close to a LEVELHANDSISSUE error row, never to a
// silent wrong hash.
// Implementation: Muse Spark 1.3.
namespace r4hands {
// View bracket on the immediate context thread. dev is Device.dwFrame. D
// calls begin inside an active CHUDTransformHelper(true, true) scope, so the
// projection snapshot below is the real HUD transform; main view only, never
// PiP. Logs one LEVELHANDSISSUE row at end, even for an empty bracket.
void begin(unsigned dev);
// Narrow bracket around one hand part's item.pVisual->Render, control only.
void leaf(dxRender_Visual* visual);
void endLeaf();
void end();
} // namespace r4hands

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
// N6 M2 G: immediate-context palette capture from CSkeletonX::_Render,
// called once per skin leaf immediately after its successful fill_array and
// before any flush. Copies boneCount*12 floats from each array (the actual
// CPU rows, never a mapped-upload read); calls outside an open skin leaf are
// silent no-ops. Over-128 bone counts are rejected, never truncated.
void skinPalette(const float* current, const float* previous, unsigned boneCount);
} // namespace r4rigid

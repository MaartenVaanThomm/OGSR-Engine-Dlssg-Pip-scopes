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
//
// N6.2 (Claude Sonnet 5.5, porting Muse Spark 1.3's DX12 N6 M2 070a99a90
// observer): the same brackets also observe the multi-bone skin leaves of the
// exact -r4_skin run (identity from CSkeletonX::skinInfluences()/skinBones() and
// rigidChild(), the actual indexed range, the actual world matrix and the
// actual CPU palette rows that CSkeletonX::_Render has just filled for the real
// send, captured by skinPalette() before any flush and never read back from a
// mapped upload). Every closed view carries one IssueRow per observed skin call
// in the order R4 really issued them; cordon_skin.h verifies that list against
// the selected stream and hashes it as issued (LEVELSKINISSUE). Without -r4_skin
// nothing new runs and the rigid rows stay exactly as before.
//
// N6.3 (Claude Sonnet 5.5, porting Muse Spark 1.3's DX12 N6 M3 observer, r4hands):
// the first-person hand pass of the exact -level_hands -r4_skin -r4_rigid_control
// run has its own bracket. The producer (cordon_hands.h, driven by the HUD
// traversal in r__dsgraph_render.cpp) opens a view inside the HUD transform scope
// with r4hands::begin (which snapshots the real Device.mFullTransform, i.e. the
// HUD transform, bit for bit), brackets each accepted hand leaf's real
// item.pVisual->Render with leaf/endLeaf and closes the view with end(). The
// backend taps above (indexed/submitted/skinPalette) forward to this separate
// session first, so one actual call feeds exactly one session. Identity is
// resolved here independently, from the leaf's own CKinematics parent through
// levelHandSlot. Without -level_hands nothing new runs.
#include <array>
#include <cstdint>
#include <vector>

#include "../../Include/vk_skin.h"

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
    std::vector<vk_skin::IssueRow> skinRows; // N6.2, only with -r4_skin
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
// N6.2: immediate-context palette capture from CSkeletonX::_Render, called once
// per skin leaf immediately after its successful fill_array and before any
// flush. Copies boneCount*12 floats from each array (the actual CPU rows, never
// a mapped-upload read). Calls outside an open skin leaf are silent no-ops;
// over-128 bone counts and mismatches fail the view, never truncate.
void skinPalette(const float* current, const float* previous, unsigned boneCount);
// Moves the last closed view out when it belongs to `dev`; false when no
// observation exists for that device frame.
bool take(std::uint32_t dev, Observation& out);
} // namespace r4rigid

namespace r4hands {
// One closed hand view. `failed` carries a short token and no rows are trusted.
// `projection` is the IEEE bit pattern of the HUD transform seen at begin().
struct Observation {
    std::uint32_t dev = 0;
    bool failed = false;
    const char* why = nullptr;
    std::vector<vk_skin::IssueRow> rows;
    std::uint32_t projection[16] = {};
};

// View bracket on the immediate context thread, called inside the active
// CHUDTransformHelper(true, true) scope (so Device.mFullTransform is the HUD
// transform). Silent no-op unless the exact matched hands control is running.
void begin(std::uint32_t dev);
// One hand leaf: brackets the real item.pVisual->Render.
void leaf(dxRender_Visual* visual);
void endLeaf();
void end();
// Backend taps, forwarded from the r4rigid taps (same call sites, same
// arguments); silent no-ops outside an open hand leaf.
void noteIndexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world);
void noteSubmitted();
void notePalette(const float* current, const float* previous, unsigned boneCount);
// Moves the last closed view out when it belongs to `dev`; false when no
// observation exists for that device frame.
bool take(std::uint32_t dev, Observation& out);
} // namespace r4hands

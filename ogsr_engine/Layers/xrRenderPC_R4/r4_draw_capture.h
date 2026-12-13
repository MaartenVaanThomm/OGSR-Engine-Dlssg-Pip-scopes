#pragma once

// Default off; -r4_draw_capture is an exact, whitespace-delimited switch and
// conflicts with -r4_capture. One pair is captured starting at the 60th PiP
// invocation, or with -r4_stationary at seg:still plus -r4_draw_offset N
// (default 64; decimal 64..319, exactly one occurrence). An invalid offset or
// offset without both switches reports R4DRAW error draw_offset. PiP then main
// in the same frame, static graph then dynamic graph
// in each view. Draw and leaf hooks outside those graphs are ignored.
// All calls except shutdown are on the immediate-context thread.
// begin/finish bracket each view; graph/endGraph bracket each graph; leaf and
// endLeaf bracket a visual/pass. Each actual draw calls submitted once and also
// indexed or nonIndexed once inside its graph (either order). Draws without a
// leaf are recorded as fallback. endFrame closes the frame and exports the pair;
// cancel, an incomplete frame, invalid nesting, count mismatch or capacity
// overflow invalidates it. shutdown resets the one-shot capture and counter.
// Only static normal leaves with non-instanced indexed draws and complete data
// are eligible. Supported topologies are D3D primitive values 1 through 5.
// With exact -r4_bounds (only with -r4_draw_capture -r4_stationary -r4_snapshot),
// each eligible record also carries the immediate static normal leaf's world-space
// visibility AABB, emitted as R4BOX immediately before its R4DRAW draw. Invalid
// or missing bounds fail closed to fallback. When -r4_bounds is absent there is
// no behavior change beyond one boolean check per static item/leaf/record.
// Pointers are opaque identity tokens, never dereferenced or exported. They must
// remain unique for their logical identity within the captured frame; no pointer
// stability or ID correspondence across frames is assumed. IDs are local to the
// capture. Pipeline identity is conservative (pass, pass index, topology, layout).
// With exact -r4_level_inventory (requires capture, stationary, snapshot) a separate
// LEVELINV block follows the R4DRAW block; see r4_level_inventory.h. A DYNINV block
// with per-submission identity for actual dynamic draws follows that; see
// r4_dynamic_inventory.h. Not otherwise active.
// N4 M3 foliage: with exact -level_foliage (requires the M2 -level_surface
// -level_materials pairing) the -level_live_control observer also watches the
// static graph's instanced tree draws: indexed captures pending evidence
// outside every leaf, submitted confirms the draw issued, and treePostRender
// consumes both right after the actual cmd_list.Render call, immediate
// context only. Each observed foliage static graph emits one LEVELTREEISSUE
// row (error row on any failure); see r4_live_issue.h. Other modes untouched.
// Implementation: OpenAI gpt-6.1-terra (Codex); inventory: Claude Sonnet 5.5;
// dynamic identity: Muse Spark 1.3; foliage issue observation: GLM 5.3 Flash (Z.ai).
#include <string>
#include "../../Include/level_view.h"
#include "r4_level_inventory.h"
#include "r4_dynamic_inventory.h"
struct FloraVertData; // global engine instance payload; first 16 floats observed

namespace r4draw {
bool selected(unsigned frame);
bool snapshotEnabled();
bool levelInventory(); // exact -r4_level_inventory with capture, stationary and snapshot
void levelSelect(const r4level::Selection& s); // immediate context only
unsigned objectId(const void* visual);
void begin(unsigned frame, bool pip);
void graph(bool dynamic);
void endGraph();
void leaf(const void* visual, const void* pass, unsigned passIndex, bool normal);
void leafBounds(float minX, float minY, float minZ, float maxX, float maxY, float maxZ);
bool boundsEnabled();
void endLeaf();
void dynamicLeaf(const r4dyninv::Begin& b); // narrow dynamic bracket; no-op unless capturing with -r4_level_inventory
void endDynamicLeaf();
// N4 M3 foliage: consume the instanced indexed()+submitted() evidence for the
// tree draw FTreeVisual::DoRenderInstanced just issued; immediate context
// only, no-op in every other mode. Copies the first 16 floats per instance
// from the same source the draw memcpys (never the mapped upload buffer).
void treePostRender(unsigned contextId, const void* visual, unsigned type, unsigned shaderId,
    const level_geometry::GeometryRef& geom, const level_geometry::Selection& sel,
    const void* vb, const void* ib, unsigned stride, unsigned countV, unsigned baseV,
    unsigned startI, unsigned pc, const FloraVertData* const* instances, unsigned instanceCount);
// True only while the foliage issue observer is inside an observed static graph;
// lets FTreeVisual gate the call-site treeSelection and payload work.
bool treeIssueActive();
void submitted();
bool indexed(const void* vb, const void* ib, const void* layout, unsigned stride, unsigned topology,
    unsigned baseV, unsigned startI, unsigned indexCount, bool instanced, unsigned instances = 0);
void attach(unsigned handle);
bool freezeCandidate(unsigned& frame, unsigned& ordinal, bool& eligible);
void armSource(unsigned frame);
bool sourceCandidate(unsigned& frame, unsigned topology, unsigned count, unsigned start, unsigned base, unsigned instances);
void disarmSource();
void beginLens(unsigned frame);
void endLens();
bool lensActive();
bool lensCandidate(unsigned& frame, unsigned& ordinal);
void armLight(bool immediate);
bool lightCandidate(unsigned& frame, unsigned topology, unsigned count, unsigned start, unsigned base, unsigned instances);
void disarmLight();
void nonIndexed();
void finish();
void cancel();
bool freezePipView();
void endFrame(unsigned frame);
void endFrameComplete(bool castersOk);
void shutdown();
bool collectStaticLevelView(bool pip, level_view::View& outView, unsigned& outSourceCount,
    level_view::ExclusionCounts& outStats, std::string& outError);
}

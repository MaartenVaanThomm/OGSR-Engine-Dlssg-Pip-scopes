#pragma once

// Independent read-only observer for the exact -level_live_control diagnostic
// (N3 control worker; requires -level_catalog; R4-only by inclusion site). It
// watches the existing r4draw hooks (begin/graph/leaf/indexed/submitted/
// endLeaf/endGraph/cancel) that the immediate context already issues outside
// every N0 active gate; the owning r4_draw_capture.cpp taps them before those
// gates, so observation works without any capture, replay or one-shot flag and
// never touches N0 state, the live producer, or submissions.
//
// Scope: the static graph of each real R4 view (graph(false)..endGraph on the
// immediate context, PHASE_NORMAL normal set; no dynamic, no shadow, no
// deferred contexts). Two evidence digests per static graph, emitted once via
// the owning translation unit after endGraph:
//   - selected: catalog-verified type 0, pass 0, default/ shader, normal set,
//     non-progressive full-range draws. FNV1a64 (standard offset
//     14695981039346656037, prime 1099511628211, level_catalog::Fnv1a64) over
//     the concatenation of 10 uint32 little-endian words per selected draw in
//     submission order: ordinal visual material vb ib stride baseVertex
//     vertexCount firstIndex indexCount — the dense N3 word schema, ordinals
//     starting at 0 among selected draws of this graph.
//   - progressive: catalog-verified type 2, pass 0, normal set slide-window
//     draws, all materials. FNV1a64 over 6 uint32 LE words per actual call in
//     submission order: visual material vb ib startIndex indexCount, with the
//     window (offset, num_tris*3) required to exist in the catalog visual's
//     normal windows at startIndex - iBase.
//
// Verification per evidence draw (fail closed, first error wins): visual
// pointer -> stable visual chunk index through a caller-built map of the
// level's visuals chunk (build once per level, invalidate on unload); catalog
// entry, type and shader presence; actual VB/IB pointers against the container
// slots named by the catalog ids (Evidence interface); actual stride against
// the catalog layout; actual baseV/startI/indexCount against the catalog
// normal ref (type 0 full range: equality; type 2: matching slide window and
// baseV == vBase). Zero-triangle calls are observed honestly: a type 0 draw
// with indexCount == 0 still verifies and hashes its actual zero counts, and a
// progressive window with num_tris == 0 still matches and hashes. A type 0
// pass 0 default/ leaf or a type 2 pass 0 leaf that ends without any indexed
// call is missing evidence and fails the graph.
//
// N4 M2 surface mode (-level_surface with -level_materials and live_control):
// when the caller activates setSurface, the selected digest extends to type 0
// all materials and adds each actual nonempty type 2 call as a full 10-word
// row using the vertex count every window sharing the drawn span agrees on
// (level_live::windowVertsForSpan, the same rule the producer selects with);
// zero-triangle calls stay progressive-only. The progressive digest keeps all
// calls including empty windows, exactly as in N3. A surface request without
// an active surface catalog fails every static graph with
// level_surface_not_ready instead of silently reporting the N3 scope.
//
// M2 surface cordon: in surface mode a type 0 leaf whose catalog shader has
// the exact "flora\\leaf_wave/" prefix and whose catalog normal VB carries the
// one known incompatible layout (the 32-byte static block with Color4x8
// COLOR0 at 24 and Short2 TEXCOORD0 at 28, none of the v_tree instance rows
// COLOR1..3) is excluded from the selected scope and must produce no indexed
// call - stock R4 cannot build its input layout and returns before drawing.
// The conflict is identified structurally here, never through the producer:
// ending without an indexed call is expected (no error, no digest row, no
// LEVELMISSED), while any indexed call fails the graph with
// unexpected_indexed_tree_layout. Every leaf without the proven conflict
// keeps the missing-call failure unchanged; N3 (non-surface) behavior is
// untouched.
//
// N4 M3 foliage issue observation (-level_foliage live_control only): the
// static-graph instanced tree draws carry no leaf bracket, so the selected /
// progressive machinery above never sees them. They are observed instead by
// matching taps on the existing r4draw hooks: the instanced indexed() call
// inside CBackend::Render stashes one pending evidence record (topology, ib,
// layout identity, baseV, startI, indexCount, instance count) only outside
// every leaf (non-leaf), and the following submitted() call in the same
// Render confirms the draw actually issued. The pending record is consumed by
// the post-Render hook in FTreeVisual::DoRenderInstanced (immediate context
// only), which verifies the actual call arguments (vb/ib identity, the real
// 32-byte stream-0 stride, countV/baseV/startI/PC, instance count) against
// the visual's treeSelection, the catalog normal reference and slide windows,
// and captures the instance payload from the same FloraVertData source the
// draw memcpys (never the write-only mapped upload buffer). cmd_list.Render
// can return before issuing on a bad input layout; a consume without
// confirmed evidence (tree_missing_evidence / tree_unconfirmed_evidence) or a
// stash that is never consumed (tree_dangling_evidence) fails the graph
// instead of counting a skipped call. Recorded batches hash with the shared
// level_foliage::hash (uint32 LE ordinal, lod bit pattern, instance count,
// then the 16 uint32 LE float bits per instance) over ordinals that are dense
// positions in the surface-extended selected list, exactly like the producer's
// view.trees, and each recorded draw also interleaves one 10-word row (dense
// ordinal, visual, material, vb, ib, stride, baseVertex, vertexCount,
// firstIndex, indexCount) into the existing selected digest at its actual
// call position. Zero-triangle windows are verified, counted in zeroTriangles
// and excluded from both digests, matching the producer's skip. The M2
// surface cordon for the incompatible non-instanced flora leaf layout on
// MT_NORMAL is untouched: those leaves still draw nothing and stay outside
// this path (they render non-instanced inside leaf brackets). endGraph emits
// one independent TreeReport per observed foliage static graph (formatted as
// LEVELTREEISSUE by the owning translation unit), failure rows included; no
// tree observation runs in any other mode.
//
// Reporting is data only: endGraph()/cancel() hand a Report to the caller,
// which formats LEVELISSUE lines (lowercase 16-hex digests, canonical decimal,
// no addresses ever). Errors are reported as LEVELISSUE error with a fixed
// reason token and the counts observed before the error. A
// leaf_without_indexed error additionally carries a Missed snapshot of the
// leaf's catalog ids and catalog normal ref, taken read-only from the leaf
// state when the error is raised, so the caller can log which observed leaf
// issued no indexed call. Any pointer is an opaque identity token: never
// dereferenced, never exported.
//
// This header is engine-independent (standard library + level_catalog.h) so
// the digest and verification logic can be exercised by standalone CPU checks.
// Implementation: GLM 5.3 Flash (Z.ai).

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../Include/level_catalog.h"
#include "../../Include/level_foliage.h"
#include "../../Include/level_live.h"

namespace r4live {

// Container pointer evidence, resolved by the owning translation unit from the
// live buffer containers; standalone checks provide their own table. An id
// with no slot or a different pointer returns false.
struct Evidence {
    virtual bool normalVbMatches(uint32_t id, const void* ptr) const = 0;
    virtual bool normalIbMatches(uint32_t id, const void* ptr) const = 0;
    virtual ~Evidence() = default;
};

// Catalog-id context for one leaf_without_indexed failure: which observed
// leaf produced no indexed call and the catalog normal ref of the draw it
// was expected to issue. Ids only, no pointers.
struct Missed {
    bool valid = false;
    uint32_t visual = 0;
    uint32_t type = 0;
    uint32_t shader = 0;
    uint32_t vb = 0;
    uint32_t ib = 0;
    uint32_t base = 0;
    uint32_t first = 0;
    uint32_t count = 0;
};

// One finished static graph. valid=false: nothing to report. error=true: the
// graph failed closed; digest fields are meaningless; reason is a fixed token.
struct Report {
    bool valid = false;
    bool error = false;
    bool pip = false;
    uint32_t dev = 0;
    const char* reason = nullptr;
    uint32_t selected = 0;
    uint32_t progressive = 0;
    uint32_t submitted = 0;
    uint64_t digest = 0;
    uint64_t progressiveDigest = 0;
    Missed missed;
};

// One finished foliage static graph, independent of Report. error=true: the
// graph failed closed; digest fields are meaningless; reason is a fixed
// token. batches/instances/digest cover the recorded tree batches exactly as
// the producer's LEVELTREE row does (level_foliage::hash / count semantics),
// zeroTriangles counts verified zero-triangle windows that produced no batch.
struct TreeReport {
    bool valid = false;
    bool error = false;
    bool pip = false;
    uint32_t dev = 0;
    const char* reason = nullptr;
    uint32_t batches = 0;
    uint32_t instances = 0;
    uint32_t zeroTriangles = 0;
    uint64_t digest = 0;
};

enum class Kind : uint8_t { Idle, Selected, Progressive, TreeExcluded };

class Observer {
public:
    void setEvidence(const Evidence* evidence) { evidence_ = evidence; }
    void setEnabled(bool on) { enabled_ = on; }
    bool enabled() const { return enabled_; }
    // Surface mode: active extends the selected scope; a request without an
    // active surface catalog fails every static graph loudly.
    void setSurface(bool on) { surface_ = on; }
    void setSurfaceRequired(bool on) { surfaceRequired_ = on; }
    // Foliage mode: enables the independent instanced-tree issue observation.
    // Read per frame like setSurface; a foliage request without the catalog
    // foliage flag simply keeps the observer off (the producer fails the view
    // loudly on its own side).
    void setFoliage(bool on) { foliage_ = on; }
    // True while the static graph of an enabled foliage observation is open;
    // the owning translation unit gates its post-Render payload copy on this.
    bool treeObserving() const { return enabled_ && foliage_ && inGraph_ && graphStatic_; }

    // Instanced indexed() tap, wired from the same r4draw hook the legacy
    // capture uses. Captures one pending evidence record for an instanced draw
    // outside every leaf (tree draws carry no leaf bracket); the stale CBackend
    // stream-0 vb/stride members are deliberately not captured - the forced
    // two-stream tree binding never updates them, so buffer identity and the
    // real stride are verified from the visual's actual binding at consume
    // time instead. A second stash before the pending one is consumed is
    // dangling evidence and fails the graph.
    void treeIndexed(const void* /*vb*/, const void* ib, unsigned /*stride*/, unsigned topology,
        unsigned baseV, unsigned startI, unsigned indexCount, unsigned instances) {
        if (!treeObserving() || inLeaf_) return;
        if (error_) return;
        if (treePendingValid_) { fail("tree_dangling_evidence"); return; }
        treePendingValid_ = true;
        treePendingConfirmed_ = false;
        treePendingIb_ = ib;
        treePendingTopology_ = topology;
        treePendingBaseV_ = baseV;
        treePendingStartI_ = startI;
        treePendingIndexCount_ = indexCount;
        treePendingInstances_ = instances;
    }

    // submitted() tap: confirms the pending evidence's draw actually issued
    // (cmd_list.Render returns without issuing on a bad input layout, before
    // both taps, so missing evidence at consume time means a skipped call).
    void treeSubmitted() {
        if (!treeObserving()) return;
        if (treePendingValid_) treePendingConfirmed_ = true;
    }

    // Fail the observed graph from the caller (null instance pointers found
    // while copying the payload). No-op unless observing.
    void treeFail(const char* reason) {
        if (!treeObserving()) return;
        fail(reason);
    }

    // Post-Render consumption from FTreeVisual::DoRenderInstanced, immediate
    // context only (the caller checks the context id). Consumes the pending
    // evidence unconditionally, then verifies the actual call against the
    // visual identity, catalog and selected window; on success appends the
    // batch, interleaves the 10-word selected row and advances the dense
    // ordinal. instance payloads are the first 16 FloraVertData floats copied
    // by the caller from the same source the draw memcpys.
    void treeConsume(const void* visual, uint32_t type, uint32_t shaderId,
        const level_geometry::GeometryRef& geom, const level_geometry::Selection& sel,
        const void* vb, const void* ib, unsigned stride, unsigned countV, unsigned baseV,
        unsigned startI, unsigned pc, const level_view::TreeInstance* instances,
        unsigned instanceCount) {
        if (!treeObserving()) return;
        if (!treePendingValid_) { fail("tree_missing_evidence"); return; }
        const bool confirmed = treePendingConfirmed_;
        const void* pendingIb = treePendingIb_;
        const unsigned pendingTopology = treePendingTopology_;
        const unsigned pendingBaseV = treePendingBaseV_;
        const unsigned pendingStartI = treePendingStartI_;
        const unsigned pendingIndexCount = treePendingIndexCount_;
        const unsigned pendingInstances = treePendingInstances_;
        treePendingValid_ = false;
        treePendingConfirmed_ = false;
        if (error_) return;
        if (!confirmed) { fail("tree_unconfirmed_evidence"); return; }
        if (pendingTopology != 4u) { fail("unsupported_topology"); return; }
        if (pendingInstances != instanceCount) { fail("tree_instance_count_mismatch"); return; }
        if (static_cast<uint64_t>(pendingIndexCount) != static_cast<uint64_t>(pc) * 3u) {
            fail("tree_index_count_mismatch");
            return;
        }
        if (pendingBaseV != baseV || pendingStartI != startI) { fail("tree_draw_args_mismatch"); return; }
        if (pendingIb != ib) { fail("tree_ib_pointer_mismatch"); return; }
        if (!visual) { fail("null_visual"); return; }
        if (instanceCount == 0) { fail("empty_tree_batch"); return; }
        if (!instances) { fail("null_tree_instance"); return; }
        const auto it = visuals_.find(visual);
        if (it == visuals_.end()) { fail("visual_not_in_map"); return; }
        const uint32_t leafIndex = it->second;
        const level_catalog::Catalog& cat = level_catalog::instance();
        if (!cat.ready) { fail("catalog_not_ready"); return; }
        const level_catalog::VisualEntry* entry = cat.findVisual(leafIndex);
        if (!entry) { fail("visual_not_in_catalog"); return; }
        if (entry->type != type || entry->shaderId != shaderId) { fail("visual_meta_mismatch"); return; }
        if (entry->type != level_foliage::kTreeTypeST && entry->type != level_foliage::kTreeTypePM) {
            fail("not_tree_visual");
            return;
        }
        if (!cat.getShader(entry->shaderId)) { fail("shader_not_in_catalog"); return; }
        const level_geometry::GeometryRef& ref = entry->normal.ref;
        if (!ref.valid) { fail("invalid_normal_geometry_ref"); return; }
        if (ref.vbId == level_geometry::unknown || ref.ibId == level_geometry::unknown ||
            ref.vCount == 0) { fail("incomplete_geometry_ids_or_verts"); return; }
        if (!level_view::geometryRefsMatch(ref, geom)) { fail("tree_geom_mismatch"); return; }
        const level_catalog::VertexBufferMeta* vbMeta = cat.getVertexBuffer(false, ref.vbId);
        if (!vbMeta) { fail("vb_not_in_catalog"); return; }
        if (stride != level_foliage::kTreeVertexStride ||
            vbMeta->layout.stride != level_foliage::kTreeVertexStride) {
            fail("vb_stride_mismatch");
            return;
        }
        const uint64_t refEndVertex = static_cast<uint64_t>(ref.vBase) + ref.vCount;
        if (refEndVertex > vbMeta->layout.vertexCount ||
            static_cast<uint64_t>(vbMeta->layout.vertexCount) * vbMeta->layout.stride > vbMeta->byteSize) {
            fail("vb_vertex_bounds_exceeded");
            return;
        }
        const level_catalog::IndexBufferMeta* ibMeta = cat.getIndexBuffer(false, ref.ibId);
        if (!ibMeta) { fail("ib_not_in_catalog"); return; }
        if (static_cast<uint64_t>(ibMeta->indexCount) * 2u > ibMeta->byteSize) {
            fail("ib_index_bounds_exceeded");
            return;
        }
        if (!sel.valid || sel.set != level_geometry::GeomSet::normal) { fail("tree_selection_invalid"); return; }
        uint32_t expectedVerts = 0;
        uint32_t expectedStartI = 0;
        uint32_t expectedIndexCount = 0;
        int32_t lod = level_foliage::kNoWindowLod;
        bool zeroTriangles = false;
        if (entry->type == level_foliage::kTreeTypePM) {
            if (ref.lodCount == 0) { fail("tree_without_windows"); return; }
            if (sel.lodCount != ref.lodCount) { fail("tree_lod_count_mismatch"); return; }
            if (sel.lodId < 0 || static_cast<uint32_t>(sel.lodId) >= ref.lodCount) {
                fail("tree_lod_out_of_range");
                return;
            }
            uint32_t winCount = 0;
            const level_catalog::SlideWindow* windows = cat.getWindows(entry->normal, winCount);
            if (!windows || winCount != ref.lodCount) { fail("windows_missing"); return; }
            const level_catalog::SlideWindow& window = windows[static_cast<uint32_t>(sel.lodId)];
            if (sel.windowOffset != window.offset || sel.windowVerts != window.num_verts ||
                sel.windowTris != window.num_tris) { fail("tree_window_mismatch"); return; }
            if (static_cast<uint64_t>(window.num_verts) > ref.vCount) {
                fail("tree_window_verts_out_of_range");
                return;
            }
            const uint64_t windowEnd =
                static_cast<uint64_t>(window.offset) + static_cast<uint64_t>(window.num_tris) * 3u;
            if (windowEnd > ref.iCount ||
                static_cast<uint64_t>(ref.iBase) + windowEnd > static_cast<uint64_t>(ibMeta->indexCount)) {
                fail("ib_index_bounds_exceeded");
                return;
            }
            if (window.num_tris == 0) zeroTriangles = true;
            lod = sel.lodId;
            expectedVerts = window.num_verts;
            expectedStartI = ref.iBase + window.offset;
            expectedIndexCount = static_cast<uint32_t>(window.num_tris) * 3u;
        } else {
            if (sel.lodId != -1 || sel.lodCount != 0 || sel.windowOffset != 0 || sel.windowVerts != 0 ||
                sel.windowTris != 0) { fail("tree_st_selection_invalid"); return; }
            if (ref.lodCount != 0) { fail("unexpected_lod_count_on_st"); return; }
            if (ref.iCount == 0) zeroTriangles = true;
            lod = level_foliage::kNoWindowLod;
            expectedVerts = ref.vCount;
            expectedStartI = ref.iBase;
            expectedIndexCount = ref.iCount;
            if (static_cast<uint64_t>(ref.iBase) + ref.iCount > static_cast<uint64_t>(ibMeta->indexCount)) {
                fail("ib_index_bounds_exceeded");
                return;
            }
        }
        if (countV != expectedVerts || startI != expectedStartI ||
            pendingIndexCount != expectedIndexCount) { fail("tree_window_range_mismatch"); return; }
        if (!evidence_ || !evidence_->normalVbMatches(ref.vbId, vb)) { fail("vb_pointer_mismatch"); return; }
        if (!evidence_->normalIbMatches(ref.ibId, ib)) { fail("ib_pointer_mismatch"); return; }
        if (zeroTriangles) {
            // Verified zero-triangle window: counted, no batch, no digest row,
            // exactly like the producer's zero-triangle skip.
            ++treeZeroTriangles_;
            return;
        }
        if (treeInstanceCount_ && instanceCount > UINT32_MAX - treeInstanceCount_) {
            fail("tree_instance_overflow");
            return;
        }
        for (unsigned i = 0; i < instanceCount; ++i) {
            for (unsigned f = 0; f < level_foliage::kInstanceFloats; ++f) {
                if (!std::isfinite(instances[i].data[f])) { fail("tree_instance_not_finite"); return; }
            }
        }
        level_view::TreeBatch batch{};
        batch.ordinal = selectedCount_;
        batch.lod = lod;
        batch.instances.assign(instances, instances + instanceCount);
        treeBatches_.push_back(std::move(batch));
        treeInstanceCount_ += instanceCount;
        // Interleaved 10-word row in the existing selected digest at the
        // actual call position; the dense ordinal continues across surface
        // rows and tree rows like the producer's draw list.
        digest_.updateU32(selectedCount_);   // ordinal, dense among selected
        digest_.updateU32(leafIndex);        // visual
        digest_.updateU32(entry->shaderId);  // material
        digest_.updateU32(ref.vbId);         // vb
        digest_.updateU32(ref.ibId);         // ib
        digest_.updateU32(stride);           // actual 32-byte stream-0 stride
        digest_.updateU32(ref.vBase);        // baseVertex
        digest_.updateU32(countV);           // vertexCount, actual window
        digest_.updateU32(startI);           // firstIndex, actual call
        digest_.updateU32(pendingIndexCount);
        ++selectedCount_;
    }

    // Emits at most one pending foliage report from a malformed or finished
    // static graph. Returns false if none.
    bool takePendingTree(TreeReport& out) {
        if (!pendingTreeValid_) return false;
        pendingTreeValid_ = false;
        out = pendingTree_;
        return true;
    }

    void beginFrame(uint32_t dev, bool pip) {
        if (!enabled_) return;
        discardPending();
        discardPendingTree();
        if (inGraph_) {
            fail("interrupted_view");
            if (graphStatic_) closeTreeGraph();
            stashPending();
            closeGraph();
        }
        inLeaf_ = false;
        leafKind_ = Kind::Idle;
        inView_ = true;
        dev_ = dev;
        pip_ = pip;
    }

    // Opens a scope. dynamic=true scopes are ignored except for nesting
    // checks; dynamic=false opens the observed static graph.
    void graph(bool dynamic) {
        if (!enabled_) return;
        discardPending();
        discardPendingTree();
        if (inGraph_) {
            fail("interrupted_graph");
            if (graphStatic_) closeTreeGraph();
            stashPending();
            closeGraph();
        }
        inGraph_ = true;
        graphStatic_ = !dynamic;
        if (!graphStatic_) return;
        submittedCount_ = 0;
        selectedCount_ = 0;
        progressiveCount_ = 0;
        digest_.reset();
        progressiveDigest_.reset();
        missed_ = Missed{};
        error_ = nullptr;
        inLeaf_ = false;
        leafKind_ = Kind::Idle;
        resetTreeGraphState();
        if (surfaceRequired_ && !surface_) fail("level_surface_not_ready");
    }

    void leaf(const void* visual, unsigned passIndex, bool normal) {
        if (!enabled_ || !inGraph_ || !graphStatic_) return;
        inLeaf_ = true;
        leafVisual_ = visual;
        leafNormal_ = normal;
        leafGotIndexed_ = false;
        leafKind_ = Kind::Idle;
        if (error_) return;
        if (passIndex != 0) return;
        resolveLeaf();
    }

    void indexed(const void* vb, const void* ib, unsigned stride, unsigned topology,
        unsigned baseV, unsigned startI, unsigned indexCount, bool instanced) {
        if (!enabled_ || !inGraph_ || !graphStatic_ || !inLeaf_) return;
        leafGotIndexed_ = true;
        if (error_ || leafKind_ == Kind::Idle) return;
        // M2 surface cordon: an excluded tree-layout leaf must never draw.
        if (leafKind_ == Kind::TreeExcluded) { fail("unexpected_indexed_tree_layout"); return; }
        if (topology != 4u) { fail("unsupported_topology"); return; }
        if (instanced) { fail("instanced_draw"); return; }
        if (leafKind_ == Kind::Selected) verifySelected(vb, ib, stride, baseV, startI, indexCount);
        else verifyProgressive(vb, ib, stride, baseV, startI, indexCount);
    }

    void submitted() {
        if (!enabled_ || !inGraph_ || !graphStatic_) return;
        ++submittedCount_;
    }

    void endLeaf() {
        if (!enabled_ || !inGraph_ || !graphStatic_ || !inLeaf_) return;
        // The surface cordon leaf is expected to end without a call; every
        // leaf in the selected scope still fails closed here.
        if (!error_ && leafKind_ != Kind::Idle && leafKind_ != Kind::TreeExcluded && !leafGotIndexed_) {
            fail("leaf_without_indexed");
            // Snapshot the leaf's catalog context read-only while it is still
            // open; leafKind_ != Idle guarantees the catalog entry resolved.
            const level_catalog::VisualEntry* entry = leafEntry();
            if (entry) {
                const level_geometry::GeometryRef& ref = entry->normal.ref;
                missed_.valid = true;
                missed_.visual = leafIndex_;
                missed_.type = entry->type;
                missed_.shader = entry->shaderId;
                missed_.vb = ref.vbId;
                missed_.ib = ref.ibId;
                missed_.base = ref.vBase;
                missed_.first = ref.iBase;
                missed_.count = ref.iCount;
            }
        }
        inLeaf_ = false;
        leafKind_ = Kind::Idle;
    }

    // Closes the current scope. Closing the static graph produces its report;
    // closing a dynamic scope produces nothing.
    Report endGraph() {
        if (!enabled_) return Report{};
        discardPending();
        discardPendingTree();
        if (!inGraph_) return Report{};
        if (!graphStatic_) {
            closeGraph();
            return Report{};
        }
        closeTreeGraph();
        Report r = makeReport();
        closeGraph();
        return r;
    }

    // Cancels the view. An open static graph is incomplete evidence and is
    // reported as an error; a cancelled view without an open graph reports
    // nothing.
    Report cancel() {
        if (!enabled_) return Report{};
        discardPending();
        discardPendingTree();
        if (!inView_ && !inGraph_) return Report{};
        Report r{};
        if (inGraph_) {
            fail("cancelled");
            if (graphStatic_) closeTreeGraph();
            r = makeReport();
            r.valid = true;
        }
        resetView();
        return r;
    }

    // Caller-built pointer -> visual chunk index map (build once per level).
    void addVisual(const void* ptr, uint32_t index) {
        if (!enabled_ || !ptr) return;
        if (visuals_.size() >= kMaxVisuals) return;
        visuals_[ptr] = index;
    }

    // Level unload: forget the map and any in-flight view silently.
    void unload() {
        visuals_.clear();
        resetView();
        inView_ = false;
        resetTreeGraphState();
        pendingTreeValid_ = false;
    }

    // Emits at most one pending report from a malformed session (nesting
    // violations that cannot reach a normal endGraph). Returns false if none.
    bool takePending(Report& out) {
        if (!pendingValid_) return false;
        pendingValid_ = false;
        out = pending_;
        return true;
    }

private:
    static constexpr size_t kMaxVisuals = 262144;

    void discardPending() {
        Report unused;
        takePending(unused);
    }
    void discardPendingTree() {
        TreeReport unused;
        takePendingTree(unused);
    }
    // Closes the tree observation of one static graph: unconsumed pending
    // evidence is dangling and fails the graph; the finished state is
    // snapshotted as the pending foliage report (only in foliage mode, so no
    // tree row is ever emitted for other modes).
    void closeTreeGraph() {
        if (!foliage_) {
            resetTreeGraphState();
            return;
        }
        if (treePendingValid_) fail("tree_dangling_evidence");
        treePendingValid_ = false;
        treePendingConfirmed_ = false;
        pendingTree_ = treeReportState();
        pendingTreeValid_ = true;
        resetTreeGraphState();
    }
    void resetTreeGraphState() {
        treePendingValid_ = false;
        treePendingConfirmed_ = false;
        treeBatches_.clear();
        treeInstanceCount_ = 0;
        treeZeroTriangles_ = 0;
    }
    TreeReport treeReportState() const {
        TreeReport r;
        r.valid = true;
        r.error = error_ != nullptr;
        r.pip = pip_;
        r.dev = dev_;
        r.reason = error_;
        r.batches = static_cast<uint32_t>(treeBatches_.size());
        r.instances = treeInstanceCount_;
        r.zeroTriangles = treeZeroTriangles_;
        r.digest = level_foliage::hash(treeBatches_);
        return r;
    }
    void stashPending() {
        pending_ = makeReport();
        pendingValid_ = true;
    }
    void closeGraph() {
        inGraph_ = false;
        graphStatic_ = false;
        inLeaf_ = false;
        leafKind_ = Kind::Idle;
    }
    void resetView() {
        closeGraph();
        inView_ = false;
    }
    Report makeReport() const {
        Report r;
        r.valid = true;
        r.error = error_ != nullptr;
        r.pip = pip_;
        r.dev = dev_;
        r.reason = error_;
        r.selected = selectedCount_;
        r.progressive = progressiveCount_;
        r.submitted = submittedCount_;
        r.digest = digest_.state;
        r.progressiveDigest = progressiveDigest_.state;
        r.missed = missed_;
        return r;
    }

    void fail(const char* reason) {
        if (!error_) error_ = reason;
    }

    const level_catalog::VisualEntry* leafEntry() const {
        const level_catalog::Catalog& cat = level_catalog::instance();
        if (!cat.ready || leafIndex_ >= cat.visuals.size()) return nullptr;
        return &cat.visuals[leafIndex_];
    }

    void resolveLeaf() {
        const auto it = visuals_.find(leafVisual_);
        if (it == visuals_.end()) { fail("visual_not_in_map"); return; }
        leafIndex_ = it->second;
        const level_catalog::Catalog& cat = level_catalog::instance();
        if (!cat.ready) { fail("catalog_not_ready"); return; }
        const level_catalog::VisualEntry* entry = leafEntry();
        if (!entry) { fail("visual_not_in_catalog"); return; }
        if (entry->type == 0u) {
            if (!leafNormal_) { fail("type_disagreement"); return; }
            const std::string* name = cat.getShader(entry->shaderId);
            if (!name) { fail("shader_not_in_catalog"); return; }
            // Surface mode selects every material; N3 keeps the default/ family.
            if (!surface_ && name->compare(0, 8, "default/") != 0) return; // not default/: excluded
            // M2 surface cordon, identified locally from the catalog: a
            // leaf_wave leaf on the known incompatible tree layout cannot
            // build the v_tree input layout in stock R4 and must produce no
            // indexed call. The leaf leaves the selected scope but stays
            // watched: ending without a call is expected (never
            // leaf_without_indexed, never a digest row), any indexed call
            // fails with unexpected_indexed_tree_layout. Leaves without the
            // proven conflict keep every check below unchanged.
            if (surface_ && isTreeWaveShader(*name)) {
                const level_geometry::GeometryRef& cordonRef = entry->normal.ref;
                const level_catalog::VertexBufferMeta* cordonVb =
                    (cordonRef.valid && cordonRef.vbId != level_geometry::unknown)
                        ? cat.getVertexBuffer(false, cordonRef.vbId)
                        : nullptr;
                if (cordonVb && isKnownTreeWaveConflictLayout(cordonVb->layout)) {
                    leafKind_ = Kind::TreeExcluded;
                    return;
                }
            }
            const level_geometry::GeometryRef& ref = entry->normal.ref;
            if (!ref.valid) { fail("invalid_normal_geometry_ref"); return; }
            if (ref.lodCount != 0) { fail("unexpected_lod_count_on_non_lod"); return; }
            if (ref.vbId == level_geometry::unknown || ref.ibId == level_geometry::unknown ||
                ref.vCount == 0) { fail("incomplete_geometry_ids_or_verts"); return; }
            leafKind_ = Kind::Selected;
            return;
        }
        if (entry->type == 2u) {
            if (leafNormal_) { fail("type_disagreement"); return; }
            if (!cat.getShader(entry->shaderId)) { fail("shader_not_in_catalog"); return; }
            const level_geometry::GeometryRef& ref = entry->normal.ref;
            if (!ref.valid) { fail("invalid_normal_geometry_ref"); return; }
            if (ref.lodCount == 0) { fail("progressive_without_windows"); return; }
            leafKind_ = Kind::Progressive;
            return;
        }
        // Other visual types are out of observed scope (counted via submitted only).
    }

    static bool hasPositionFloat3Stream0Offset0(const level_geometry::VertexLayout& layout) {
        if (layout.truncated || layout.elementCount > level_geometry::maxElements) return false;
        for (uint32_t i = 0; i < layout.elementCount; ++i) {
            const level_geometry::Element& e = layout.elements[i];
            if (e.stream == 0 && e.offset == 0 && e.type == level_geometry::Float3 &&
                e.usage == level_geometry::Position && e.usageIndex == 0 && e.method == 0) return true;
        }
        return false;
    }

    // Exact case-sensitive catalog prefix of the tree-family flora shaders
    // whose vertex signature (v_tree) reads per-instance tree rows.
    static bool isTreeWaveShader(const std::string& name) {
        constexpr char kPrefix[] = "flora\\leaf_wave/";
        return name.compare(0, sizeof(kPrefix) - 1, kPrefix) == 0;
    }

    // The one known incompatible layout, matched structurally: the 32-byte
    // non-instanced static vertex block with Color4x8 COLOR0 at 24 and
    // Short2 TEXCOORD0 at 28, and none of the per-instance tree rows the
    // v_tree signature reads (Color usage indices 1..3). Truncated or
    // oversized element tables never match. Identified locally from the
    // catalog; never derived from the producer.
    static bool isKnownTreeWaveConflictLayout(const level_geometry::VertexLayout& layout) {
        if (layout.truncated || layout.elementCount > level_geometry::maxElements) return false;
        if (layout.stride != 32u) return false;
        bool color0 = false, shortUv = false;
        for (uint32_t i = 0; i < layout.elementCount; ++i) {
            const level_geometry::Element& e = layout.elements[i];
            if (e.usage == level_geometry::Color && e.usageIndex >= 1u && e.usageIndex <= 3u) return false;
            if (e.type == level_geometry::Color4x8 && e.usage == level_geometry::Color &&
                e.usageIndex == 0u && e.offset == 24u) color0 = true;
            if (e.type == level_geometry::Short2 && e.usage == level_geometry::TexCoord &&
                e.usageIndex == 0u && e.offset == 28u) shortUv = true;
        }
        return color0 && shortUv;
    }

    void verifySelected(const void* vb, const void* ib, unsigned stride,
        unsigned baseV, unsigned startI, unsigned indexCount) {
        const level_catalog::Catalog& cat = level_catalog::instance();
        if (!cat.ready) { fail("catalog_not_ready"); return; }
        const level_catalog::VisualEntry* entry = leafEntry();
        if (!entry) { fail("visual_not_in_catalog"); return; }
        const level_geometry::GeometryRef& ref = entry->normal.ref;
        if (baseV != ref.vBase || startI != ref.iBase || indexCount != ref.iCount) {
            fail("draw_range_mismatch_catalog_ref");
            return;
        }
        const level_catalog::VertexBufferMeta* vbMeta = cat.getVertexBuffer(false, ref.vbId);
        if (!vbMeta) { fail("vb_not_in_catalog"); return; }
        if (stride < 12u || stride != vbMeta->layout.stride) { fail("vb_stride_mismatch"); return; }
        const uint64_t refEndVertex = static_cast<uint64_t>(ref.vBase) + ref.vCount;
        if (refEndVertex > vbMeta->layout.vertexCount ||
            static_cast<uint64_t>(vbMeta->layout.vertexCount) * vbMeta->layout.stride > vbMeta->byteSize) {
            fail("vb_vertex_bounds_exceeded");
            return;
        }
        if (!hasPositionFloat3Stream0Offset0(vbMeta->layout)) {
            fail("vb_missing_f3_pos0_stream0_offset0");
            return;
        }
        const level_catalog::IndexBufferMeta* ibMeta = cat.getIndexBuffer(false, ref.ibId);
        if (!ibMeta) { fail("ib_not_in_catalog"); return; }
        const uint64_t drawEndIndex = static_cast<uint64_t>(ref.iBase) + ref.iCount;
        if (drawEndIndex > ibMeta->indexCount ||
            static_cast<uint64_t>(ibMeta->indexCount) * 2u > ibMeta->byteSize) {
            fail("ib_index_bounds_exceeded");
            return;
        }
        if (!evidence_ || !evidence_->normalVbMatches(ref.vbId, vb)) { fail("vb_pointer_mismatch"); return; }
        if (!evidence_->normalIbMatches(ref.ibId, ib)) { fail("ib_pointer_mismatch"); return; }
        digest_.updateU32(selectedCount_);     // ordinal, dense among selected
        digest_.updateU32(leafIndex_);         // visual
        digest_.updateU32(entry->shaderId);    // material
        digest_.updateU32(ref.vbId);           // vb
        digest_.updateU32(ref.ibId);           // ib
        digest_.updateU32(stride);
        digest_.updateU32(ref.vBase);          // baseVertex
        digest_.updateU32(ref.vCount);         // vertexCount
        digest_.updateU32(ref.iBase);          // firstIndex
        digest_.updateU32(indexCount);
        ++selectedCount_;
    }

    void verifyProgressive(const void* vb, const void* ib, unsigned stride,
        unsigned baseV, unsigned startI, unsigned indexCount) {
        const level_catalog::Catalog& cat = level_catalog::instance();
        if (!cat.ready) { fail("catalog_not_ready"); return; }
        const level_catalog::VisualEntry* entry = leafEntry();
        if (!entry) { fail("visual_not_in_catalog"); return; }
        const level_geometry::GeometryRef& ref = entry->normal.ref;
        if (baseV != ref.vBase) { fail("base_vertex_mismatch"); return; }
        if (startI < ref.iBase) { fail("window_outside_range"); return; }
        const uint32_t rel = startI - ref.iBase;
        uint32_t winCount = 0;
        const level_catalog::SlideWindow* wins = cat.getWindows(entry->normal, winCount);
        if (!wins) { fail("windows_missing"); return; }
        const level_catalog::SlideWindow* match = nullptr;
        for (uint32_t i = 0; i < winCount; ++i) {
            const level_catalog::SlideWindow& w = wins[i];
            if (w.offset == rel && static_cast<uint64_t>(w.num_tris) * 3u == indexCount) { match = &w; break; }
        }
        if (!match) { fail("window_mismatch"); return; }
        const level_catalog::VertexBufferMeta* vbMeta = cat.getVertexBuffer(false, ref.vbId);
        if (!vbMeta) { fail("vb_not_in_catalog"); return; }
        if (stride < 12u || stride != vbMeta->layout.stride) { fail("vb_stride_mismatch"); return; }
        const uint64_t refEndVertex = static_cast<uint64_t>(ref.vBase) + ref.vCount;
        if (refEndVertex > vbMeta->layout.vertexCount ||
            static_cast<uint64_t>(vbMeta->layout.vertexCount) * vbMeta->layout.stride > vbMeta->byteSize) {
            fail("vb_vertex_bounds_exceeded");
            return;
        }
        if (!hasPositionFloat3Stream0Offset0(vbMeta->layout)) {
            fail("vb_missing_f3_pos0_stream0_offset0");
            return;
        }
        const level_catalog::IndexBufferMeta* ibMeta = cat.getIndexBuffer(false, ref.ibId);
        if (!ibMeta) { fail("ib_not_in_catalog"); return; }
        // N3 review follow-up 1, two guards: the relative window (rel plus the
        // triangle count) must sit inside the index buffer, and the widened
        // absolute end iBase + window.offset + 3*num_tris must sit inside it
        // too. The match above forces match->offset == rel and
        // match->num_tris*3 == indexCount, so the absolute end also equals
        // startI + indexCount; the explicit iBase form keeps the check intact
        // even if the mesh base is wrong. Zero-triangle windows stay observed
        // because the comparison is inclusive.
        if (static_cast<uint64_t>(rel) + static_cast<uint64_t>(match->num_tris) * 3u > ibMeta->indexCount ||
            static_cast<uint64_t>(ref.iBase) + static_cast<uint64_t>(match->offset) +
                static_cast<uint64_t>(match->num_tris) * 3u > ibMeta->indexCount ||
            static_cast<uint64_t>(ibMeta->indexCount) * 2u > ibMeta->byteSize) {
            fail("ib_index_bounds_exceeded");
            return;
        }
        if (!evidence_ || !evidence_->normalVbMatches(ref.vbId, vb)) { fail("vb_pointer_mismatch"); return; }
        if (!evidence_->normalIbMatches(ref.ibId, ib)) { fail("ib_pointer_mismatch"); return; }
        // Surface mode adds the nonempty window to the selected digest as a
        // full 10-word row; the vertex count is the one every window sharing
        // the drawn span agrees on. Zero-triangle calls stay progressive-only.
        if (surface_ && indexCount != 0) {
            uint32_t verts = 0;
            std::string spanError;
            if (!level_live::windowVertsForSpan(wins, winCount, rel, indexCount, verts, spanError)) {
                fail(spanError.c_str());
                return;
            }
            digest_.updateU32(selectedCount_);     // ordinal, dense among selected
            digest_.updateU32(leafIndex_);         // visual
            digest_.updateU32(entry->shaderId);    // material
            digest_.updateU32(ref.vbId);           // vb
            digest_.updateU32(ref.ibId);           // ib
            digest_.updateU32(stride);
            digest_.updateU32(ref.vBase);          // baseVertex
            digest_.updateU32(verts);              // actual window num_verts
            digest_.updateU32(startI);             // firstIndex, actual call
            digest_.updateU32(indexCount);
            ++selectedCount_;
        }
        progressiveDigest_.updateU32(leafIndex_);       // visual
        progressiveDigest_.updateU32(entry->shaderId);  // material
        progressiveDigest_.updateU32(ref.vbId);         // vb
        progressiveDigest_.updateU32(ref.ibId);         // ib
        progressiveDigest_.updateU32(startI);           // startIndex, actual call
        progressiveDigest_.updateU32(indexCount);       // actual call; zero-triangle kept
        ++progressiveCount_;
    }

    const Evidence* evidence_ = nullptr;
    bool enabled_ = false;
    bool surface_ = false;
    bool surfaceRequired_ = false;
    bool inView_ = false;
    uint32_t dev_ = 0;
    bool pip_ = false;
    bool inGraph_ = false;
    bool graphStatic_ = false;
    level_catalog::Fnv1a64 digest_;
    level_catalog::Fnv1a64 progressiveDigest_;
    uint32_t selectedCount_ = 0;
    uint32_t progressiveCount_ = 0;
    uint32_t submittedCount_ = 0;
    const char* error_ = nullptr;
    Missed missed_;
    bool inLeaf_ = false;
    const void* leafVisual_ = nullptr;
    bool leafNormal_ = false;
    bool leafGotIndexed_ = false;
    Kind leafKind_ = Kind::Idle;
    uint32_t leafIndex_ = 0;
    std::unordered_map<const void*, uint32_t> visuals_;
    Report pending_{};
    bool pendingValid_ = false;
    // Foliage issue observation (N4 M3): pending instanced indexed evidence
    // plus the per-graph batch list hashed at report time with the shared
    // level_foliage helpers.
    bool foliage_ = false;
    bool treePendingValid_ = false;
    bool treePendingConfirmed_ = false;
    const void* treePendingIb_ = nullptr;
    unsigned treePendingTopology_ = 0;
    unsigned treePendingBaseV_ = 0;
    unsigned treePendingStartI_ = 0;
    unsigned treePendingIndexCount_ = 0;
    unsigned treePendingInstances_ = 0;
    std::vector<level_view::TreeBatch> treeBatches_;
    uint32_t treeInstanceCount_ = 0;
    uint32_t treeZeroTriangles_ = 0;
    TreeReport pendingTree_{};
    bool pendingTreeValid_ = false;
};

} // namespace r4live

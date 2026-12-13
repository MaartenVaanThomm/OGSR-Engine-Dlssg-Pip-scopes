#include "stdafx.h"
#include "r4_draw_capture.h"
#include "r4_rigid_issue.h"
#include "r4_freeze_bridge.h"
#include "r4_snapshot.h"
#include "r4_casters.h"
#include "r4_level_inventory.h"
#include "../../Include/r4_stationary.h"
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace r4level { bool active; }

#if defined(NDEBUG) && defined(_WIN64)
#include <shellapi.h>
#include <cwchar>

#pragma comment(lib, "shell32.lib")
#include <cstdint>
#include <cstring>
#include <cmath>

#include "r4.h" // RImplementation: visuals chunk and buffer containers (observer only)
#include "r4_live_issue.h" // independent -level_live_control observer core
#include "../../Include/level_surface.h" // M2 surface mode readiness
#include "../../Include/level_object_lifetime.h" // N6 M1 G: gameplay object lifetime
#include "../../Include/level_rigid.h" // N6 M1 B: shared rigid stream + modelHash
#include "../../Include/level_hand_identity.h" // N6 M3 G: arm slot + pair lifetime for the hands observer
#include "../xrRender/FBasicVisual.h" // N6 M1 G: dxRender_Visual::getDebugName
#include "../xrRender/SkeletonX.h" // N6 M1 G: CSkeletonX rigid accessors
#include "../../xr_3da/xr_object.h" // N6 M1 G: CObject::ID via render-layer smart_cast

// Independent -level_live_control observer glue (N3 control worker). Parses the
// exact switches, maps visual pointers to stable visual chunk indices from
// RImplementation.Visuals (built once per level, invalidated on unload),
// resolves container slot pointers, and formats LEVELISSUE lines. Read-only:
// it never touches N0 capture state, submissions, or the live producer, and
// prints no addresses. -level_live_control requires -level_catalog and
// excludes -level_live; anything else stays fully silent, a misconfigured
// control request reports LEVELISSUE error config once.
namespace {
r4live::Observer liveObs;
bool liveParsed, liveActive, liveConfigBad, liveConfigReported, liveMapBuilt;
bool liveSurfaceRequested; // valid -level_surface -level_materials pairing
bool liveFoliageRequested; // valid -level_foliage on top of the surface pairing

class LiveEvidence final : public r4live::Evidence {
    bool normalVbMatches(uint32_t id, const void* ptr) const override {
        return id < RImplementation.nVB.size() && static_cast<const void*>(RImplementation.nVB[id]) == ptr;
    }
    bool normalIbMatches(uint32_t id, const void* ptr) const override {
        return id < RImplementation.nIB.size() && static_cast<const void*>(RImplementation.nIB[id]) == ptr;
    }
};
const LiveEvidence liveEvidence;

void liveConfigure() {
    if (liveParsed) return;
    liveParsed = true;
    int argc = 0;
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;
    bool control = false, catalog = false, producer = false;
    bool surface = false, materials = false, foliage = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_live_control") == 0) control = true;
        else if (std::wcscmp(argv[i], L"-level_catalog") == 0) catalog = true;
        else if (std::wcscmp(argv[i], L"-level_live") == 0) producer = true;
        else if (std::wcscmp(argv[i], L"-level_surface") == 0) surface = true;
        else if (std::wcscmp(argv[i], L"-level_materials") == 0) materials = true;
        else if (std::wcscmp(argv[i], L"-level_foliage") == 0) foliage = true;
    }
    LocalFree(argv);
    if (!control) return;
    if (!catalog || producer) { liveConfigBad = true; return; }
    // M2 surface mode needs the M1 -level_materials pairing; a bare
    // -level_surface is a misconfiguration, reported like any other.
    if (surface && !materials) { liveConfigBad = true; return; }
    // N4 M3 foliage extends the M2 pairing; a bare -level_foliage is a
    // misconfiguration like a bare -level_surface.
    if (foliage && (!surface || !materials)) { liveConfigBad = true; return; }
    liveSurfaceRequested = surface;
    liveFoliageRequested = foliage;
    liveActive = true;
    liveObs.setEnabled(true);
    liveObs.setEvidence(&liveEvidence);
}

void liveEmit(const r4live::Report& r) {
    if (!r.valid) return;
    if (r.error) {
        Msg("LEVELISSUE error %u %s %s %u %u %u", r.dev, r.pip ? "pip" : "main", r.reason,
            r.selected, r.progressive, r.submitted);
        if (r.missed.valid)
            Msg("LEVELMISSED %u %s %u %u %u %u %u %u %u %u", r.dev, r.pip ? "pip" : "main",
                r.missed.visual, r.missed.type, r.missed.shader, r.missed.vb, r.missed.ib,
                r.missed.base, r.missed.first, r.missed.count);
    } else
        Msg("LEVELISSUE %u %s %u %016llx %u %016llx %u", r.dev, r.pip ? "pip" : "main",
            r.selected, static_cast<unsigned long long>(r.digest), r.progressive,
            static_cast<unsigned long long>(r.progressiveDigest), r.submitted);
}

void liveTreeEmit(const r4live::TreeReport& r) {
    if (r.error)
        Msg("LEVELTREEISSUE error %u %s %s %u %u %u", r.dev, r.pip ? "pip" : "main", r.reason,
            r.batches, r.instances, r.zeroTriangles);
    else
        Msg("LEVELTREEISSUE %u %s %u %u %016llx %u", r.dev, r.pip ? "pip" : "main",
            r.batches, r.instances, static_cast<unsigned long long>(r.digest), r.zeroTriangles);
}

void liveFlushPending() {
    r4live::Report r;
    if (liveObs.takePending(r)) liveEmit(r);
    r4live::TreeReport t;
    if (liveObs.takePendingTree(t)) liveTreeEmit(t);
}

void liveEnsureMap() {
    if (liveMapBuilt) return;
    liveMapBuilt = true;
    const u32 count = u32(RImplementation.Visuals.size());
    for (u32 i = 0; i < count; ++i) liveObs.addVisual(RImplementation.Visuals[i], i);
}

void liveTapBegin(unsigned frame, bool pip) {
    liveConfigure();
    if (liveConfigBad) {
        if (!liveConfigReported) { liveConfigReported = true; Msg("LEVELISSUE error config"); }
        return;
    }
    if (!liveActive) return;
    liveFlushPending();
    // The surface catalog flips only at level load/unload; read it per frame.
    liveObs.setSurfaceRequired(liveSurfaceRequested);
    liveObs.setSurface(liveSurfaceRequested && level_surface::instance().ready);
    liveObs.setFoliage(liveFoliageRequested && level_surface::instance().foliage);
    liveObs.beginFrame(frame, pip);
}
void liveTapGraph(bool dynamic) {
    if (!liveActive) return;
    liveFlushPending();
    if (!dynamic) liveEnsureMap();
    liveObs.graph(dynamic);
}
void liveTapEndGraph() {
    if (!liveActive) return;
    liveFlushPending();
    liveEmit(liveObs.endGraph());
    liveFlushPending();
}
void liveTapCancel() {
    if (!liveActive) return;
    liveFlushPending();
    liveEmit(liveObs.cancel());
    liveFlushPending();
}
void liveTapLeaf(const void* visual, unsigned passIndex, bool normal) {
    if (!liveActive) return;
    liveObs.leaf(visual, passIndex, normal);
}
void liveTapEndLeaf() { if (liveActive) liveObs.endLeaf(); }
void liveTapIndexed(const void* vb, const void* ib, unsigned stride, unsigned topology,
    unsigned baseV, unsigned startI, unsigned indexCount, bool instanced, unsigned instances) {
    if (!liveActive) return;
    liveObs.indexed(vb, ib, stride, topology, baseV, startI, indexCount, instanced);
    liveObs.treeIndexed(vb, ib, stride, topology, baseV, startI, indexCount, instances);
}
void liveTapSubmitted() {
    if (!liveActive) return;
    liveObs.submitted();
    liveObs.treeSubmitted();
}
void liveUnload() {
    liveMapBuilt = false;
    liveObs.unload();
}
} // namespace

namespace r4draw {
namespace {
constexpr unsigned maxRecords = 65536;
constexpr unsigned tableSize = 131072; // power of two, at most half full
struct Record {
    const void *visual, *pass, *vb, *ib, *layout;
    unsigned passIndex, stride, topology, baseV, startI, indexCount, snapshot;
    const char* reason;
    float bounds[6];
    bool hasBounds;
};
// Level-inventory side data, parallel to records[] (only filled with -r4_level_inventory).
struct Inv {
    const void* visual;
    r4level::Selection sel;
    unsigned passIndex, baseV, startI, count;
};
struct Scope { unsigned first, count, submitted; };
Record records[maxRecords];
Scope scopes[4];
Inv invs[maxRecords];
r4level::Selection leafSel;
bool inventoryMode;
// DYNINV side data for actual dynamic submissions (parallel to records[], only
// filled with -r4_level_inventory while a dynamic bracket is open).
r4dyninv::Entry dynInvs[r4dyninv::kMaxDraw];
unsigned dynCount;
struct DynPending {
    unsigned object;
    unsigned type, material, pass, xfp, digestValue;
    float lod;
    float trans[3];
    char model[r4dyninv::kModelChars];
    std::uint32_t matrix[16];
    bool hasMatrix;
};
DynPending dynPending;
bool dynOpen;
// Tables contain a record index plus one. Separate tables give separate ID spaces.
unsigned tables[5][tableSize], ids[5][maxRecords], nextIds[5];
const void* visualKeys[tableSize];
unsigned visualIds[tableSize], visualCount;
bool visualTableReady;
bool checked, enabled, done, active, inView, inGraph, inLeaf, mainView, stationaryMode, snapshotMode;
bool lightMode, lightArmed, lightIssued, freezePip, lensMode, inLens, linkMode, sourceArmed, motionMode, motionPending;
bool boundsMode, leafHasBox;
float leafBox[6];
unsigned motionFrame;
unsigned lensOrdinal;
unsigned pipCount, captureFrame, scopeCount, recordCount;
unsigned drawOffset = 64;
const void *leafVisual, *leafPass;
unsigned leafPassIndex;
bool leafNormal;
const char* errorReason;

void fail(const char* reason);
void noteDyn(unsigned baseV, unsigned startI, unsigned indexCount) {
    if (dynCount == r4dyninv::kMaxDraw || !scopeCount) { fail("dyn_overflow"); return; }
    r4dyninv::Entry& e = dynInvs[dynCount++];
    e.view = mainView ? 1u : 0u;
    e.scope = scopeCount - 1;
    e.ordinal = recordCount - 1 - scopes[e.scope].first;
    e.type = dynPending.type; e.pass = dynPending.pass;
    e.count = indexCount; e.base = baseV; e.start = startI;
    e.lod = dynPending.lod; e.xfp = dynPending.xfp;
    std::memcpy(e.trans, dynPending.trans, sizeof e.trans);
    e.digestValue = dynPending.digestValue; e.material = dynPending.material;
    e.object = dynPending.object;
    std::memcpy(e.model, dynPending.model, r4dyninv::kModelChars);
    std::memcpy(e.matrix, dynPending.matrix, sizeof e.matrix);
    e.hasMatrix = dynPending.hasMatrix;
}
void fail(const char* reason) {
    if (!errorReason) errorReason = reason;
    r4freeze::finish();
    active = inView = inGraph = inLeaf = false;
    done = true;
}
void init() {
    if (checked) return;
    checked = true;
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) { fail("arguments"); return; }
    bool capture = false, conflict = false, offsetSeen = false, invalid = false, snapshot = false, light = false, pip = false, lens = false, link = false, motion = false, ordered = false, bounds = false, inventory = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-r4_draw_capture") == 0) capture = true;
        else if (std::wcscmp(argv[i], L"-r4_bounds") == 0) bounds = true;
        else if (std::wcscmp(argv[i], L"-r4_level_inventory") == 0) inventory = true;
        else if (std::wcscmp(argv[i], L"-r4_snapshot") == 0) snapshot = true;
        else if (std::wcscmp(argv[i], L"-r4_freeze_motion") == 0) motion = true;
        else if (std::wcscmp(argv[i], L"-r4_ordered") == 0) ordered = true;
        else if (std::wcscmp(argv[i], L"-r4_freeze_light") == 0) light = true;
        else if (std::wcscmp(argv[i], L"-r4_freeze_pip") == 0) pip = true;
        else if (std::wcscmp(argv[i], L"-r4_freeze_lens") == 0) lens = true;
        else if (std::wcscmp(argv[i], L"-r4_freeze_link") == 0) link = true;
        else if (std::wcscmp(argv[i], L"-r4_capture") == 0) conflict = true;
        else if (std::wcscmp(argv[i], L"-r4_stationary") == 0) stationaryMode = true;
        else if (std::wcscmp(argv[i], L"-r4_draw_offset") == 0) {
            if (offsetSeen || ++i >= argc) { invalid = true; break; }
            offsetSeen = true;
            const wchar_t* value = argv[i];
            unsigned n = 0;
            if (!*value) invalid = true;
            for (; *value; ++value) {
                if (*value < L'0' || *value > L'9' || n > 319) { invalid = true; break; }
                n = n * 10 + unsigned(*value - L'0');
            }
            if (n < 64 || n > 319) invalid = true;
            drawOffset = n;
        }
    }
    LocalFree(argv);
    lightMode = light; freezePip = pip; lensMode = lens; linkMode = link; motionMode = motion;
    r4freeze::configure(capture && stationaryMode && snapshot && !conflict && !invalid && !(motion && ordered), light, pip, lens, link, motion);
    if (motion && (!capture || !stationaryMode || !snapshot || conflict || invalid || ordered || light || pip || lens || link)) { fail("motion_configuration"); return; }
    if (invalid || (offsetSeen && (!capture || !stationaryMode))) { fail("draw_offset"); return; }
    if (!capture) { if (inventory) fail("level_inventory_configuration"); return; }
    if (conflict) { fail("capture_conflict"); return; }
    enabled = true;
    snapshotMode = snapshot && stationaryMode;
    if (bounds && !snapshotMode) { fail("bounds_configuration"); return; }
    if (inventory && !snapshotMode) { fail("level_inventory_configuration"); return; }
    boundsMode = bounds;
    inventoryMode = inventory;
    r4level::active = inventory;
}
void add(const Record& record) {
    if (recordCount == maxRecords) { fail("record_overflow"); return; }
    records[recordCount++] = record;
    ++scopes[scopeCount - 1].count;
}
uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v + UINT64_C(0x9e3779b97f4a7c15) + (h << 6) + (h >> 2);
    return h;
}
uint64_t ptr(const void* p) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)); }
uint64_t hashKey(unsigned kind, const Record& r) {
    uint64_t h = 0;
    if (kind == 0) return mix(h, ptr(r.visual));
    if (kind == 2 || kind == 4) {
        h = mix(mix(h, ptr(r.pass)), r.passIndex);
        if (kind == 2) return h;
        return mix(mix(h, r.topology), ptr(r.layout));
    }
    h = mix(mix(mix(mix(mix(h, ptr(r.vb)), ptr(r.ib)), ptr(r.layout)), r.stride), r.topology);
    if (kind == 1) h = mix(mix(mix(h, r.baseV), r.startI), r.indexCount);
    return h;
}
bool equalKey(unsigned kind, const Record& a, const Record& b) {
    if (kind == 0) return a.visual == b.visual;
    if (kind == 2 || kind == 4) {
        if (a.pass != b.pass || a.passIndex != b.passIndex) return false;
        return kind == 2 || (a.topology == b.topology && a.layout == b.layout);
    }
    if (a.vb != b.vb || a.ib != b.ib || a.layout != b.layout ||
        a.stride != b.stride || a.topology != b.topology) return false;
    return kind == 3 || (a.baseV == b.baseV && a.startI == b.startI && a.indexCount == b.indexCount);
}
unsigned intern(unsigned kind, unsigned index) {
    unsigned slot = static_cast<unsigned>(hashKey(kind, records[index])) & (tableSize - 1);
    while (tables[kind][slot]) {
        const unsigned prior = tables[kind][slot] - 1;
        if (equalKey(kind, records[index], records[prior])) return ids[kind][prior];
        slot = (slot + 1) & (tableSize - 1);
    }
    tables[kind][slot] = index + 1;
    ids[kind][index] = ++nextIds[kind];
    return ids[kind][index];
}
unsigned internVisual(const void* visual) {
    if (!visual || !visualTableReady) return 0;
    unsigned slot = static_cast<unsigned>(mix(0, ptr(visual))) & (tableSize - 1);
    while (visualKeys[slot]) {
        if (visualKeys[slot] == visual) return visualIds[slot];
        slot = (slot + 1) & (tableSize - 1);
    }
    if (visualCount == maxRecords) return 0;
    visualKeys[slot] = visual;
    return visualIds[slot] = ++visualCount;
}
// Separate LEVELINV block after the R4DRAW block. Ordinals count every record of the
// scope (fallbacks included) in capture order, so they align with R4DRAW lines.
void exportInventory() {
    r4level::beginBlock("draw", captureFrame);
    unsigned total = 0;
    for (unsigned s = 0; s < 4; s += 2) { // static scopes only
        const Scope& scope = scopes[s];
        for (unsigned i = scope.first; i < scope.first + scope.count; ++i) {
            const Record& r = records[i];
            const Inv& v = invs[i];
            char tail[256];
            r4level::describe(tail, sizeof(tail), v.visual, v.sel, v.baseV, v.startI, v.count);
            Msg("LEVELINV draw %s %u %u %s %u %s", s < 2 ? "pip" : "main", i - scope.first,
                r.reason ? 0u : internVisual(r.visual), r.reason ? r.reason : "ok", v.passIndex, tail);
            ++total;
        }
    }
    r4level::endBlock("draw", captureFrame, total);
}
// DYNINV side records for actual dynamic submissions, in real order. Dynamic
// scopes only (1 = pip, 3 = main); static scopes are covered by LEVELINV above.
// Ordinals match the scope record index, fallbacks included. Fields: view,
// ordinal, visual type, pass, index count, base vertex, start index, LOD bits,
// transform fingerprint, model digest, level material id, gameplay object id,
// model name, world translation; explicit `unknown` wherever unavailable.
void exportDynInv() {
    Msg("DYNINV begin draw %u %u", captureFrame, dynCount);
    for (unsigned s = 1; s < 4; s += 2) {
        for (unsigned i = 0; i < dynCount; ++i) {
            const r4dyninv::Entry& e = dynInvs[i];
            if (e.scope != s) continue;
            unsigned lodBits;
            std::memcpy(&lodBits, &e.lod, sizeof lodBits);
            char xfp[16], dig[16], mat[16], obj[16];
            if (e.xfp == r4dyninv::kUnknown) std::strcpy(xfp, "unknown");
            else std::snprintf(xfp, sizeof xfp, "%08x", e.xfp);
            if (e.digestValue == r4dyninv::kUnknown) std::strcpy(dig, "unknown");
            else std::snprintf(dig, sizeof dig, "%08x", e.digestValue);
            if (!e.material) std::strcpy(mat, "unknown");
            else std::snprintf(mat, sizeof mat, "%u", e.material);
            if (e.object == r4dyninv::kUnknown) std::strcpy(obj, "unknown");
            else std::snprintf(obj, sizeof obj, "%u", e.object);
            Msg("DYNINV draw %s %u %u %u %u %u %u %08x %s %s %s %s %s %.3f %.3f %.3f",
                e.view ? "main" : "pip", e.ordinal, e.type, e.pass, e.count, e.base, e.start,
                lodBits, xfp, dig, mat, obj, e.model[0] ? e.model : "unknown",
                e.trans[0], e.trans[1], e.trans[2]);
            if (e.hasMatrix)
                Msg("DYNMAT draw %s %u %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x",
                    e.view ? "main" : "pip", e.ordinal,
                    e.matrix[0], e.matrix[1], e.matrix[2], e.matrix[3], e.matrix[4], e.matrix[5],
                    e.matrix[6], e.matrix[7], e.matrix[8], e.matrix[9], e.matrix[10], e.matrix[11],
                    e.matrix[12], e.matrix[13], e.matrix[14], e.matrix[15]);
            else
                Msg("DYNMAT draw %s %u unknown", e.view ? "main" : "pip", e.ordinal);
        }
    }
    Msg("DYNINV end draw %u %u", captureFrame, dynCount);
}
void exportPair() {
    std::memset(visualKeys, 0, sizeof(visualKeys));
    visualCount = 0;
    visualTableReady = true;
    std::memset(tables, 0, sizeof(tables));
    std::memset(nextIds, 0, sizeof(nextIds));
    Msg("R4DRAW begin %u", captureFrame);
    for (unsigned s = 0; s < 4; ++s) {
        const Scope& scope = scopes[s];
        Msg("R4DRAW scope %s %s %u", s < 2 ? "pip" : "main", s % 2 ? "dynamic" : "static", scope.submitted);
        for (unsigned i = scope.first; i < scope.first + scope.count; ++i) {
            const Record& r = records[i];
            if (r.reason) { Msg("R4DRAW fallback %s", r.reason); continue; }
            const unsigned object = internVisual(r.visual), mesh = intern(1, i), material = intern(2, i);
            const unsigned pool = intern(3, i), pipeline = intern(4, i);
            if (boundsMode && r.hasBounds) {
                unsigned bits[6];
                std::memcpy(bits, r.bounds, sizeof(bits));
                Msg("R4BOX %u %08x %08x %08x %08x %08x %08x",
                    object, bits[0], bits[1], bits[2], bits[3], bits[4], bits[5]);
            }
            Msg("R4DRAW draw %u %u %u %u %u %u", object, mesh, material, pool, pipeline, r.passIndex);
            if (snapshotMode) r4snapshot::emit(r.snapshot, object, material, r.passIndex);
        }
    }
    Msg("R4DRAW end %u %u", captureFrame, recordCount);
    if (inventoryMode) exportInventory();
    if (inventoryMode) exportDynInv();
}
}
bool selected(unsigned frame) {
    init();
    return enabled && !done && stationaryMode && r4_stationary::startFrame &&
        (frame == r4_stationary::startFrame + drawOffset || (motionMode && frame == r4_stationary::startFrame + drawOffset + 1));
}
bool snapshotEnabled() { return snapshotMode; }
bool levelInventory() { init(); return inventoryMode; }
void levelSelect(const r4level::Selection& s) { if (inventoryMode && active && inLeaf) leafSel = s; }
unsigned objectId(const void* visual) { return internVisual(visual); }
void begin(unsigned frame, bool pip) {
    liveTapBegin(frame, pip);
    init();
    if (!enabled || done) return;
    if (active) {
        if (!inView && scopeCount == 2 && !pip && frame == captureFrame) { inView = mainView = true; return; }
        fail("interrupted_frame"); return;
    }
    if (!pip) return;
    if (stationaryMode) {
        if (!r4_stationary::startFrame || frame != r4_stationary::startFrame + drawOffset + (motionMode && motionFrame ? 1 : 0)) return;
    } else if (++pipCount < 60) return;
    active = inView = true; mainView = false;
    captureFrame = frame; scopeCount = recordCount = 0;
    dynCount = 0; dynOpen = false;
    if (motionMode && !motionFrame) { motionFrame = frame; Msg("R4MOTION begin %u", frame); }
    std::memset(scopes, 0, sizeof(scopes));
}
void graph(bool dynamic) {
    liveTapGraph(dynamic);
    if (!active) return;
    if (!inView || inGraph || inLeaf || scopeCount >= 4 ||
        (scopeCount % 2 != static_cast<unsigned>(dynamic)) ||
        (mainView ? scopeCount < 2 : scopeCount >= 2)) { fail("graph_state"); return; }
    scopes[scopeCount].first = recordCount;
    ++scopeCount; inGraph = true;
}
void endGraph() {
    liveTapEndGraph();
    if (!active) return;
    if (!inView || !inGraph || inLeaf) { fail("graph_state"); return; }
    const Scope& scope = scopes[scopeCount - 1];
    if (scope.count != scope.submitted) { fail("count_mismatch"); return; }
    inGraph = false;
}
void leaf(const void* visual, const void* pass, unsigned passIndex, bool normal) {
    liveTapLeaf(visual, passIndex, normal);
    if (!active || !inGraph) return;
    if (!inView || !inGraph || inLeaf) { fail("leaf_state"); return; }
    inLeaf = true; leafVisual = visual; leafPass = pass; leafPassIndex = passIndex; leafNormal = normal;
    if (boundsMode) leafHasBox = false;
    if (inventoryMode) leafSel = r4level::Selection{};
}
void leafBounds(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
    if (!boundsMode || !active || !inGraph || !inLeaf) return;
    if (!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
        !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ) ||
        minX > maxX || minY > maxY || minZ > maxZ) { leafHasBox = false; return; }
    leafBox[0] = minX; leafBox[1] = minY; leafBox[2] = minZ;
    leafBox[3] = maxX; leafBox[4] = maxY; leafBox[5] = maxZ;
    leafHasBox = true;
}
bool boundsEnabled() { return boundsMode; }
void endLeaf() {
    liveTapEndLeaf();
    if (!active || !inGraph) return;
    if (!inView || !inGraph || !inLeaf) { fail("leaf_state"); return; }
    inLeaf = false;
}
// Narrow dynamic bracket around one item.pVisual->Render in the dynamic graph.
// Copies/hashes everything synchronously; never fails the capture, so a stray
// call without an active capture is a silent no-op.
void dynamicLeaf(const r4dyninv::Begin& b) {
    if (!inventoryMode || !active) return;
    dynPending.object = b.object;
    dynPending.type = b.type;
    dynPending.material = b.material;
    dynPending.pass = b.pass;
    dynPending.lod = b.lod;
    dynPending.xfp = r4dyninv::fingerprint(b.matrix16);
    dynPending.hasMatrix = r4dyninv::copyMatrixWords(dynPending.matrix, b.matrix16);
    if (b.matrix16) {
        dynPending.trans[0] = b.matrix16[12];
        dynPending.trans[1] = b.matrix16[13];
        dynPending.trans[2] = b.matrix16[14];
    } else dynPending.trans[0] = dynPending.trans[1] = dynPending.trans[2] = 0.f;
    dynPending.digestValue = r4dyninv::digest(b.model);
    if (b.model) {
        std::strncpy(dynPending.model, b.model, r4dyninv::kModelChars - 1);
        dynPending.model[r4dyninv::kModelChars - 1] = 0;
    } else dynPending.model[0] = 0;
    dynOpen = true;
}
void endDynamicLeaf() { dynOpen = false; }
void submitted() {
    liveTapSubmitted();
    if (!active || !inGraph) return;
    if (!inView || !inGraph) { fail("submission_state"); return; }
    if (scopes[scopeCount - 1].submitted == maxRecords) { fail("submission_overflow"); return; }
    ++scopes[scopeCount - 1].submitted;
}
bool indexed(const void* vb, const void* ib, const void* layout, unsigned stride, unsigned topology,
    unsigned baseV, unsigned startI, unsigned indexCount, bool instanced, unsigned instances) {
    liveTapIndexed(vb, ib, stride, topology, baseV, startI, indexCount, instanced, instances);
    if (!active || !inGraph) return false;
    if (!inView || !inGraph) { fail("record_state"); return false; }
    Record r{};
    if (scopeCount % 2 == 0) r.reason = "dynamic";
    else if (instanced) r.reason = "instanced";
    else if (!inLeaf || !leafVisual || !leafPass || !vb || !ib || !layout) r.reason = "missing";
    else if (!leafNormal || !stride || !indexCount || topology < 1 || topology > 5) r.reason = "unsupported";
    else {
        r.visual = leafVisual; r.pass = leafPass; r.passIndex = leafPassIndex;
        r.vb = vb; r.ib = ib; r.layout = layout; r.stride = stride; r.topology = topology;
        r.baseV = baseV; r.startI = startI; r.indexCount = indexCount;
        if (boundsMode) {
            if (!leafHasBox) r.reason = "bounds";
            else { std::memcpy(r.bounds, leafBox, sizeof(r.bounds)); r.hasBounds = true; }
        }
    }
    const unsigned before = recordCount;
    if (inventoryMode && recordCount < maxRecords)
        invs[recordCount] = Inv{inLeaf ? leafVisual : nullptr, leafSel, inLeaf ? leafPassIndex : 0u, baseV, startI, indexCount};
    add(r);
    if (inventoryMode && dynOpen) noteDyn(baseV, startI, indexCount);
    return snapshotMode && !r.reason && recordCount != before;
}
bool freezeCandidate(unsigned& frame, unsigned& ordinal, bool& eligible) {
    if (lightMode || lensMode || !active || !inGraph || (!motionMode && scopeCount != (freezePip ? 1u : 3u)) || (motionMode && scopeCount != 1 && scopeCount != 3) || !recordCount) return false;
    frame = captureFrame;
    ordinal = scopes[motionMode ? (scopeCount == 1 ? 0 : 2) : (freezePip ? 0 : 2)].submitted;
    eligible = snapshotMode && !records[recordCount - 1].reason;
    return true;
}
void armSource(unsigned frame) {
    if (!linkMode || !active) return;
    if (!inView || mainView || inGraph || inLeaf || scopeCount != 2 || frame != captureFrame || sourceArmed) {
        r4freeze::rejectLink(); return;
    }
    sourceArmed = true;
}
bool sourceCandidate(unsigned& frame, unsigned topology, unsigned count, unsigned start, unsigned base, unsigned instances) {
    if (!sourceArmed) return false;
    sourceArmed = false;
    if (!active || !inView || mainView || inGraph || inLeaf || scopeCount != 2 ||
        topology != 4 || count != 3 || start != 0 || base != 0 || instances != 0) {
        r4freeze::rejectLink(); return false;
    }
    frame = captureFrame; return true;
}
void disarmSource() { if (sourceArmed) { sourceArmed = false; r4freeze::rejectLink(); } }
void beginLens(unsigned frame) {
    if (lensMode && active && inView && mainView && !inGraph && !inLeaf && scopeCount == 4 && frame == captureFrame) {
        inLens = true;
        lensOrdinal = 0;
    }
}
void endLens() { inLens = false; }
bool lensActive() { return inLens; }
bool lensCandidate(unsigned& frame, unsigned& ordinal) {
    if (!inLens) return false;
    frame = captureFrame;
    ordinal = lensOrdinal++;
    return true;
}
void armLight(bool immediate) {
    if (!lightMode || !active || !inView || !mainView || inGraph || inLeaf || scopeCount != 4) return;
    if (!immediate || lightArmed || lightIssued) { r4freeze::rejectLight(); return; }
    lightArmed = true;
}
bool lightCandidate(unsigned& frame, unsigned topology, unsigned count, unsigned start, unsigned base, unsigned instances) {
    if (!lightArmed) return false;
    lightArmed = false;
    if (!active || !inView || !mainView || inGraph || inLeaf || scopeCount != 4 ||
        topology != 4 || count != 3 || start != 0 || base != 0 || instances != 0) {
        r4freeze::rejectLight(); return false;
    }
    lightIssued = true;
    frame = captureFrame;
    return true;
}
void disarmLight() {
    if (lightArmed) { lightArmed = false; r4freeze::rejectLight(); }
}
void attach(unsigned handle) { records[recordCount - 1].snapshot = handle; }
void nonIndexed() {
    if (!active || !inGraph) return;
    if (!inView || !inGraph) { fail("record_state"); return; }
    Record r{}; r.reason = "nonindexed";
    if (inventoryMode && recordCount < maxRecords) invs[recordCount] = Inv{inLeaf ? leafVisual : nullptr, leafSel, inLeaf ? leafPassIndex : 0u, 0, 0, 0};
    add(r);
    if (inventoryMode && dynOpen) noteDyn(0, 0, 0);
}
void finish() {
    if (!active) return;
    if (!inView || inGraph || inLeaf || (scopeCount != (mainView ? 4u : 2u))) { fail("view_state"); return; }
    inView = false;
}
void cancel() {
    liveTapCancel();
    if (active) fail("cancelled");
}
bool freezePipView() { return motionMode && !mainView; }
void endFrame(unsigned frame) {
    if (motionMode && enabled && !done && r4_stationary::startFrame && frame >= r4_stationary::startFrame + drawOffset + (motionFrame ? 1 : 0) && !active) fail("motion_missing_frame");
    if (active) {
        if (inView || inGraph || inLeaf || scopeCount != 4) fail("interrupted_frame");
        else {
            const bool freezeOk = r4freeze::finish();
            exportPair(); active = false;
            if (motionMode) { if (!freezeOk) fail("motion_capture"); else motionPending = true; }
            else done = true;
        }
    }
    if (errorReason) { Msg("R4DRAW error %s", errorReason); errorReason = nullptr; }
}
void endFrameComplete(bool castersOk) {
    if (!motionPending) return;
    motionPending = false;
    if (!castersOk) { fail("motion_casters"); return; }
    if (captureFrame == motionFrame + 1) { Msg("R4MOTION end %u", captureFrame); done = true; }
}
void shutdown() {
    if (active) fail("interrupted_frame");
    if (errorReason) Msg("R4DRAW error %s", errorReason);
    checked = enabled = done = active = inView = inGraph = inLeaf = mainView = false;
    stationaryMode = snapshotMode = lightMode = lightArmed = lightIssued = freezePip = lensMode = inLens = false;
    lensOrdinal = 0; linkMode = sourceArmed = motionMode = motionPending = false; motionFrame = 0;
    boundsMode = leafHasBox = inventoryMode = false;
    r4level::active = false;
    visualTableReady = false;
    drawOffset = 64;
    pipCount = captureFrame = scopeCount = recordCount = 0;
    dynCount = 0; dynOpen = false;
    errorReason = nullptr;
}
bool collectStaticLevelView(bool pip, level_view::View& outView, unsigned& outSourceCount,
    level_view::ExclusionCounts& outStats, std::string& outError) {
    outView.draws.clear();
    outSourceCount = 0;
    outStats = level_view::ExclusionCounts{};

    if (!enabled || !active || !inventoryMode) {
        outError = errorReason ? errorReason : (!inventoryMode ? "level_inventory_disabled" : "capture_inactive");
        return false;
    }
    if (!inView || inGraph || inLeaf) {
        outError = "invalid_capture_state";
        return false;
    }
    if (pip != !mainView) {
        outError = "view_mismatch";
        return false;
    }

    const unsigned expectedScopeCount = pip ? 1u : 3u;
    if (scopeCount != expectedScopeCount) {
        outError = "unexpected_static_scope";
        return false;
    }

    const Scope& scope = scopes[expectedScopeCount - 1];
    if (scope.first + scope.count > recordCount || scope.count != scope.submitted) {
        outError = "scope_count_mismatch";
        return false;
    }

    const level_catalog::Catalog& cat = level_catalog::instance();
    if (!cat.ready) {
        outError = "catalog_not_ready";
        return false;
    }

    outSourceCount = scope.count;
    outView.draws.reserve(scope.count);

    for (unsigned i = 0; i < scope.count; ++i) {
        const unsigned idx = scope.first + i;
        const Record& r = records[idx];
        const Inv& v = invs[idx];

        level_view::CandidateInput in{};
        in.ordinal = i;
        in.hasCaptureRecord = (r.reason == nullptr);
        in.visualMatches = (r.visual == v.visual);
        const r4level::VisualMeta* meta = v.visual ? r4level::find(v.visual) : nullptr;
        in.hasVisualMeta = (meta != nullptr);
        if (meta) in.visualMeta = *meta;
        in.selection = v.sel;
        in.recordPassIndex = r.passIndex;
        in.invPassIndex = v.passIndex;
        in.stride = r.stride;
        in.triangleList = (r.topology == 4u);
        in.baseVertex = r.baseV;
        in.firstIndex = r.startI;
        in.indexCount = r.indexCount;
        in.invBaseVertex = v.baseV;
        in.invFirstIndex = v.startI;
        in.invIndexCount = v.count;

        level_view::Draw draw{};
        const level_view::SelectOutcome outcome = level_view::selectStaticDraw(cat, in, draw, outStats, outError);
        if (outcome == level_view::SelectOutcome::Error) {
            outError += " at ordinal " + std::to_string(i);
            outView.draws.clear();
            return false;
        }
        if (outcome == level_view::SelectOutcome::Selected) {
            outView.draws.push_back(draw);
        }
    }
    return true;
}
// N4 M3 foliage: consume the instanced draw evidence right after the actual
// cmd_list.Render call in FTreeVisual::DoRenderInstanced. Immediate context
// only; deferred contexts never touch observer state. The instance payload is
// copied from the same FloraVertData entries the draw memcpys - the
// write-only mapped upload buffer is never read back.
void treePostRender(unsigned contextId, const void* visual, unsigned type, unsigned shaderId,
    const level_geometry::GeometryRef& geom, const level_geometry::Selection& sel,
    const void* vb, const void* ib, unsigned stride, unsigned countV, unsigned baseV,
    unsigned startI, unsigned pc, const FloraVertData* const* instances, unsigned instanceCount) {
    if (contextId != CHW::IMM_CTX_ID) return;
    liveConfigure();
    if (liveConfigBad) return;
    if (!liveObs.treeObserving()) return;
    if (instances && instanceCount) {
        for (unsigned i = 0; i < instanceCount; ++i) {
            if (!instances[i]) {
                liveObs.treeFail("null_tree_instance");
                return;
            }
        }
    }
    std::vector<level_view::TreeInstance> payload;
    if (instances && instanceCount) {
        payload.resize(instanceCount);
        for (unsigned i = 0; i < instanceCount; ++i)
            std::memcpy(payload[i].data, instances[i]->data, sizeof(payload[i].data));
    }
    liveObs.treeConsume(visual, type, shaderId, geom, sel, vb, ib, stride, countV, baseV,
        startI, pc, payload.empty() ? nullptr : payload.data(), instanceCount);
}
bool treeIssueActive() { return liveObs.treeObserving(); }
}

// N6 M1 G: independent R4 control observer. D brackets each control view with
// begin/end and each pass0 item.pVisual->Render with leaf/endLeaf; this TU
// taps CBackend for the actual indexed range, world matrix, and submission
// confirmation. Identity (object id, lifetime, model hash, child, bone) is
// resolved independently from the leaf object/visual, never inferred from the
// producer. Guarded by the exact -level_rigid switch; every other mode is a
// silent no-op. G: Muse Spark 1.3.
// N6 M3 F: hands tap forwarders into namespace r4hands (defined below this
// observer). Each is a silent no-op unless a hands leaf is open, so the
// rigid/skin sessions never change shape. F: Muse Spark 1.3.
namespace r4hands {
void noteIndexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world);
void noteSubmitted();
void notePalette(const float* current, const float* previous, unsigned boneCount);
} // namespace r4hands
namespace r4rigid {
namespace {
// FNV-1a/64 over the ordered per-call LE uint32 key words (G-owned issue
// hash; the per-word LE byte order matches the frozen receipt conventions).
constexpr std::uint64_t fnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t fnvPrime = 1099511628211ULL;

void fnvWord(std::uint64_t& h, std::uint32_t w)
{
    for (int i = 0; i < 4; ++i)
    {
        h ^= static_cast<std::uint64_t>((w >> (i * 8)) & 0xffu);
        h *= fnvPrime;
    }
}

bool gateParsed = false;
bool gateOn = false;

bool rigidGate()
{
    if (gateParsed)
        return gateOn;
    gateParsed = true;
    int argc = 0;
    if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
    {
        for (int i = 1; i < argc; ++i)
            if (std::wcscmp(argv[i], L"-level_rigid") == 0)
            {
                gateOn = true;
                break;
            }
        LocalFree(argv);
    }
    return gateOn;
}

// N6 M2 G: exact -level_skin opt-in on top of the rigid pairing. Parsed once
// on the immediate-context thread, like the rigid gate above; every observer
// entry point runs there, so no locking is needed.
bool skinGateParsed = false;
bool skinGateOn = false;

bool skinGate()
{
    if (skinGateParsed)
        return skinGateOn;
    skinGateParsed = true;
    int argc = 0;
    if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
    {
        for (int i = 1; i < argc; ++i)
            if (std::wcscmp(argv[i], L"-level_skin") == 0)
            {
                skinGateOn = true;
                break;
            }
        LocalFree(argv);
    }
    return skinGateOn;
}

bool skinActive()
{
    return rigidGate() && skinGate();
}

bool session = false;
bool failed = false;
const char* failWhy = nullptr;
std::uint32_t frame = 0;
bool pip = false;
unsigned selected = 0;
std::uint64_t acc = fnvOffset;
// N6 M2 G: independent skin key over the same view, one FNV-1a/64 stream
// across the ordered skin rows (frozen key words, then world, then current
// palette). Untouched unless the skin switch is on.
unsigned skinSelected = 0;
std::uint64_t skinAcc = fnvOffset;

bool leafOpen = false;
bool leafIgnored = false;
bool leafPending = false;
const CObject* leafObject = nullptr;
dxRender_Visual* leafVisual = nullptr;
const CSkeletonX* leafSkeleton = nullptr;
unsigned indexedN = 0;
unsigned submittedN = 0;
// N6 M2 G: per-leaf skin identity from D's accessors plus the palette copy
// taken immediately after the real fill_array. Fixed 128-bone blocks: over
// the paired profile the view fails closed, never truncates.
bool leafSkin = false;
unsigned leafInfluences = 0;
unsigned leafBones = 0;
bool skinCaptured = false;
unsigned skinCapturedBones = 0;
float skinCurrent[128u * 12u] = {};
float skinPrevious[128u * 12u] = {};

struct Call
{
    unsigned baseV = 0, startI = 0, indexCount = 0, countV = 0, inst = 0;
    float world[16] = {};
};
Call call;

void fail(const char* why)
{
    if (!failed)
    {
        failed = true;
        failWhy = why;
    }
}
} // namespace

void begin(std::uint32_t dev, bool p)
{
    if (!rigidGate())
        return;
    if (session)
    {
        // Previous view never ended: close it out exactly like end() so its
        // row is still reported, then start fresh.
        if (leafOpen)
        {
            leafOpen = false;
            fail("leaf_open");
        }
        end();
    }
    session = true;
    failed = false;
    failWhy = nullptr;
    frame = dev;
    pip = p;
    selected = 0;
    acc = fnvOffset;
    skinSelected = 0;
    skinAcc = fnvOffset;
    leafOpen = leafIgnored = leafPending = false;
    leafObject = nullptr;
    leafVisual = nullptr;
    leafSkeleton = nullptr;
    leafSkin = false;
    leafInfluences = leafBones = 0;
    skinCaptured = false;
    skinCapturedBones = 0;
}

void leaf(IRenderable* object, dxRender_Visual* visual)
{
    if (!session || failed)
        return;
    if (leafOpen)
    {
        fail("leaf_nest");
        return;
    }
    leafOpen = true;
    leafIgnored = true;
    leafPending = false;
    leafObject = nullptr;
    leafVisual = nullptr;
    leafSkeleton = nullptr;
    indexedN = submittedN = 0;
    leafSkin = false;
    leafInfluences = leafBones = 0;
    skinCaptured = false;
    skinCapturedBones = 0;
    if (!visual)
    {
        fail("leaf_visual");
        return;
    }
    const CSkeletonX* sx = smart_cast<CSkeletonX*>(visual);
    if (!sx)
        return; // not a skeleton: producer counts Other, no row contribution
    if (sx->rigidSingle())
    {
        const CObject* co = object ? smart_cast<CObject*>(object) : nullptr;
        if (!co)
        {
            fail("leaf_object");
            return;
        }
        leafIgnored = false;
        leafObject = co;
        leafVisual = visual;
        leafSkeleton = sx;
        return;
    }
    // N6 M2 G: multi-bone skin path inside the same bracket. Mode off keeps
    // the M1 ignore; a non-hardware mode or an over-profile bone count fails
    // closed exactly like the producer (never truncated, never skipped).
    if (!skinActive())
        return; // not skin-observed: independent ignore, no row contribution
    const unsigned influences = sx->skinInfluences();
    const unsigned bones = sx->skinBones();
    if (influences < 1u || influences > 4u)
    {
        fail("skin_influences");
        return;
    }
    if (bones < 1u || bones > 128u)
    {
        fail("skin_bones");
        return;
    }
    const CObject* co = object ? smart_cast<CObject*>(object) : nullptr;
    if (!co)
    {
        fail("leaf_object");
        return;
    }
    leafIgnored = false;
    leafSkin = true;
    leafObject = co;
    leafVisual = visual;
    leafSkeleton = sx;
    leafInfluences = influences;
    leafBones = bones;
}

void endLeaf()
{
    if (!session)
        return;
    if (!leafOpen)
    {
        fail("leaf_state");
        return;
    }
    leafOpen = false;
    leafPending = false;
    if (failed || leafIgnored)
        return;
    if (leafSkin)
    {
        // N6 M2 G: frozen skin key row over the actual call. Palette rows are
        // the CPU copy taken right after the real fill_array; world and range
        // are the actual backend tap values; submission is confirmed.
        if (indexedN != 1 || submittedN != 1)
        {
            fail("draw_count");
            return;
        }
        if (call.inst != 0)
        {
            fail("instanced");
            return;
        }
        if (call.baseV != 0)
        {
            fail("base");
            return;
        }
        if (call.indexCount == 0 || call.countV == 0)
        {
            fail("range");
            return;
        }
        if (!skinCaptured || skinCapturedBones != leafBones)
        {
            fail("palette");
            return;
        }
        const unsigned object = leafObject->ID();
        if (object >= 0xffff)
        {
            fail("object");
            return;
        }
        const unsigned lifetime = levelObjectLifetime(leafObject);
        if (lifetime == 0)
        {
            fail("lifetime");
            return;
        }
        const std::uint64_t model = level_rigid::modelHash(leafVisual->getDebugName().c_str());
        if (model == 0)
        {
            fail("model");
            return;
        }
        const unsigned child = leafSkeleton->rigidChild();
        std::uint32_t words[11];
        words[0] = skinSelected;
        words[1] = object;
        words[2] = lifetime;
        words[3] = static_cast<std::uint32_t>(model & 0xffffffffULL);
        words[4] = static_cast<std::uint32_t>(model >> 32);
        words[5] = child;
        words[6] = call.startI;
        words[7] = call.indexCount;
        words[8] = call.countV;
        words[9] = leafInfluences;
        words[10] = leafBones;
        for (int i = 0; i < 11; ++i)
            fnvWord(skinAcc, words[i]);
        std::uint32_t worldBits[16] = {};
        std::memcpy(worldBits, call.world, sizeof(worldBits));
        for (int i = 0; i < 16; ++i)
            fnvWord(skinAcc, worldBits[i]);
        const unsigned floats = leafBones * 12u;
        for (unsigned i = 0; i < floats; ++i)
        {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &skinCurrent[i], sizeof(bits));
            fnvWord(skinAcc, bits);
        }
        ++skinSelected;
        return;
    }
    if (indexedN != 1 || submittedN != 1)
    {
        fail("draw_count");
        return;
    }
    if (call.inst != 0)
    {
        fail("instanced");
        return;
    }
    if (call.baseV != 0)
    {
        fail("base");
        return;
    }
    if (call.indexCount == 0 || call.countV == 0)
    {
        fail("range");
        return;
    }
    const unsigned object = leafObject->ID();
    if (object >= 0xffff)
    {
        fail("object");
        return;
    }
    const unsigned lifetime = levelObjectLifetime(leafObject);
    if (lifetime == 0)
    {
        fail("lifetime");
        return;
    }
    const std::uint64_t model = level_rigid::modelHash(leafVisual->getDebugName().c_str());
    if (model == 0)
    {
        fail("model");
        return;
    }
    const unsigned child = leafSkeleton->rigidChild();
    const unsigned bone = leafSkeleton->rigidBone();
    std::uint32_t words[26];
    words[0] = selected;
    words[1] = object;
    words[2] = lifetime;
    words[3] = static_cast<std::uint32_t>(model & 0xffffffffULL);
    words[4] = static_cast<std::uint32_t>(model >> 32);
    words[5] = child;
    words[6] = bone;
    words[7] = call.startI;
    words[8] = call.indexCount;
    words[9] = call.countV;
    std::memcpy(&words[10], call.world, 16 * sizeof(float));
    for (int i = 0; i < 26; ++i)
        fnvWord(acc, words[i]);
    ++selected;
}

void end()
{
    if (!session)
        return;
    if (leafOpen)
    {
        leafOpen = false;
        fail("leaf_open");
    }
    // N6 M2 G: the skin row rides the same view close. Silent without the
    // skin switch (never on native); a skin failure closes to its own error
    // row, never to a silent wrong hash.
    const bool skin = skinActive();
    if (failed)
    {
        Msg("LEVELRIGIDISSUE error %u %s %s", frame, pip ? "pip" : "main", failWhy ? failWhy : "unknown");
        if (skin)
            Msg("LEVELSKINISSUE error %u %s %s", frame, pip ? "pip" : "main", failWhy ? failWhy : "unknown");
    }
    else
    {
        Msg("LEVELRIGIDISSUE %u %s %u %016llx", frame, pip ? "pip" : "main", selected, static_cast<unsigned long long>(acc));
        if (skin)
            Msg("LEVELSKINISSUE %u %s %u %016llx", frame, pip ? "pip" : "main", skinSelected, static_cast<unsigned long long>(skinAcc));
    }
    session = false;
    leafOpen = leafIgnored = leafPending = false;
    leafObject = nullptr;
    leafVisual = nullptr;
    leafSkeleton = nullptr;
    leafSkin = false;
    leafInfluences = leafBones = 0;
    skinCaptured = false;
    skinCapturedBones = 0;
}

void skinPalette(const float* current, const float* previous, unsigned boneCount)
{
    // N6 M3 F: feed the hands session first; silent no-op unless a hands
    // leaf is open. The rigid/skin path below is unchanged.
    r4hands::notePalette(current, previous, boneCount);
    // Outside an open skin leaf (HUD draws, shadow/deferred contexts, or a
    // mode-off capture) this is a silent no-op: only the observed immediate
    // leaf contributes a row.
    if (!session || failed || !leafOpen || leafIgnored || !leafSkin)
        return;
    if (skinCaptured)
    {
        fail("palette_overlap");
        return;
    }
    if (!current || !previous)
    {
        fail("null_palette");
        return;
    }
    if (boneCount == 0 || boneCount > 128u || boneCount != leafBones)
    {
        fail("palette_bones");
        return;
    }
    std::memcpy(skinCurrent, current, boneCount * 12u * sizeof(float));
    std::memcpy(skinPrevious, previous, boneCount * 12u * sizeof(float));
    skinCaptured = true;
    skinCapturedBones = boneCount;
}

void indexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world)
{
    // N6 M3 F: feed the hands session first; silent no-op unless a hands
    // leaf is open. The rigid/skin path below is unchanged.
    r4hands::noteIndexed(baseV, startI, indexCount, countV, instCount, world);
    if (!session || failed || !leafOpen || leafIgnored)
        return;
    if (leafPending)
    {
        fail("draw_overlap");
        return;
    }
    if (!world)
    {
        fail("null_world");
        return;
    }
    if (indexedN == 0)
    {
        call.baseV = baseV;
        call.startI = startI;
        call.indexCount = indexCount;
        call.countV = countV;
        call.inst = instCount;
        std::memcpy(call.world, world, sizeof(call.world));
    }
    leafPending = true;
    ++indexedN;
}

void submitted()
{
    // N6 M3 F: feed the hands session first; silent no-op unless a hands
    // leaf is open. The rigid/skin path below is unchanged.
    r4hands::noteSubmitted();
    if (!session || failed || !leafOpen || leafIgnored)
        return;
    if (!leafPending)
    {
        fail("unpaired_submitted");
        return;
    }
    leafPending = false;
    ++submittedN;
}
} // namespace r4rigid

// N6 M3 F: independent R4 control observer for the first-person hands issue
// row. D brackets each control main view with begin/end (inside an active
// CHUDTransformHelper(true, true) scope, after r4rigid::end and
// r4draw::endGraph) and each accepted hand part's item.pVisual->Render with
// leaf/endLeaf; the existing r4rigid backend taps above feed this separate
// session through noteIndexed/noteSubmitted/notePalette, using the real
// fill_array palette only. Identity (arm slot 1/2, pair lifetime) is resolved
// here from G's levelHandSlot on the leaf's CKinematics parent, never from
// the producer or diagnostics. Guarded by the exact -level_hands switch;
// every other mode is a silent no-op. end() logs one LEVELHANDSISSUE row
// (even for an empty bracket); failures close to a LEVELHANDSISSUE error
// row, never to a silent wrong hash. F: Muse Spark 1.3.
namespace r4hands {
namespace {
// FNV-1a/64 over the ordered per-draw LE uint32 key words, the same stream
// as the frozen level_skin::keyDigest (per-word LE byte order matches the
// frozen receipt conventions), so the control row pairs with the producer.
constexpr std::uint64_t fnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t fnvPrime = 1099511628211ULL;

void fnvWord(std::uint64_t& h, std::uint32_t w)
{
    for (int i = 0; i < 4; ++i)
    {
        h ^= static_cast<std::uint64_t>((w >> (i * 8)) & 0xffu);
        h *= fnvPrime;
    }
}

bool gateParsed = false;
bool gateOn = false;

bool handsGate()
{
    if (gateParsed)
        return gateOn;
    gateParsed = true;
    int argc = 0;
    if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
    {
        for (int i = 1; i < argc; ++i)
            if (std::wcscmp(argv[i], L"-level_hands") == 0)
            {
                gateOn = true;
                break;
            }
        LocalFree(argv);
    }
    return gateOn;
}

bool session = false;
bool failed = false;
const char* failWhy = nullptr;
std::uint32_t frame = 0;
std::uint64_t keyAcc = fnvOffset;
unsigned selected = 0;
float hudProj[16] = {};
bool leafOpen = false;
bool leafPending = false;
unsigned leafSlot = 0;
unsigned leafLifetime = 0;
unsigned leafInfluences = 0;
unsigned leafBones = 0;
unsigned leafChild = 0;
std::uint64_t leafModel = 0;
unsigned indexedN = 0;
unsigned submittedN = 0;
unsigned callBaseV = 0, callStartI = 0, callIndexCount = 0, callCountV = 0, callInst = 0;
float callWorld[16] = {};
bool paletteCaptured = false;
unsigned paletteBones = 0;
float paletteCurrent[128u * 12u] = {};

void fail(const char* why)
{
    if (!failed)
    {
        failed = true;
        failWhy = why;
    }
}

void resetLeaf()
{
    leafOpen = leafPending = false;
    leafSlot = leafLifetime = 0;
    leafInfluences = leafBones = 0;
    leafChild = 0;
    leafModel = 0;
    indexedN = submittedN = 0;
    callBaseV = callStartI = callIndexCount = callCountV = callInst = 0;
    paletteCaptured = false;
    paletteBones = 0;
}
} // namespace

void noteIndexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world)
{
    if (!session || failed || !leafOpen)
        return;
    if (leafPending)
    {
        fail("draw_overlap");
        return;
    }
    if (!world)
    {
        fail("null_world");
        return;
    }
    callBaseV = baseV;
    callStartI = startI;
    callIndexCount = indexCount;
    callCountV = countV;
    callInst = instCount;
    std::memcpy(callWorld, world, sizeof(callWorld));
    leafPending = true;
    ++indexedN;
}

void noteSubmitted()
{
    if (!session || failed || !leafOpen)
        return;
    if (!leafPending)
    {
        fail("unpaired_submitted");
        return;
    }
    leafPending = false;
    ++submittedN;
}

void notePalette(const float* current, const float* previous, unsigned boneCount)
{
    // Outside an open hands leaf this is a silent no-op: only the observed
    // immediate hand leaf contributes rows, from the real fill_array only.
    if (!session || failed || !leafOpen)
        return;
    if (paletteCaptured)
    {
        fail("palette_overlap");
        return;
    }
    if (!current || !previous)
    {
        fail("null_palette");
        return;
    }
    if (boneCount == 0u || boneCount > 128u || boneCount != leafBones)
    {
        fail("palette_bones");
        return;
    }
    std::memcpy(paletteCurrent, current, boneCount * 12u * sizeof(float));
    paletteCaptured = true;
    paletteBones = boneCount;
}

void begin(unsigned dev)
{
    if (!handsGate())
        return;
    if (session)
    {
        // Previous view never ended: close it out exactly like end() so its
        // row is still reported, then start fresh.
        if (leafOpen)
        {
            leafOpen = false;
            fail("leaf_open");
        }
        end();
    }
    session = true;
    failed = false;
    failWhy = nullptr;
    frame = dev;
    selected = 0;
    keyAcc = fnvOffset;
    resetLeaf();
    // D calls begin inside an active CHUDTransformHelper(true, true) scope,
    // so Device.mFullTransform is the real HUD transform here, bit for bit
    // the Device.mFullTransform_hud the producer packs.
    std::memcpy(hudProj, &Device.mFullTransform, sizeof(hudProj));
}

void leaf(dxRender_Visual* visual)
{
    if (!session || failed)
        return;
    if (leafOpen)
    {
        fail("leaf_nest");
        return;
    }
    leafOpen = true;
    leafPending = false;
    indexedN = submittedN = 0;
    paletteCaptured = false;
    paletteBones = 0;
    leafSlot = leafLifetime = 0;
    leafInfluences = leafBones = 0;
    leafChild = 0;
    leafModel = 0;
    if (!visual)
    {
        fail("leaf_visual");
        return;
    }
    const CSkeletonX* sx = smart_cast<CSkeletonX*>(visual);
    if (!sx)
    {
        fail("nonhand");
        return;
    }
    const unsigned influences = sx->skinInfluences();
    const unsigned bones = sx->skinBones();
    if (influences < 1u || influences > 4u)
    {
        fail("skin_influences");
        return;
    }
    if (bones < 1u || bones > 128u)
    {
        fail("skin_bones");
        return;
    }
    CKinematics* parent = sx->rigidParent();
    if (!parent)
    {
        fail("hand_parent");
        return;
    }
    unsigned lifetime = 0;
    const unsigned slot = levelHandSlot(static_cast<const void*>(parent->dcast_RenderVisual()), lifetime);
    if (slot != 1u && slot != 2u)
    {
        fail("nonhand");
        return;
    }
    if (lifetime == 0u)
    {
        fail("hand_lifetime");
        return;
    }
    const std::uint64_t model = level_rigid::modelHash(visual->getDebugName().c_str());
    if (model == 0u)
    {
        fail("model");
        return;
    }
    leafSlot = slot;
    leafLifetime = lifetime;
    leafInfluences = influences;
    leafBones = bones;
    leafChild = sx->rigidChild();
    leafModel = model;
}

void endLeaf()
{
    if (!session)
        return;
    if (!leafOpen)
    {
        fail("leaf_state");
        return;
    }
    leafOpen = false;
    leafPending = false;
    if (failed)
        return;
    if (leafSlot != 1u && leafSlot != 2u)
    {
        fail("nonhand");
        return;
    }
    // A hand leaf is exactly one actual indexed draw, confirmed submitted,
    // with the real fill_array palette captured: absent or extra indexed
    // calls, an unconfirmed draw or a missing palette fails closed.
    if (indexedN != 1 || submittedN != 1)
    {
        fail("draw_count");
        return;
    }
    if (callInst != 0)
    {
        fail("instanced");
        return;
    }
    if (callBaseV != 0)
    {
        fail("base");
        return;
    }
    if (callIndexCount == 0 || callCountV == 0)
    {
        fail("range");
        return;
    }
    if (!paletteCaptured || paletteBones != leafBones)
    {
        fail("palette");
        return;
    }
    // Frozen hands key row, the same word projection as the M2 skin
    // keyDigest: ordinal, slot, lifetime, modelLo, modelHi, child, first,
    // count, vertices, influences, boneCount, world[16], current palette.
    // The slot is the hands-scoped object identity (1/2), shared geometry
    // across slots stays valid because the slot disambiguates.
    std::uint32_t words[11];
    words[0] = selected;
    words[1] = leafSlot;
    words[2] = leafLifetime;
    words[3] = static_cast<std::uint32_t>(leafModel & 0xffffffffULL);
    words[4] = static_cast<std::uint32_t>(leafModel >> 32);
    words[5] = leafChild;
    words[6] = callStartI;
    words[7] = callIndexCount;
    words[8] = callCountV;
    words[9] = leafInfluences;
    words[10] = leafBones;
    for (int i = 0; i < 11; ++i)
        fnvWord(keyAcc, words[i]);
    std::uint32_t worldBits[16] = {};
    std::memcpy(worldBits, callWorld, sizeof(worldBits));
    for (int i = 0; i < 16; ++i)
        fnvWord(keyAcc, worldBits[i]);
    const unsigned floats = leafBones * 12u;
    for (unsigned i = 0; i < floats; ++i)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &paletteCurrent[i], sizeof(bits));
        fnvWord(keyAcc, bits);
    }
    ++selected;
}

void end()
{
    if (!session)
        return;
    if (leafOpen)
    {
        leafOpen = false;
        fail("leaf_open");
    }
    if (failed)
    {
        Msg("LEVELHANDSISSUE error %u main %s", frame, failWhy ? failWhy : "unknown");
    }
    else
    {
        // The 16 words are the snapshot HUD transform's IEEE bit patterns,
        // lowercase hex8 in matrix order, the same grammar as LEVELSKY.
        std::uint32_t projBits[16] = {};
        std::memcpy(projBits, hudProj, sizeof(projBits));
        Msg("LEVELHANDSISSUE %u main %u %016llx %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x",
            frame, selected, static_cast<unsigned long long>(keyAcc),
            projBits[0], projBits[1], projBits[2], projBits[3],
            projBits[4], projBits[5], projBits[6], projBits[7],
            projBits[8], projBits[9], projBits[10], projBits[11],
            projBits[12], projBits[13], projBits[14], projBits[15]);
    }
    session = false;
    resetLeaf();
}
} // namespace r4hands
namespace r4level {
namespace {
std::vector<VertexLayout> vbs[2];
std::vector<uint32_t> ibs[2];
std::vector<std::string> shaderNames;
std::vector<char> shaderUsed;
std::unordered_map<const void*, VisualMeta> visuals;
const char* blockKind = "";
unsigned blockFrame;
bool requestedCached, requested;
bool wantsInventory() {
    if (!requestedCached) {
        requestedCached = true;
        int argc = 0;
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
            for (int i = 1; i < argc; ++i) if (std::wcscmp(argv[i], L"-r4_level_inventory") == 0) requested = true;
            LocalFree(argv);
        }
    }
    return requested;
}
void printBuffers(unsigned set) {
    const char tag = set ? 'x' : 'n';
    Msg("LEVELINV buffers %c %u %u", tag, unsigned(vbs[set].size()), unsigned(ibs[set].size()));
    for (unsigned i = 0; i < vbs[set].size(); ++i) {
        const VertexLayout& v = vbs[set][i];
        std::string e;
        for (unsigned k = 0; k < v.elementCount && k < maxElements; ++k) {
            char b[64];
            std::snprintf(b, sizeof(b), "%ss%u:o%u:%s:%s%u", k ? ";" : "", unsigned(v.elements[k].stream), unsigned(v.elements[k].offset),
                typeName(v.elements[k].type), usageName(v.elements[k].usage), unsigned(v.elements[k].usageIndex));
            e += b;
        }
        Msg("LEVELINV vb %c %u %u %u %s%s", tag, i, v.vertexCount, v.stride, e.c_str(), v.truncated ? ";truncated" : "");
    }
    for (unsigned i = 0; i < ibs[set].size(); ++i) Msg("LEVELINV ib %c %u %u", tag, i, ibs[set][i]);
}
}
bool enabled() { return wantsInventory() && r4draw::levelInventory(); }
void beginVertexBuffers(bool alternate, uint32_t count) { vbs[alternate].assign(count, VertexLayout{}); }
void beginIndexBuffers(bool alternate, uint32_t count) { ibs[alternate].assign(count, 0u); }
void vertexBuffer(bool alternate, uint32_t id, const VertexLayout& layout) { if (id < vbs[alternate].size()) vbs[alternate][id] = layout; }
void indexBuffer(bool alternate, uint32_t id, uint32_t indexCount) { if (id < ibs[alternate].size()) ibs[alternate][id] = indexCount; }
void shader(uint32_t id, const char* name) {
    if (id >= shaderNames.size()) shaderNames.resize(id + 1);
    shaderNames[id] = name ? name : "";
}
void visual(const void* key, const VisualMeta& meta) { if (key) visuals[key] = meta; }
void unload() {
    liveUnload();
    vbs[0].clear(); vbs[1].clear(); ibs[0].clear(); ibs[1].clear();
    shaderNames.clear(); shaderUsed.clear(); visuals.clear();
}
void select(unsigned contextId, const Selection& s) {
    if (!active) return;
    if (contextId == CHW::IMM_CTX_ID) r4draw::levelSelect(s);
    else r4casters::levelSelect(contextId, s);
}
const VisualMeta* find(const void* key) {
    const auto it = visuals.find(key);
    return it == visuals.end() ? nullptr : &it->second;
}
void beginBlock(const char* kind, unsigned frame) {
    blockKind = kind; blockFrame = frame;
    shaderUsed.assign(shaderNames.size(), 0);
    Msg("LEVELINV begin %s %u %u", kind, frame, unsigned(visuals.size()));
}
// Tail fields: level type shader set vb ib baseV startI count lod lodCount winOff winVerts winTris range
void describe(char* buf, size_t n, const void* visual, const Selection& sel, unsigned baseV, unsigned startI, unsigned count) {
    const VisualMeta* m = visual ? find(visual) : nullptr;
    auto num = [](uint32_t v, char* o, size_t k) { if (v == unknown) std::snprintf(o, k, "-"); else std::snprintf(o, k, "%u", v); };
    char level[16], type[16], shader[16] = "-", vb[16] = "-", ib[16] = "-";
    num(m ? m->levelIndex : unknown, level, sizeof(level));
    num(m ? m->type : unknown, type, sizeof(type));
    const GeometryRef* g = nullptr;
    if (m) {
        if (m->shaderId) {
            std::snprintf(shader, sizeof(shader), "%u", m->shaderId);
            if (m->shaderId < shaderUsed.size()) shaderUsed[m->shaderId] = 1;
        }
        if (sel.valid && sel.set == GeomSet::normal && m->normal.valid) g = &m->normal;
        else if (sel.valid && sel.set == GeomSet::alternate && m->alternate.valid) g = &m->alternate;
    }
    if (g) { num(g->vbId, vb, sizeof(vb)); num(g->ibId, ib, sizeof(ib)); }
    const char* range = "unk";
    if (g) {
        bool ok = baseV == g->vBase && startI >= g->iBase && startI + count <= g->iBase + g->iCount;
        if (ok && sel.lodId >= 0) ok = startI == g->iBase + sel.windowOffset && count == sel.windowTris * 3;
        range = ok ? "ok" : "bad";
    }
    char lod[48] = "- -", win[64] = "- - -";
    if (sel.valid && sel.lodId >= 0) {
        std::snprintf(lod, sizeof(lod), "%d %u", sel.lodId, sel.lodCount);
        std::snprintf(win, sizeof(win), "%u %u %u", sel.windowOffset, sel.windowVerts, sel.windowTris);
    }
    std::snprintf(buf, n, "%s %s %s %c %s %s %u %u %u %s %s %s", level, type, shader,
        g ? (sel.set == GeomSet::normal ? 'n' : 'x') : '-', vb, ib, baseV, startI, count, lod, win, range);
}
void endBlock(const char* kind, unsigned frame, unsigned count) {
    for (unsigned i = 0; i < shaderUsed.size(); ++i)
        if (shaderUsed[i]) Msg("LEVELINV shader %u %s", i, shaderNames[i].c_str());
    if (std::strcmp(kind, "draw") == 0) { printBuffers(0); printBuffers(1); }
    Msg("LEVELINV end %s %u %u", kind, frame, count);
}
}
#else
namespace r4draw {
bool selected(unsigned) { return false; } bool snapshotEnabled() { return false; } bool levelInventory() { return false; } void levelSelect(const r4level::Selection&) {} unsigned objectId(const void*) { return 0; }
void begin(unsigned, bool) {} void graph(bool) {} void endGraph() {}
void leaf(const void*, const void*, unsigned, bool) {} void leafBounds(float, float, float, float, float, float) {} bool boundsEnabled() { return false; } void endLeaf() {} void dynamicLeaf(const r4dyninv::Begin&) {} void endDynamicLeaf() {} void submitted() {}
bool indexed(const void*, const void*, const void*, unsigned, unsigned, unsigned, unsigned, unsigned, bool, unsigned) { return false; }
void treePostRender(unsigned, const void*, unsigned, unsigned, const level_geometry::GeometryRef&,
    const level_geometry::Selection&, const void*, const void*, unsigned, unsigned, unsigned,
    unsigned, unsigned, const FloraVertData* const*, unsigned) {}
bool treeIssueActive() { return false; }
bool freezeCandidate(unsigned&, unsigned&, bool&) { return false; }
void armSource(unsigned) {} bool sourceCandidate(unsigned&, unsigned, unsigned, unsigned, unsigned, unsigned) { return false; } void disarmSource() {}
void beginLens(unsigned) {} void endLens() {} bool lensActive() { return false; }
bool lensCandidate(unsigned&, unsigned&) { return false; }
void armLight(bool immediate) {}
bool lightCandidate(unsigned&, unsigned, unsigned, unsigned, unsigned, unsigned) { return false; }
void disarmLight() {}
void attach(unsigned) {}
bool freezePipView() { return false; }
void nonIndexed() {} void finish() {} void cancel() {} void endFrame(unsigned) {} void endFrameComplete(bool) {} void shutdown() {}
bool collectStaticLevelView(bool, level_view::View& outView, unsigned& outSourceCount,
    level_view::ExclusionCounts& outStats, std::string& outError) {
    outView.draws.clear();
    outSourceCount = 0;
    outStats = level_view::ExclusionCounts{};
    outError = "capture_disabled_in_build";
    return false;
}
}
// N6 M1 G: non-capture builds keep the observer linked but inert. G: Muse Spark 1.3.
namespace r4rigid {
void begin(std::uint32_t, bool) {}
void leaf(IRenderable*, dxRender_Visual*) {}
void endLeaf() {}
void end() {}
void indexed(unsigned, unsigned, unsigned, unsigned, unsigned, const float*) {}
void submitted() {}
void skinPalette(const float*, const float*, unsigned) {}
}
// N6 M3 F: non-capture builds keep the hands observer linked but inert. F: Muse Spark 1.3.
namespace r4hands {
void begin(unsigned) {}
void leaf(dxRender_Visual*) {}
void endLeaf() {}
void end() {}
}
namespace r4level {
bool enabled() { return false; }
void beginVertexBuffers(bool, uint32_t) {} void beginIndexBuffers(bool, uint32_t) {} void vertexBuffer(bool, uint32_t, const VertexLayout&) {} void indexBuffer(bool, uint32_t, uint32_t) {}
void shader(uint32_t, const char*) {} void visual(const void*, const VisualMeta&) {} void unload() {} void select(unsigned, const Selection&) {}
const VisualMeta* find(const void*) { return nullptr; }
void beginBlock(const char*, unsigned) {} void describe(char* b, size_t n, const void*, const Selection&, unsigned, unsigned, unsigned) { if (n) b[0] = 0; }
void endBlock(const char*, unsigned, unsigned) {}
}
#endif

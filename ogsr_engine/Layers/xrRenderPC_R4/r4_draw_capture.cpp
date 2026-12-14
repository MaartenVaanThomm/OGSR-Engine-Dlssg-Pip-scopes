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

#include "../../Include/level_object_lifetime.h" // N6.1: gameplay object lifetime
#include "../../Include/level_rigid.h" // N6.1: modelHash
#include "../../Include/level_hand_identity.h" // N6.3: arm slot + pair lifetime for the hands observer
#include "../../xr_3da/vk_startup.h" // N6.1: -r4_rigid gate
#include "../../xr_3da/xr_object.h" // N6.1: CObject::ID via render-layer smart_cast
#include "../xrRender/FBasicVisual.h" // N6.1: dxRender_Visual::getDebugName
#include "../xrRender/SkeletonX.h" // N6.1: CSkeletonX rigid accessors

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
bool mainOnlyMode; // -r4_main_only reserves the two PiP slots without exporting them.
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
        else if (std::wcscmp(argv[i], L"-r4_main_only") == 0) mainOnlyMode = true;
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
    if (mainOnlyMode && (!capture || !inventory || !snapshot || !stationaryMode || !ordered || motion || light || pip || lens || link)) {
        fail("main_only_configuration"); return;
    }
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
    for (unsigned s = mainOnlyMode ? 2u : 0u; s < 4; ++s) {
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
bool mainOnly() { return mainOnlyMode; }
bool levelInventory() { init(); return inventoryMode; }
void levelSelect(const r4level::Selection& s) { if (inventoryMode && active && inLeaf) leafSel = s; }
unsigned objectId(const void* visual) { return internVisual(visual); }
void begin(unsigned frame, bool pip) {
    init();
    if (!enabled || done) return;
    if (active) {
        if (!inView && scopeCount == 2 && !pip && frame == captureFrame) { inView = mainView = true; return; }
        fail("interrupted_frame"); return;
    }
    if (mainOnlyMode && pip) { fail("unexpected_pip"); return; }
    if (!mainOnlyMode && !pip) return;
    if (stationaryMode) {
        if (!r4_stationary::startFrame || frame != r4_stationary::startFrame + drawOffset + (motionMode && motionFrame ? 1 : 0)) return;
    } else if (++pipCount < 60) return;
    active = inView = true; mainView = mainOnlyMode;
    captureFrame = frame; scopeCount = mainOnlyMode ? 2u : 0u; recordCount = 0;
    dynCount = 0; dynOpen = false;
    if (motionMode && !motionFrame) { motionFrame = frame; Msg("R4MOTION begin %u", frame); }
    std::memset(scopes, 0, sizeof(scopes));
}
void graph(bool dynamic) {
    if (!active) return;
    if (!inView || inGraph || inLeaf || scopeCount >= 4 ||
        (scopeCount % 2 != static_cast<unsigned>(dynamic)) ||
        (mainView ? scopeCount < 2 : scopeCount >= 2)) { fail("graph_state"); return; }
    scopes[scopeCount].first = recordCount;
    ++scopeCount; inGraph = true;
}
void endGraph() {
    if (!active) return;
    if (!inView || !inGraph || inLeaf) { fail("graph_state"); return; }
    const Scope& scope = scopes[scopeCount - 1];
    if (scope.count != scope.submitted) { fail("count_mismatch"); return; }
    inGraph = false;
}
void leaf(const void* visual, const void* pass, unsigned passIndex, bool normal) {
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
    if (!active || !inGraph) return;
    if (!inView || !inGraph) { fail("submission_state"); return; }
    if (scopes[scopeCount - 1].submitted == maxRecords) { fail("submission_overflow"); return; }
    ++scopes[scopeCount - 1].submitted;
}
bool indexed(const void* vb, const void* ib, const void* layout, unsigned stride, unsigned topology,
    unsigned baseV, unsigned startI, unsigned indexCount, bool instanced) {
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
void cancel() { if (active) fail("cancelled"); }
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
    mainOnlyMode = boundsMode = leafHasBox = inventoryMode = false;
    r4level::active = false;
    visualTableReady = false;
    drawOffset = 64;
    pipCount = captureFrame = scopeCount = recordCount = 0;
    dynCount = 0; dynOpen = false;
    errorReason = nullptr;
}
}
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

// N6.1 independent R4 control observer (ported from DX12 N6 M1 06b78850d, Muse
// Spark 1.3). The R4 dynamic render graph brackets each control view with
// begin/end and each pass-0 item.pVisual->Render with leaf/endLeaf; this TU
// taps CBackend for the actual indexed range, world matrix and submission
// confirmation. Identity (object id, lifetime, model hash, child, bone) is
// resolved independently from the leaf object/visual, never inferred from the
// producer. Guarded by the exact -r4_rigid gate; every other mode is a silent
// no-op. Ported by Claude Sonnet 5.5.
// N6.2: the same brackets observe the multi-bone skin leaves of the exact -r4_skin
// run (DX12 N6 M2 070a99a90 observer by Muse Spark 1.3, ported by Claude Sonnet
// 5.5): identity from the leaf's own accessors, the actual indexed range and
// world matrix from the backend tap, the actual CPU palette from skinPalette().
namespace r4rigid {
namespace {
bool gateOn() { return vk_startup::options.rigid && vk_startup::options.liveReference; }
// -r4_skin on top of -r4_rigid. Select() guarantees the pairing; the live
// reference flag keeps the VK route (which never runs this observer) out.
bool skinOn() { return gateOn() && vk_startup::options.skin; }

bool session = false;
bool failed = false;
const char* failWhy = nullptr;
std::uint32_t frame = 0;
bool pip = false;
std::vector<Row> rows;
std::vector<vk_skin::IssueRow> skinRows;

bool leafOpen = false;
bool leafIgnored = false;
bool leafPending = false;
const CObject* leafObject = nullptr;
dxRender_Visual* leafVisual = nullptr;
const CSkeletonX* leafSkeleton = nullptr;
unsigned indexedN = 0;
unsigned submittedN = 0;
// N6.2: per-leaf skin identity from the leaf's accessors plus the palette copy
// taken right after the real fill_array. Fixed 128-bone blocks: a part above the
// paired profile fails the view, it is never truncated.
bool leafSkin = false;
unsigned leafInfluences = 0;
unsigned leafBones = 0;
bool skinCaptured = false;
unsigned skinCapturedBones = 0;
float skinCurrent[128u * 12u] = {};

struct Call
{
    unsigned baseV = 0, startI = 0, indexCount = 0, countV = 0, inst = 0;
    float world[16] = {};
};
Call call;

Observation last;
bool haveLast = false;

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
    if (!gateOn())
        return;
    if (haveLast && last.dev == dev)
    {
        // A second dynamic graph pass for the same device frame: the closed
        // observation can no longer be trusted. Fail closed.
        last.failed = true;
        last.why = "duplicate_view";
        last.rows.clear();
        last.skinRows.clear();
        return;
    }
    if (session)
    {
        // Previous view never ended: close it out exactly like end() so its
        // observation is still published, then start fresh.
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
    rows.clear();
    skinRows.clear();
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
        return; // not a skeleton: independent ignore, no row contribution
    if (!sx->rigidSingle())
    {
        // N6.2: a multi-bone skeleton. Without -r4_skin it keeps the N6.1 ignore.
        // With it a non-hardware mode or an over-profile bone count fails the
        // view closed exactly like the producer (never truncated, never skipped).
        if (!skinOn())
            return;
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
        const CObject* skinObject = object ? smart_cast<CObject*>(object) : nullptr;
        if (!skinObject)
        {
            fail("leaf_object");
            return;
        }
        leafIgnored = false;
        leafSkin = true;
        leafObject = skinObject;
        leafVisual = visual;
        leafSkeleton = sx;
        leafInfluences = influences;
        leafBones = bones;
        return;
    }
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
    if (leafSkin)
    {
        // N6.2: the skin key row over the actual call. Palette rows are the CPU
        // copy taken right after the real fill_array; world and range are the
        // actual backend tap values; submission is confirmed above.
        if (!skinCaptured || skinCapturedBones != leafBones)
        {
            fail("palette");
            return;
        }
        const unsigned skinObject = leafObject->ID();
        if (skinObject >= 0xffff)
        {
            fail("object");
            return;
        }
        const unsigned skinLifetime = levelObjectLifetime(leafObject);
        if (skinLifetime == 0)
        {
            fail("lifetime");
            return;
        }
        const std::uint64_t skinModel = level_rigid::modelHash(leafVisual->getDebugName().c_str());
        if (skinModel == 0)
        {
            fail("model");
            return;
        }
        vk_skin::IssueRow skinRow;
        skinRow.head[0] = static_cast<std::uint32_t>(skinRows.size());
        skinRow.head[1] = skinObject;
        skinRow.head[2] = skinLifetime;
        skinRow.head[3] = static_cast<std::uint32_t>(skinModel & 0xffffffffULL);
        skinRow.head[4] = static_cast<std::uint32_t>(skinModel >> 32);
        skinRow.head[5] = leafSkeleton->rigidChild();
        skinRow.head[6] = call.startI;
        skinRow.head[7] = call.indexCount;
        skinRow.head[8] = call.countV;
        skinRow.head[9] = leafInfluences;
        skinRow.head[10] = leafBones;
        std::memcpy(skinRow.world.data(), call.world, sizeof(call.world));
        const unsigned floats = leafBones * 12u;
        skinRow.palette.resize(floats);
        std::memcpy(skinRow.palette.data(), skinCurrent, floats * sizeof(float));
        skinRows.push_back(std::move(skinRow));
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
    Row row{};
    row[0] = static_cast<std::uint32_t>(rows.size());
    row[1] = object;
    row[2] = lifetime;
    row[3] = static_cast<std::uint32_t>(model & 0xffffffffULL);
    row[4] = static_cast<std::uint32_t>(model >> 32);
    row[5] = leafSkeleton->rigidChild();
    row[6] = leafSkeleton->rigidBone();
    row[7] = call.startI;
    row[8] = call.indexCount;
    row[9] = call.countV;
    std::memcpy(&row[10], call.world, 16 * sizeof(float));
    rows.push_back(row);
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
    last = Observation{};
    last.dev = frame;
    last.pip = pip;
    last.failed = failed;
    last.why = failWhy;
    if (!failed)
    {
        last.rows = rows;
        last.skinRows = std::move(skinRows);
    }
    haveLast = true;
    session = false;
    rows.clear();
    skinRows.clear();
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
    // Outside an open skin leaf (HUD draws, shadow/deferred contexts, or a run
    // without -r4_skin) this is a silent no-op: only the observed immediate leaf
    // contributes a row.
    r4hands::notePalette(current, previous, boneCount); // N6.3: separate hands session, same tap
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
    skinCaptured = true;
    skinCapturedBones = boneCount;
}

bool take(std::uint32_t dev, Observation& out)
{
    if (!haveLast || last.dev != dev)
        return false;
    out = std::move(last);
    last = Observation{};
    haveLast = false;
    return true;
}

void indexed(unsigned baseV, unsigned startI, unsigned indexCount, unsigned countV, unsigned instCount, const float* world)
{
    // N6.3: feed the separate hands session first; a silent no-op unless a hand
    // leaf is open (the hand pass runs outside the rigid view bracket).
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
    r4hands::noteSubmitted(); // N6.3: silent no-op unless a hand leaf is open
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

// N6.3 independent R4 control observer for the first-person hands issue row
// (ported from DX12 N6 M3 F, Muse Spark 1.3 at 87e2feb47; port by Claude Sonnet
// 5.5, claude-sonnet-5-5, 14 December 2026). The hand traversal in
// r__dsgraph_render.cpp brackets the control hand view with begin/end (inside an
// active CHUDTransformHelper(true, true) scope) and each accepted hand part's
// real item.pVisual->Render with leaf/endLeaf; the r4rigid backend taps above
// forward the actual indexed range, world matrix, submission confirmation and
// the real fill_array palette to this separate session. Identity (arm slot 1/2,
// pair lifetime) is resolved here from levelHandSlot on the leaf's CKinematics
// parent, never from the producer or the diagnostic. Active only for the exact
// matched hands control; every other mode is a silent no-op. The closed view is
// handed to cordon_hands.h as ordered rows plus the HUD projection bits; the
// failure closes to a token, never to a silent wrong hash.
namespace r4hands {
namespace {
bool gateOn() { return vk_startup::options.hands && vk_startup::options.matchedRigidControl(); }

bool session = false;
bool failed = false;
const char* failWhy = nullptr;
std::uint32_t frame = 0;
std::uint32_t hudProjection[16] = {};
std::vector<vk_skin::IssueRow> rows;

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
struct Call
{
    unsigned baseV = 0, startI = 0, indexCount = 0, countV = 0, inst = 0;
    float world[16] = {};
};
Call call;
bool paletteCaptured = false;
unsigned paletteBones = 0;
float paletteCurrent[128u * 12u] = {};

Observation last;
bool haveLast = false;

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
    call = Call{};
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
    // Outside an open hand leaf this is a silent no-op: only the observed
    // immediate hand leaf contributes a row, from the real fill_array only.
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

void begin(std::uint32_t dev)
{
    if (!gateOn())
        return;
    if (haveLast && last.dev == dev)
    {
        // A second hand pass for the same device frame: the closed observation
        // can no longer be trusted. Fail closed.
        last.failed = true;
        last.why = "duplicate_view";
        last.rows.clear();
        return;
    }
    if (session)
    {
        // Previous view never ended: close it out exactly like end() so its
        // observation is still published, then start fresh.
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
    rows.clear();
    resetLeaf();
    // The caller opened the CHUDTransformHelper(true, true) scope, so
    // Device.mFullTransform is the real HUD transform here, bit for bit the
    // Device.mFullTransform_hud the producer snapshots.
    std::memcpy(hudProjection, &Device.mFullTransform, sizeof(hudProjection));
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
    resetLeaf();
    leafOpen = true;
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
    // A hand leaf is exactly one actual indexed draw, confirmed submitted, with
    // the real fill_array palette captured: absent or extra indexed calls, an
    // unconfirmed draw or a missing palette fails closed.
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
    if (!paletteCaptured || paletteBones != leafBones)
    {
        fail("palette");
        return;
    }
    // The skin key row over the actual call: ordinal, slot, lifetime, model
    // low/high, child, first, count, vertices, influences, bone count, the 16
    // world floats and the current palette. The slot is the hands-scoped object
    // identity (1/2): two slots sharing geometry stay distinct.
    vk_skin::IssueRow row;
    row.head[0] = static_cast<std::uint32_t>(rows.size());
    row.head[1] = leafSlot;
    row.head[2] = leafLifetime;
    row.head[3] = static_cast<std::uint32_t>(leafModel & 0xffffffffULL);
    row.head[4] = static_cast<std::uint32_t>(leafModel >> 32);
    row.head[5] = leafChild;
    row.head[6] = call.startI;
    row.head[7] = call.indexCount;
    row.head[8] = call.countV;
    row.head[9] = leafInfluences;
    row.head[10] = leafBones;
    std::memcpy(row.world.data(), call.world, sizeof(call.world));
    const unsigned floats = leafBones * 12u;
    row.palette.resize(floats);
    std::memcpy(row.palette.data(), paletteCurrent, floats * sizeof(float));
    rows.push_back(std::move(row));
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
    last = Observation{};
    last.dev = frame;
    last.failed = failed;
    last.why = failWhy;
    std::memcpy(last.projection, hudProjection, sizeof(last.projection));
    if (!failed)
        last.rows = std::move(rows);
    haveLast = true;
    session = false;
    rows.clear();
    resetLeaf();
}

bool take(std::uint32_t dev, Observation& out)
{
    if (!haveLast || last.dev != dev)
        return false;
    out = std::move(last);
    last = Observation{};
    haveLast = false;
    return true;
}
} // namespace r4hands
#else
namespace r4draw {
bool selected(unsigned) { return false; } bool snapshotEnabled() { return false; } bool mainOnly() { return false; } bool levelInventory() { return false; } void levelSelect(const r4level::Selection&) {} unsigned objectId(const void*) { return 0; }
void begin(unsigned, bool) {} void graph(bool) {} void endGraph() {}
void leaf(const void*, const void*, unsigned, bool) {} void leafBounds(float, float, float, float, float, float) {} bool boundsEnabled() { return false; } void endLeaf() {} void dynamicLeaf(const r4dyninv::Begin&) {} void endDynamicLeaf() {} void submitted() {}
bool indexed(const void*, const void*, const void*, unsigned, unsigned, unsigned, unsigned, unsigned, bool) { return false; }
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
}
// N6.1: non-capture builds keep the observer linked but inert. Claude Sonnet 5.5.
namespace r4rigid {
void begin(std::uint32_t, bool) {}
void leaf(IRenderable*, dxRender_Visual*) {}
void endLeaf() {}
void end() {}
void indexed(unsigned, unsigned, unsigned, unsigned, unsigned, const float*) {}
void submitted() {}
void skinPalette(const float*, const float*, unsigned) {}
bool take(std::uint32_t, Observation&) { return false; }
}
// N6.3: non-capture builds keep the hands observer linked but inert. Claude Sonnet 5.5.
namespace r4hands {
void begin(std::uint32_t) {}
void leaf(dxRender_Visual*) {}
void endLeaf() {}
void end() {}
void noteIndexed(unsigned, unsigned, unsigned, unsigned, unsigned, const float*) {}
void noteSubmitted() {}
void notePalette(const float*, const float*, unsigned) {}
bool take(std::uint32_t, Observation&) { return false; }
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

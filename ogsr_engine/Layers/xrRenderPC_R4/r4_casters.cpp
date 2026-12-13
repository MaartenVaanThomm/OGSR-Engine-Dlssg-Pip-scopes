#ifndef R4CASTERS_CPU_TEST
#include "stdafx.h"
#include "r4_snapshot.h"
#include "r4_draw_capture.h"
#else
void Msg(const char*, ...);
#endif
#include "r4_casters.h"
#include "r4_level_inventory.h"
#include <unordered_map>
#include <cstdint>

namespace r4draw { unsigned objectId(const void* visual); }
namespace r4casters {
namespace {
constexpr unsigned contextLimit = 64, recordLimit = 8192, listLimit = 16, playLimit = 16;
struct Record {
    const void *visual, *pass, *layout, *vb, *ib;
    unsigned stride, topology, baseV, startI, count, passIndex, snapshot;
    const char* reason;
    // -r4_level_inventory side data (filled for every record, fallbacks included)
    const void* invVisual;
    r4level::Selection sel;
    unsigned invPass, invBase, invStart, invCount;
    // Focused attribution for the 'missing' reason below: bitmask of which leaf/buffer
    // check failed (1 = outside any leaf, 2 = null leaf visual, 4 = null leaf pass,
    // 8 = null vb, 16 = null ib, 32 = null layout). Zero for every other record.
    // The draw's own topology/stride/range are copied into the fields above so the
    // inventory-only R4CASTMISS line can report them. Classification is unchanged.
    unsigned missCause{};
};
struct List {
    const void* token;
    unsigned first, count, submitted, cascade, generation;
    bool pip, released;
};
struct Context {
    Record records[recordLimit]; List lists[listLimit];
    unsigned count, listCount, first, submissions, cascade, passIndex;
    const void *visual, *pass;
    r4level::Selection sel;
    bool active, sealed, inLeaf, normal, accumulating, pip, snapshot;
    const char* error;
};
struct Play { unsigned ctx, list; };
Context contexts[contextLimit];
Play plays[playLimit];
unsigned frame, playCount;
bool started;
const char* error;
void fail(Context& c, const char* reason) { if (!c.error) c.error = reason; }
Context* get(unsigned ctx) { return ctx < contextLimit ? &contexts[ctx] : nullptr; }
void add(Context& c, Record r) {
    if (c.count == recordLimit) { fail(c, "record_overflow"); return; }
    c.records[c.count++] = r;
}
void reset() {
    for (auto& c : contexts) {
        c.count = c.listCount = c.first = c.submissions = c.cascade = c.passIndex = 0;
        c.visual = c.pass = nullptr;
        c.active = c.sealed = c.inLeaf = c.normal = c.accumulating = c.pip = false;
        c.error = nullptr;
    }
    frame = playCount = 0; started = false; error = nullptr;
}
}
void prepare(unsigned f, bool pip, unsigned cascade, unsigned ctx) {
    if (!started) { started = true; frame = f; }
    if (f != frame) { if (!error) error = "frame_mismatch"; return; }
    Context* c = get(ctx);
    if (!c) { if (!error) error = "context_overflow"; return; }
    if (c->active || cascade > 2 || c->listCount == listLimit) {
        fail(*c, "prepare_state"); return;
    }
    c->active = true; c->sealed = false; c->inLeaf = false; c->accumulating = false;
#ifndef R4CASTERS_CPU_TEST
    c->snapshot = r4draw::snapshotEnabled();
#else
    c->snapshot = false;
#endif
    c->pip = pip; c->cascade = cascade; c->first = c->count; c->submissions = 0;
}
void accumulation(unsigned ctx) { auto c = get(ctx); if (c && c->active && !c->sealed) c->accumulating = true; }
void leaf(unsigned ctx, const void* visual, const void* pass, unsigned passIndex, bool normal) {
    auto c = get(ctx); if (!c || !c->active || c->sealed) return;
    if (c->inLeaf) { fail(*c, "leaf_state"); return; }
    c->inLeaf = true; c->sel = r4level::Selection{}; c->visual = visual; c->pass = pass; c->passIndex = passIndex; c->normal = normal;
}
void endLeaf(unsigned ctx) {
    auto c = get(ctx); if (!c || !c->active || c->sealed) return;
    if (!c->inLeaf) { fail(*c, "leaf_state"); return; } c->inLeaf = false;
}
void submitted(unsigned ctx) {
    auto c = get(ctx); if (!c || !c->active || c->sealed) return;
    if (c->submissions == recordLimit) fail(*c, "submission_overflow"); else ++c->submissions;
}
bool indexed(unsigned ctx, const void* vb, const void* ib, const void* layout, unsigned stride,
    unsigned topology, unsigned baseV, unsigned startI, unsigned indexCount, bool instanced) {
    auto c = get(ctx); if (!c || !c->active || c->sealed) return false;
    Record r{};
    if (c->accumulating) r.reason = "accumulation";
    else if (instanced) r.reason = "instanced";
    else if (!c->inLeaf || !c->visual || !c->pass || !vb || !ib || !layout)
    {
        r.reason = "missing";
        // Focused A/A attribution: record which check failed and the draw's own
        // geometry. The reason, counts and downstream snapshots are unchanged.
        unsigned cause = 0;
        if (!c->inLeaf) cause |= 1u;
        if (!c->visual) cause |= 2u;
        if (!c->pass) cause |= 4u;
        if (!vb) cause |= 8u;
        if (!ib) cause |= 16u;
        if (!layout) cause |= 32u;
        r.missCause = cause;
        r.topology = topology; r.stride = stride;
        r.baseV = baseV; r.startI = startI; r.count = indexCount;
    }
    else if (!c->normal || !stride || !indexCount || topology < 1 || topology > 5) r.reason = "unsupported";
    else { r.visual = c->visual; r.pass = c->pass; r.passIndex = c->passIndex;
        r.vb = vb; r.ib = ib; r.layout = layout; r.stride = stride; r.topology = topology;
        r.baseV = baseV; r.startI = startI; r.count = indexCount; }
    const unsigned before = c->count;
#ifndef R4CASTERS_CPU_TEST
    if (r4level::active && c->count < recordLimit) {
        r.invVisual = c->inLeaf ? c->visual : nullptr; r.sel = c->sel;
        r.invPass = c->inLeaf ? c->passIndex : 0; r.invBase = baseV; r.invStart = startI; r.invCount = indexCount;
    }
#endif
    add(*c, r);
    return c->snapshot && !r.reason && c->count != before;
}
void attach(unsigned ctx, unsigned handle) { contexts[ctx].records[contexts[ctx].count - 1].snapshot = handle; }
void nonIndexed(unsigned ctx) {
    auto c = get(ctx); if (!c || !c->active || c->sealed) return;
    Record r{}; r.reason = c->accumulating ? "accumulation" : "nonindexed";
#ifndef R4CASTERS_CPU_TEST
    if (r4level::active) { r.invVisual = c->inLeaf ? c->visual : nullptr; r.sel = c->sel; r.invPass = c->inLeaf ? c->passIndex : 0; }
#endif
    add(*c, r);
}
void levelSelect(unsigned ctx, const r4level::Selection& s) {
    auto c = get(ctx); if (c && c->active && !c->sealed && c->inLeaf) c->sel = s;
}
void seal(unsigned ctx, const void* list) {
    auto c = get(ctx); if (!c || !c->active) return;
    if (c->sealed || c->inLeaf || !list || c->listCount == listLimit || c->submissions != c->count - c->first) {
        fail(*c, "seal_state"); return;
    }
    for (unsigned i = 0; i < c->listCount; ++i)
        if (!c->lists[i].released && c->lists[i].token == list) { fail(*c, "list_identity"); return; }
    c->lists[c->listCount++] = List{list, c->first, c->count - c->first, c->submissions, c->cascade, 0, c->pip, false};
    c->sealed = true;
}
void executed(unsigned ctx, const void* list) {
    auto c = get(ctx); if (!c || !c->active) return;
    if (!c->sealed || !list || c->lists[c->listCount - 1].token != list || playCount == playLimit) {
        fail(*c, "execution_state"); return;
    }
    auto& l = c->lists[c->listCount - 1];
    if (!l.generation) l.generation = playCount + 1;
    plays[playCount++] = Play{ctx, c->listCount - 1};
}
void release(unsigned ctx) {
    auto c = get(ctx); if (!c || !c->active) return;
    if (!c->sealed) { fail(*c, "release_state"); c->active = false; return; }
    c->lists[c->listCount - 1].released = true; c->active = false;
}
bool endFrame() {
    if (!started) return false;
    for (auto& c : contexts) {
        if (!error && c.error) error = c.error;
        if (!error && c.active) error = "unfinished_list";
    }
    if (!error && playCount != 6) error = "play_count";
    if (!error) for (unsigned i = 0; i < 6; ++i) {
        const auto& l = contexts[plays[i].ctx].lists[plays[i].list];
        if (l.pip != (i < 3) || l.cascade != i % 3 || l.generation != i + 1 || !l.released) {
            error = "play_order"; break;
        }
    }
    // Resolve every object before printing a block; a missing opaque ID fails closed.
    std::unordered_map<const void*, unsigned> objects;
    if (!error) for (unsigned i = 0; i < 6 && !error; ++i) {
        auto& c = contexts[plays[i].ctx]; const auto& l = c.lists[plays[i].list];
        for (unsigned j = l.first; j < l.first + l.count; ++j) {
            const auto& r = c.records[j]; if (r.reason || objects.count(r.visual)) continue;
            unsigned id = r4draw::objectId(r.visual);
            if (!id) { error = "object_id"; break; } objects.emplace(r.visual, id);
        }
    }
    if (error) { Msg("R4CAST error %s", error); reset(); return false; }
    std::unordered_map<const void*, unsigned> materials, layouts, vbs, ibs;
    auto id = [](std::unordered_map<const void*, unsigned>& map, const void* p) {
        auto result = map.emplace(p, static_cast<unsigned>(map.size() + 1)); return result.first->second;
    };
    unsigned total = 0;
    Msg("R4CAST begin %u", frame);
    for (unsigned i = 0; i < 6; ++i) {
        auto& c = contexts[plays[i].ctx]; const auto& l = c.lists[plays[i].list];
        Msg("R4CAST list %s %u %u %u", l.pip ? "pip" : "main", l.cascade, l.generation, l.submitted);
        for (unsigned j = l.first; j < l.first + l.count; ++j) {
            const auto& r = c.records[j]; ++total;
            if (r.reason) { Msg("R4CAST fallback %s", r.reason); continue; }
            const unsigned object = objects.find(r.visual)->second, material = id(materials, r.pass);
            Msg("R4CAST draw %u %u %u %u %u %u %u %u %u %u %u", object,
                material, id(layouts, r.layout), id(vbs, r.vb), id(ibs, r.ib),
                r.stride, r.topology, r.baseV, r.startI, r.count, r.passIndex);
#ifndef R4CASTERS_CPU_TEST
            if (c.snapshot) r4snapshot::emit(r.snapshot, object, material, r.passIndex);
#endif
        }
    }
    Msg("R4CAST end %u %u", frame, total);
#ifndef R4CASTERS_CPU_TEST
    if (r4level::active) {
        // Separate block after R4CAST. Ordinal counts every record of the list (fallbacks
        // included) so it aligns with the R4CAST lines; static caster visuals only appear
        // when their leaf hook ran, dynamic ones carry no registry entry (level "-").
        r4level::beginBlock("cast", frame);
        for (unsigned i = 0; i < 6; ++i) {
            auto& c = contexts[plays[i].ctx]; const auto& l = c.lists[plays[i].list];
            for (unsigned j = l.first; j < l.first + l.count; ++j) {
                const auto& r = c.records[j]; char tail[256];
                r4level::describe(tail, sizeof(tail), r.invVisual, r.sel, r.invBase, r.invStart, r.invCount);
                Msg("LEVELINV cast %s %u %u %u %s %u %s", l.pip ? "pip" : "main", l.cascade, l.generation, j - l.first,
                    r.reason ? r.reason : "ok", r.invPass, tail);
            }
        }
        r4level::endBlock("cast", frame, total);
        // Focused attribution for 'missing' submissions (e.g. the A/A delta in main
        // cascade 2): which leaf/buffer check failed and the draw's own D3D geometry.
        // Ordinal matches the LEVELINV cast block above. Inventory-only: no new output
        // and no behavior change without -r4_level_inventory, and no draw is excluded
        // or reclassified either way.
        unsigned misses = 0;
        for (unsigned i = 0; i < 6; ++i)
        {
            auto& c = contexts[plays[i].ctx]; const auto& l = c.lists[plays[i].list];
            for (unsigned j = l.first; j < l.first + l.count; ++j)
                if (c.records[j].missCause != 0)
                    ++misses;
        }
        Msg("R4CASTMISS begin %u %u", frame, misses);
        for (unsigned i = 0; i < 6; ++i)
        {
            auto& c = contexts[plays[i].ctx]; const auto& l = c.lists[plays[i].list];
            for (unsigned j = l.first; j < l.first + l.count; ++j)
            {
                const auto& r = c.records[j];
                if (r.missCause == 0)
                    continue;
                Msg("R4CASTMISS %s %u %u %u %u %u %u %u %u %u", l.pip ? "pip" : "main", l.cascade, l.generation,
                    j - l.first, r.missCause, r.topology, r.stride, r.baseV, r.startI, r.count);
            }
        }
        Msg("R4CASTMISS end %u %u", frame, misses);
    }
#endif
    reset(); return true;
}
void shutdown() { reset(); }
}

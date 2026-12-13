#pragma once
// Opt-in: prepare only selected stationary captures, after allocating the context.
// One writer per context; prepare, execution, release, endFrame and shutdown run
// on the controlling thread with the renderer's existing joins. seal runs on the
// context writer after successful Finish. executed/release follow actual calls.
// endFrame must follow r4draw::endFrame so objectId has its frame-local IDs.
// A list must be released before its context is prepared again. Contexts outside
// [0, 64) and storage exhaustion invalidate the capture. No pointer is exported.
// With -r4_level_inventory a DYNINV block with per-submission identity for actual
// dynamic caster draws follows the R4CAST block; see r4_dynamic_inventory.h.
// Implementation: OpenAI gpt-6.1-terra (Codex); dynamic identity: Muse Spark 1.3.
#include "r4_level_inventory.h"
#include "r4_dynamic_inventory.h"
namespace r4casters {
void prepare(unsigned frame, bool pip, unsigned cascade, unsigned ctx);
void accumulation(unsigned ctx);
void leaf(unsigned ctx, const void* visual, const void* pass, unsigned passIndex, bool normal);
void endLeaf(unsigned ctx);
void dynamicLeaf(unsigned ctx, const r4dyninv::Begin& b); // narrow dynamic bracket; no-op unless capturing with -r4_level_inventory
void endDynamicLeaf(unsigned ctx);
void submitted(unsigned ctx);
bool indexed(unsigned ctx, const void* vb, const void* ib, const void* layout, unsigned stride,
    unsigned topology, unsigned baseV, unsigned startI, unsigned indexCount, bool instanced);
void attach(unsigned ctx, unsigned handle);
void levelSelect(unsigned ctx, const r4level::Selection& s); // -r4_level_inventory only
void nonIndexed(unsigned ctx);
void seal(unsigned ctx, const void* list);
void executed(unsigned ctx, const void* list);
void release(unsigned ctx);
bool endFrame(bool mainOnly = false);
void shutdown();
}

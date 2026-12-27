// Native Vulkan game module boundary. GPT-6.3 Astra (Codex), December 2026.
// N4.1 generation-checked texture streaming by Amazon Ergo 1.0 (Bedrock US).
// N4.2 surface binding ABI mirror by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.3 instanced static-tree frames by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.4 lit static/tree frames and atmosphere sky by Amazon Ergo 1.0 (Bedrock US).
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N4.4 author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N6.1 rigid draw stream ABI 8 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.2 skinned draw stream ABI 9 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 first-person hands draw stream ABI 10 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat UI host ABI 11 by Gemini 4 Hydrogen (Medium), December 2026.
// N7 M1 deferred packet ABI 12 by GLM 5.3 Flash (Z.ai), December 2026.
#pragma once
#include <stdint.h>

namespace level_view { struct Atmosphere; struct Draw; struct TreeInstance; }
namespace level_texture { struct Mip; }
namespace level_surface { struct Binding; }
namespace level_skin { struct Vertex; }
namespace level_ui { struct Vertex; }
// N7 M1 portable plain deferred records borrowed by DeferredPacket.
namespace level_lighting { struct Light; }
namespace level_gloss { struct Binding; }
namespace level_model_surface { struct Vertex; }
namespace level_weather { struct Vertex; }
// N7 ABI 13 frame records (vk_frame.h).
namespace vk_frame { struct LevelBuffers; struct Frame; struct Result; }

namespace vk_game
{
constexpr uint32_t version = 17; // the merge of 15 (V6 HUD, weather mips) and 16 (sun disc)
// Surface vertex-buffer layout tag for the static-tree input: Short4
// TEXCOORD0 at byte 24. Ordinary surfaceBegin uvOffsets entries keep their
// existing meaning (0 unsupported, 24 or 28 Short2); a tree vertex buffer is
// identified by this value instead. Tree draws may only use this layout and
// non-tree draws may never use it.
constexpr uint32_t treeLayout = 0x10018u;
using Log = void(__cdecl*)(const char*, ...);
using Texture = uint64_t; // 0 is invalid
struct Vertex
{
    float x, y, u, v; // pixels, top left origin, normalized UVs
    uint32_t rgba; // R is least significant byte
};
struct Rect { int32_t left, top, right, bottom; }; // exclusive right and bottom

// All arrays, HWND and callback are borrowed. Copy inputs before returning.
// Single render thread. No exceptions or allocator ownership cross the DLL boundary.
struct VertexSource { const uint8_t* data; uint32_t count, stride; };
struct IndexSource { const uint16_t* data; uint32_t count; };
struct WorldBuffers
{
    uint32_t generation;
    const VertexSource* vertices;
    uint32_t vbCount;
    const IndexSource* indices;
    uint32_t ibCount;
};

// N4.3 instanced static-tree batch. ordinal names the draw in the treeFrame
// draws array; lod is -1 for a fixed tree or the selected progressive
// slide-window index; instances is borrowed for this call only and count must
// be non-zero. The instance payload is exactly 16 floats per tree (64 bytes).
struct TreeBatch
{
    uint32_t ordinal;
    int32_t lod;
    const level_view::TreeInstance* instances;
    uint32_t count;
};

// N6.1 rigid-body draw record. words holds the 46-word level_rigid::receipt
// for this draw; vertices points to the whole tightly packed local-space VB
// (pos3 + normal3 float rows, vertexCount in rows); indices points to the whole
// uint16_t IB (indexCount entries). All pointers are borrowed for the call.
struct RigidDraw
{
    uint32_t words[46];
    const float* vertices;
    uint32_t vertexCount;
    const uint16_t* indices;
    uint32_t indexCount;
};

// N6.2 skinned draw record. words holds the 47-word level_skin::receipt
// prefix for this draw (including world and previous); palette and
// previousPalette each point to boneCount*12 floats (words[12] is boneCount);
// vertices points to the whole 48-byte level_skin::Vertex VB (vertexCount in
// rows); indices points to the whole uint16_t IB (indexCount entries). All
// pointers are borrowed for the call.
struct SkinDraw
{
    uint32_t words[47];
    const float* palette;
    const float* previousPalette;
    const level_skin::Vertex* vertices;
    uint32_t vertexCount;
    const uint16_t* indices;
    uint32_t indexCount;
};

// N6.3 flat UI display pass borrowed POD ABI 11. No STL or allocations cross
// the DLL boundary.
struct FlatImage
{
    uint32_t width, height;
    uint64_t hash;
    const uint8_t* rgba;
    uint32_t bytes;
};

struct FlatDraw
{
    uint32_t role;
    bool shadow;
    int32_t clip[4];
    const char* name;
    uint32_t nameBytes;
    const FlatImage* image;
    const level_ui::Vertex* vertices;
    uint32_t vertexCount;
};

struct FlatFrame
{
    uint32_t deviceFrame, width, height;
    bool menu, sample;
    const FlatDraw* draws;
    uint32_t count;
};

struct FlatResult
{
    uint32_t issued;
    uint64_t digest;
    uint8_t* before;
    uint8_t* after;
    uint32_t bytes;
};

struct FlatScene
{
    uint32_t generation;
    const float* vp;
    const level_view::Draw* draws;
    uint32_t count;
    int32_t capturePlay;
    const TreeBatch* batches;
    uint32_t batchCount;
    const level_view::Atmosphere* atmosphere;
    const RigidDraw* rigid;
    uint32_t rigidCount;
    const SkinDraw* skin;
    uint32_t skinCount;
    const SkinDraw* hands;
    uint32_t handCount;
    const float* handsProjection;
};

struct DeferredPacket; // vk_deferred_packet.h; packed by vk_deferred::PacketStorage

struct Api
{
    uint32_t abi, bytes;
    bool (__cdecl* create)(void* hwnd, Log log, bool validation);
    void (__cdecl* resize)();
    bool (__cdecl* begin)(uint32_t* width, uint32_t* height);
    Texture (__cdecl* texture)(const uint8_t* rgba, uint32_t width, uint32_t height);
    void (__cdecl* release)(Texture id);
    bool (__cdecl* draw)(Texture id, const Vertex* triangles, uint32_t count, const Rect* clip);
    bool (__cdecl* end)();
    bool (__cdecl* destroy)(); // false on validation or lifetime failures
    bool (__cdecl* controls)(); // opt-in negative tests on an active device
    bool (__cdecl* uploadWorld)(const WorldBuffers* sources);
    // vp is row-major, row vectors, depth 0..1. Draw offsets count elements.
    bool (__cdecl* worldFrame)(uint32_t generation, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    bool (__cdecl* unloadWorld)(uint32_t generation);
    // N4.1 level textures. The image is borrowed for the duration of the
    // call: mipCount level_texture::Mip entries, tightly packed row data in
    // each entry. No owning C++ object or STL container crosses the DLL
    // boundary. verifiedHash is a required out parameter set to the upload's
    // verified FNV-1a 64-bit hash, or zero on failure.
    bool (__cdecl* textureBegin)(uint32_t generation, uint32_t count, uint32_t anisotropy, float mipBias);
    bool (__cdecl* textureUpload)(uint32_t generation, uint32_t id, uint32_t width, uint32_t height,
        uint32_t format, const level_texture::Mip* mips, uint32_t mipCount, uint64_t* verifiedHash);
    bool (__cdecl* textureEnd)(uint32_t generation);
    // N4.2 reduced unlit surface bindings. bindings[0] is reserved; the
    // remaining entries are indexed by shader/material id. uvOffsets has one
    // entry per normal vertex buffer: 0 means unsupported, 24 or 28 select the
    // Short2 static layouts, and vk_game::treeLayout marks the Short4 tree
    // input. Both arrays are borrowed for this call and copied before return.
    bool (__cdecl* surfaceBegin)(uint32_t generation,
        const level_surface::Binding* bindings, uint32_t count,
        const uint32_t* uvOffsets, uint32_t vbCount);
    // N4.3 instanced static-tree frame. batches names every tree draw by
    // dense draw ordinal, sorted and exactly once. The arrays are borrowed for
    // this call only and copied before return; instance bytes are packed into
    // a per-frame-slot host-visible vertex buffer after the presenter fence
    // wait. capturePlay has the same meaning as worldFrame and additionally
    // writes main.trees when capture is active (an empty batch list still
    // produces a zero-byte main.trees). Requires surfaceBegin for generation.
    bool (__cdecl* treeFrame)(uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const TreeBatch* batches, uint32_t batchCount);
    // N4.4 lit static/tree frame. Identical to treeFrame, including surface
    // requirements and the complete batch/capture contract, plus a required
    // non-null atmosphere validated by level_atmosphere::validate before any
    // generation, tree, or acquisition work. The atmosphere is borrowed for
    // this call only and copied into a per-slot uniform buffer after the
    // presenter fence wait. The lit path renders the atmosphere sky first and
    // uses lit material shading; worldFrame and treeFrame remain unlit.
    bool (__cdecl* litFrame)(uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const TreeBatch* batches, uint32_t batchCount,
        const level_view::Atmosphere* atmosphere);
    // N6.1 lit static/tree + rigid-body frame. Identical to litFrame plus an
    // optional rigid draw stream: rigid == nullptr && rigidCount == 0 is
    // inactive (no rigid draws, no main.rigid); rigid != nullptr &&
    // rigidCount == 0 is active empty (0 rigid draws, zero-byte main.rigid on
    // capture); rigid == nullptr && rigidCount > 0 fails closed.
    bool (__cdecl* rigidFrame)(uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const TreeBatch* batches, uint32_t batchCount,
        const level_view::Atmosphere* atmosphere,
        const RigidDraw* rigid, uint32_t rigidCount);
    // N6.2 lit static/tree + rigid-body + skinned frame. Identical to
    // rigidFrame plus a required active skinned draw stream: both rigid and
    // skin must be non-null (count == 0 is active empty and writes a zero-byte
    // main.rigid / main.skin on capture); inactive rigid or inactive skin
    // (nullptr) is rejected.
    bool (__cdecl* skinFrame)(uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const TreeBatch* batches, uint32_t batchCount,
        const level_view::Atmosphere* atmosphere,
        const RigidDraw* rigid, uint32_t rigidCount,
        const SkinDraw* skin, uint32_t skinCount);
    // N6.3 lit static/tree + rigid-body + skinned + first-person hands frame.
    // Identical to skinFrame plus a required active hands draw stream and HUD
    // projection: rigid, skin, hands and handsProjection must all be non-null
    // (count == 0 is active empty with unread sentinel and writes a zero-byte
    // main.hands on capture).
    bool (__cdecl* handsFrame)(uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const TreeBatch* batches, uint32_t batchCount,
        const level_view::Atmosphere* atmosphere,
        const RigidDraw* rigid, uint32_t rigidCount,
        const SkinDraw* skin, uint32_t skinCount,
        const SkinDraw* hands, uint32_t handCount,
        const float* handsProjection);
    // N6.3 flat UI host ABI 11. createFlat invokes create with flat readback
    // enabled; flatFrame records and submits one synchronous flat UI frame
    // (scene == nullptr for paused menu, non-null for game).
    // A createDeferred device also takes menu frames (scene == nullptr,
    // frame->menu), with an uploadLevel level or none; they leave world state
    // alone. issued stays 0 when the window is minimised or not the frame's
    // size. Scene frames stay refused there.
    bool (__cdecl* createFlat)(void* hwnd, Log log, bool validation);
    bool (__cdecl* flatFrame)(const FlatScene* scene, const FlatFrame* frame, FlatResult* result);
    // N7 M1 deferred packet ABI 12. createDeferred invokes create with deferred
    // packet capture enabled; deferredFrame records and submits one deferred
    // main-view frame. scene carries the complete N6 stream set (draws, trees,
    // atmosphere, rigid, skin, hands) and deferred the N7 packet built by
    // vk_deferred::PacketStorage. deferred == nullptr is the inactive form and
    // records nothing; a non-null deferred exists only for an active deferred
    // main view with active lighting/weather/direct and requires a non-null
    // scene (a null scene with a non-null deferred fails closed). No flat UI
    // stream participates.
    bool (__cdecl* createDeferred)(void* hwnd, Log log, bool validation);
    bool (__cdecl* deferredFrame)(const FlatScene* scene, const DeferredPacket* deferred);
    // N7 ABI 13 (docs/renderer/vulkan/N7_FRAME_FORMAT.md, Claude Sonnet 5.6).
    // uploadLevel replaces uploadWorld on the new route. Drawing starts in V2.
    uint64_t frameLayout; // vk_frame::layout of the module build
    bool (__cdecl* uploadLevel)(const vk_frame::LevelBuffers* level);
    bool (__cdecl* submitFrame)(const vk_frame::Frame* frame, vk_frame::Result* result);
};
using Query = const Api* (__cdecl*)(); // export GetVkGameApi
// Engine-side state. Never share globals across the module boundary.
inline const Api* api = nullptr;
inline bool selected = false;
inline bool live = false; // N3.4, normal game simulation and camera
inline bool failed = false;
inline bool reachedLevel = false;
inline bool frameOpen = false;
inline bool closing = false;
}

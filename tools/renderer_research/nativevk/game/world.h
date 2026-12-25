// GPT-6.3 Astra (Codex). One set of geometry buffers per level generation.
// N4.2 unlit surface resources by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.3 instanced static-tree frames by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.4 lit static/tree frames and atmosphere sky by Amazon Ergo 1.0 (Bedrock US).
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N4.4 author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N6.1 rigid-body draw stream by Gemini 4 Hydrogen (Medium), December 2026.
// N6.2 skinned draw stream by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 first-person hands draw stream by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat UI host hook by Gemini 4 Hydrogen (Medium), December 2026.
// N7 M1 deferred main-view host (enableDeferred/validateDeferred/recordDeferred)
// by mistral-large-4-0 (Mistral Vibe, T3 Code sub-agent), 15 December 2026.
// N71World2 deferred host repairs (Albedo/Position sampled transitions,
// armed boot/re-arm ID sampled usage, N6 dynamic sentinel/packet-count/
// capturePlay/draw-limit validation parity) by Gemini 4 Hydrogen (Medium),
// 15 December 2026.
#pragma once
#include "vk_game_api.h"
#include "vkwsi.h"
#include <memory>

namespace level_surface { struct Binding; }
namespace level_ui { struct Frame; struct Result; }
namespace vk_frame { struct StaticExtra;
struct Frame; struct Wind; struct SunShadows; struct LocalShadows; struct Mesh; struct Meadow; struct Equipment; struct Wallmarks; struct Emissive; }
namespace vk_game { struct DeferredModelImage; }

namespace gamevk
{
class DisplayChain;
class DisplayStage;
class Flat;
class LevelGpu;
class Textures;

// The sections of a submitFrame frame. The old route passes none.
struct FrameSections
{
    const vk_frame::Wind* wind = nullptr;
    // Null: no direct sun at all, as R4 with bSUN false (its sun is only
    // lit inside the cascade pass).
    const vk_frame::SunShadows* sun = nullptr;
    // Shadow maps of the lights with Light::shadow set, and the spot cookies.
    const vk_frame::LocalShadows* local = nullptr;
    const vk_frame::Mesh* meshes = nullptr; // Frame::meshes
    uint32_t meshCount = 0;
    const Textures* frameImages = nullptr;  // alpha casters, cookies and meadow images, by Frame::images index
    const vk_frame::Meadow* meadow = nullptr; // needs wind
    float mipBias = 0.f;                      // the level sampler's
    const vk_frame::Wallmarks* wallmarks = nullptr; // needs the uploaded level
    const vk_frame::Equipment* equipment = nullptr;
    const vk_frame::Emissive* emissive = nullptr; // into the accumulation, between sun and local lights
    const float* handsProjection = nullptr;       // the emissive HUD draws'
    const vk_game::DeferredModelImage* images = nullptr; // Frame::images
    uint32_t imageCount = 0;
    uint32_t sceneGeneration = 0;             // Frame::sceneGeneration
    // Null: the view has no display section. The rest is read only with it.
    DisplayStage* display = nullptr;
    DisplayChain* chain = nullptr;
    const vk_frame::Frame* frame = nullptr; // validated
    const VkImageView* cubes = nullptr;     // by Frame::cubes index
    uint32_t cubeCount = 0;
};

class World
{
public:
    World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources);
    // Draws from the level's primary set instead of an own copy. The level
    // must outlive World. Frames then carry their own scene generation.
    World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const LevelGpu& level);
    ~World();
    uint32_t generation() const;
    uint32_t vertexBufferCount() const;
    // Copies the immutable surface bindings and per-VB UV layout. The texture
    // set must already be sealed and must outlive World. All Vulkan resources
    // created here are owned by this World and released with it after idle.
    // uvOffsets entries are 0, 24, 28 or vk_game::treeLayout.
    void enableSurface(const level_surface::Binding* bindings, uint32_t bindingCount,
        const uint32_t* uvOffsets, uint32_t vbCount, const Textures& textures,
        uint32_t textureCount);
    void record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    // N4.3: treeFrame has the same frame and capture semantics as record, but
    // batches names every tree-layout draw exactly once. An empty batch list is
    // valid and still writes an empty main.trees when capture is active.
    void recordTrees(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount);
    // N4.4: litFrame has exactly treeFrame's frame, batch and capture semantics
    // plus a valid non-null atmosphere. The lit path first draws the atmosphere
    // sky, then uses lit static/tree variants. The atmosphere pointer is
    // borrowed for this call only; World copies it into the current slot's
    // 80-byte uniform buffer after the presenter's slot fence wait.
    void recordLit(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere);
    // N4.3 fail-closed CPU validation before the presenter is opened.
    void validateTreeFrame(const level_view::Draw* draws, uint32_t count,
        const vk_game::TreeBatch* batches, uint32_t batchCount) const;
    // N6.1: rigidFrame extends litFrame with an optional rigid-body draw
    // stream (nullptr + 0 is inactive; non-null + 0 is active empty and writes
    // a 0-byte main.rigid on capture).
    void recordRigid(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount);
    // N6.1 fail-closed CPU validation (including FNV-1a mesh hashes and
    // receipt fields) before the presenter is opened.
    void validateRigidFrame(uint32_t generation, const vk_game::RigidDraw* rigid,
        uint32_t rigidCount) const;
    // N6.2: skinFrame extends rigidFrame with a required active skinned draw
    // stream (both rigid and skin must be non-null; non-null + 0 is active
    // empty and writes a 0-byte main.rigid / main.skin on capture).
    void recordSkin(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount,
        const vk_game::SkinDraw* skin, uint32_t skinCount);
    // N6.2 fail-closed CPU validation (including FNV-1a mesh hashes, palettes,
    // weights and receipt fields) before the presenter is opened.
    void validateSkinFrame(uint32_t generation, const vk_game::SkinDraw* skin,
        uint32_t skinCount) const;
    // N6.3: handsFrame extends skinFrame with a required active first-person
    // hands draw stream and HUD projection (rigid, skin, hands and
    // handsProjection must all be non-null; non-null + 0 is active empty and
    // writes a 0-byte main.hands on capture).
    void recordHands(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount,
        const vk_game::SkinDraw* skin, uint32_t skinCount,
        const vk_game::SkinDraw* hands, uint32_t handCount,
        const float* handsProjection,
        Flat* flat = nullptr, const level_ui::Frame* flatUi = nullptr,
        level_ui::Result* flatResult = nullptr);
    // N6.3 fail-closed CPU validation (including level_hands::validate, HUD
    // projection, slot ownership, FNV-1a mesh hashes, palettes and receipt
    // fields) before the presenter is opened.
    void validateHandsFrame(uint32_t generation, const float* vp,
        const vk_game::SkinDraw* hands, uint32_t handCount,
        const float* handsProjection) const;
    // N7 M1: arms the deferred main view for this generation. Requires an
    // already enabled surface; creates the deferred pass modules and one
    // LightTargets per frame slot. Idempotent guards fail closed.
    void enableDeferred();
    // N7 M1 fail-closed CPU validation of one deferred frame before the
    // presenter is opened: generation, N6 stream invariants, packet rows,
    // weather/lighting/surface/model preflight validators.
    void validateDeferred(const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet) const;
    // N7 M1 deferred main-view recording into the presenter's frame slot.
    // The scene and packet are borrowed for this call only.
    // extra is null or one vk_frame::StaticExtra per scene draw.
    void recordDeferred(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet, const vk_frame::StaticExtra* extra = nullptr,
        Flat* flat = nullptr, const level_ui::Frame* flatUi = nullptr,
        level_ui::Result* flatResult = nullptr, const FrameSections* sections = nullptr);
    bool submitted(const vkwsi::Frame& frame);
private:
    void recordFrame(const vkwsi::Frame& frame, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        bool treeFrame, const vk_game::TreeBatch* batches, uint32_t batchCount,
        bool litFrame, const level_view::Atmosphere* atmosphere,
        bool rigidActive = false, const vk_game::RigidDraw* rigid = nullptr,
        uint32_t rigidCount = 0,
        bool skinActive = false, const vk_game::SkinDraw* skin = nullptr,
        uint32_t skinCount = 0,
        bool handsActive = false, const vk_game::SkinDraw* hands = nullptr,
        uint32_t handCount = 0, const float* handsProjection = nullptr,
        Flat* flat = nullptr, const level_ui::Frame* flatUi = nullptr,
        level_ui::Result* flatResult = nullptr);
    struct State;
    std::unique_ptr<State> state_;
};
}

# N7 · Vulkan frame format, ABI 13

**Author: Claude Opus 5.6 (Claude Code), Vulkan lead · 23 December 2026** (batch V0b)

[Plan](N7_PLAN.md) · [Tracker](N7_BATCHES.md) · [N7 record](N7.md)

This specifies how one collected frame crosses from the engine into the Vulkan module. Worker A implements it in V1 as `ogsr_engine/Include/vk_frame.h`. Changes to structs, limits or failure rules need the lead's approval.

**Sources.** The DX12 frame is `level_view::View` in `ogsr_engine/Include/level_view.h` at `d1c6ee9f0`. Its consumer checks are in `ogsr_engine/Layers/xrRenderDX10/r5_native_live.h:123-420` and `:1372-1497`. The current Vulkan boundary is [ABI 12](../../../ogsr_engine/Include/vk_game_api.h) with the [deferred packet](../../../ogsr_engine/Include/vk_deferred_packet.h).

## Decisions

| Decision | Reason |
|---|---|
| Keep `FlatScene` and `DeferredPacket` and add sections around them | They passed N7 M1. Rewriting them would put that result at risk |
| Append entry points and keep every ABI 12 one | The current collection route stays selectable as a control until V3 is approved |
| Resolve every name and catalog lookup in the engine | The module has no catalogs. It receives numbers, and checks each one before use |
| Merge draws that share an order into one item list | Transparent meshes and particles share R4's ordinals, and so do the three kinds of shadow caster |
| Null section pointer means inactive. A section with zero draws means active and empty | A missing pass can't be mistaken for an empty one |
| Require an exact version and layout match | The engine and module are always built together. Compatibility between versions would add untested paths |

## Entry points

Append these to `vk_game::Api` after `deferredFrame`, set `vk_game::version` to 13 and require all of them at startup in `Device_create.cpp`.

```cpp
uint64_t frameLayout;                                             // vk_frame::layout of the module build
bool (__cdecl* uploadLevel)(const vk_frame::LevelBuffers* level); // replaces uploadWorld on the new route
bool (__cdecl* submitFrame)(const vk_frame::Frame* frame, vk_frame::Result* result);
```

`createDeferred`, the texture calls, `surfaceBegin` and `unloadWorld` keep their meaning on the new route. The single loading frame keeps using `handsFrame`, as it does now.

## Structures

All types are trivially copyable with standard layout, and none contains implicit padding. Pointers and 64-bit fields come first where a struct mixes sizes. Matrices are row-major and multiply row vectors. Include `vk_deferred_packet.h` and `<cstdint>`.

```cpp
namespace level_particles { struct Vertex; }
namespace level_meadow { struct LodVertex; }

namespace vk_frame
{
constexpr uint32_t unused = 0xffffffffu; // empty index into any table

// Level geometry. sets[0] is level.geom, sets[1] is level.geomx.
struct LevelSet
{
    const vk_game::VertexSource* vertices;
    const vk_game::IndexSource* indices;
    uint32_t vbCount, ibCount;
};
struct LevelBuffers
{
    uint32_t bytes, worldGeneration;
    LevelSet sets[2];
};

// One entry of a flattened pass list.
struct PassItem { uint32_t ordinal, kind, index; }; // kind: ItemKind
struct PassList { const PassItem* items; uint32_t count, skipped; };

// One range of uploaded level geometry. 16 words.
struct LevelDraw
{
    uint32_t ordinal, visual, material, set;
    uint32_t vb, ib, stride, baseVertex;
    uint32_t vertexCount, firstIndex, indexCount;
    int32_t lod;                 // -1 or the selected slide window
    uint32_t uvOffset, image;    // image: level texture ID or unused
    float alphaRef;
    uint32_t mode;               // meaning depends on the section
};
struct TreeDraw
{
    LevelDraw level;
    const float* instances;      // 16 floats per instance
    uint32_t instanceCount, kind;
};

// Shared immutable mesh. vertices has vertexCount * stride bytes.
struct Mesh
{
    uint64_t hash;
    const void* vertices;
    const uint16_t* indices;
    uint32_t kind, stride, vertexCount, indexCount, influences, maxJoint;
};
struct ModelDraw
{
    float objectWorld[16], world[16], wvp[16];
    uint64_t model;
    const float* palette;        // 12 floats per bone, null when boneCount is 0
    uint32_t ordinal, type, object, child;
    uint32_t mesh, firstIndex, indexCount, vertexCount;
    uint32_t boneCount, image;   // image: Frame::images or unused
    float lod, alphaRef;
};

// Shadow casters of one sun cascade or one local light.
struct CasterGraph
{
    float transform[16];         // world to light clip
    PassList order;
    const LevelDraw* statics;
    const TreeDraw* trees;
    const ModelDraw* models;
    uint32_t staticCount, treeCount, modelCount, treeInstances;
};
struct Wind
{
    uint32_t image;              // level texture ID
    float direction, velocity, anim[3], setup[4];
};
struct SunShadows
{
    CasterGraph cascades[3];
    float volume[3][16];         // view to cascade clip
    float shadow[3][16];         // view to shadow UVZ
    uint32_t nearEdge, farEdge, quality, reserved;
};
struct LocalVolume
{
    CasterGraph graph;
    float shadow[16], lmap[16];
    uint32_t light, edge, cookie, reserved; // cookie: Frame::images or unused
};
struct LocalShadows
{
    const LocalVolume* volumes;
    uint32_t count, atlasEdge, arrayEdge, minimumEdge;
};

struct Wallmarks
{
    const LevelDraw* draws;
    uint32_t count, reserved;
    float eye[3], direction[3], viewProjection[16];
};
struct GrassBatch { const float* instances; uint32_t count, mesh, image, object; }; // 20 floats each
struct LodGroup { const level_meadow::LodVertex* vertices; uint32_t count, baseImage, hemiImage, reserved; };
struct Meadow
{
    const GrassBatch* grass;
    const LodGroup* lods;
    uint32_t grassCount, lodCount;
    float alphaRef, gloss, align, reserved;
    float params[4], setup[4], benders[32][4];
};
struct Equipment
{
    const vk_game::SkinDraw* draws;
    const vk_game::DeferredModelBinding* bindings;
    uint32_t count, reserved;
};
struct EmissiveDraw { ModelDraw model; uint32_t mode, image; };
struct Emissive { const EmissiveDraw* draws; uint32_t count; float affects; };
struct ForwardDraw { LevelDraw level; uint32_t water[4]; }; // Frame::images: normal, noise, rain, caustics
struct Forward
{
    const ForwardDraw* draws;
    uint32_t count, heightFog, underground;
    float skyRotation, ambient[3], hemi[3], sunDirection[3], reserved;
};
struct TransparentDraw
{
    ModelDraw model;             // zero for the Lightmap family
    LevelDraw level;             // zero for every other family
    uint32_t family, normals, image, cube; // normals: Frame::meshes, cube: Frame::cubes
    uint32_t hemiImage, lightImage;        // level texture IDs
    float hemi, sun, lod;
    uint32_t reserved;
};
struct ParticleDraw
{
    const level_particles::Vertex* vertices;
    uint32_t vertexCount, image, phase, blend, ordinal, reserved;
};
struct Blended
{
    const TransparentDraw* transparent;
    const ParticleDraw* particles;
    PassList additive, sorted, distort;
    uint32_t transparentCount, particleCount;
    float affects, fogPlane[4];
    uint32_t reserved;
};

// Static draw data that v12 has no field for. One per scene draw.
struct StaticExtra { float alphaRef; uint32_t cutout, wind, reserved; };

struct View
{
    uint32_t kind, width, height, sections; // sections: armed Section bits
    const vk_game::FlatScene* scene;
    const vk_game::DeferredPacket* deferred;
    const StaticExtra* staticExtra;
    uint32_t staticExtraCount, reserved;
    const Wind* wind;            // null means the section is inactive
    const SunShadows* sun;
    const LocalShadows* local;
    const Wallmarks* wallmarks;
    const Meadow* meadow;
    const Equipment* equipment;
    const Emissive* emissive;
    const Forward* forward;
    const Blended* blended;
};

struct Frame
{
    uint32_t version, bytes;
    uint64_t layout;
    uint32_t worldGeneration, sceneGeneration, deviceFrame, viewCount;
    const View* views;
    const vk_game::DeferredModelImage* images; // 2D images of all views
    const vk_game::DeferredModelImage* cubes;  // six faces, +X -X +Y -Y +Z -Z
    const Mesh* meshes;
    uint32_t imageCount, cubeCount, meshCount, reserved;
    const vk_game::FlatFrame* ui;  // null when the frame has no UI
};

struct Result
{
    uint32_t bytes, status;        // status: Status
    uint32_t view, section, ordinal, reserved; // unused where not applicable
    char token[64];                // terminated ASCII failure token
};
}
```

Sizes in bytes, from an MSVC x64 build against the ABI 12 headers. Assert each one in the header.

| Struct | Size | Struct | Size | Struct | Size |
|---|---:|---|---:|---|---:|
| `LevelSet` | 24 | `Wind` | 40 | `Emissive` | 16 |
| `LevelBuffers` | 56 | `SunShadows` | 760 | `ForwardDraw` | 80 |
| `PassItem` | 12 | `LocalVolume` | 264 | `Forward` | 64 |
| `PassList` | 16 | `LocalShadows` | 24 | `TransparentDraw` | 360 |
| `LevelDraw` | 64 | `Wallmarks` | 104 | `ParticleDraw` | 32 |
| `TreeDraw` | 80 | `GrassBatch` | 24 | `Blended` | 96 |
| `Mesh` | 48 | `LodGroup` | 24 | `StaticExtra` | 16 |
| `ModelDraw` | 256 | `Meadow` | 584 | `View` | 120 |
| `CasterGraph` | 120 | `Equipment` | 24 | `Frame` | 88 |
| | | `EmissiveDraw` | 264 | `Result` | 88 |

Every `reserved` field must be zero in the input. In `Result` the module writes zero.

### Enum values

| Name | Values |
|---|---|
| Geometry set, `LevelDraw::set` | 0 normal, 1 alternate |
| `ItemKind` | 1 level draw, 2 tree, 3 model, 4 transparent, 5 particle |
| `MeshKind` | 1 shadow model, 2 normals, 3 grass |
| View kind | 0 main, 1 PiP |
| `Section` bits, in order from bit 0 | wind, sun, local, wallmarks, meadow, equipment, emissive, forward, blended |
| `Status` | 1 submitted, 2 skipped, 3 rejected, 4 failed |

Caster mode, tree kind, forward kind, emissive mode, transparent family, particle phase and particle blend keep the numeric values of their `level_*.h` enums.

### Change to an ABI 12 struct

Append `float foliageGloss; float wetness;` to `DeferredModelBinding`, and accept model surface modes 10 to 12. DX12 added both after the Vulkan port. The old route writes zero to the new fields. Tests must show that its other packet contents are unchanged.

## Geometry sets

- `uploadLevel` takes both sets once per level. Set 0 comes from `Level::normalVbs` and `normalIbs`, set 1 from `alternateVbs` and `alternateIbs`.
- Set 0 must have buffers. Set 1 may be empty only when both counts are zero. Then every draw naming set 1 is rejected.
- Buffer IDs are separate in each set. A draw is identified by set, buffer and range. Never substitute the normal buffer when an alternate one is missing.
- Indices are 16-bit. `baseVertex`, `firstIndex` and `indexCount` count elements.
- Each set must stay below 4 GiB in total, as `uploadWorld` requires today.

| Draw | Set | Stride | Position | UV |
|---|---|---:|---|---|
| Opaque caster | 0 or 1 | 32 or 12 | Float3 at 0 | None, `uvOffset` 0 |
| Cutout caster | 0 only | 32 | Float3 at 0 | Short2 at 24 or 28 |
| Tree caster | 0 only | 32 | Float3 at 0 | Short4 at 24 for branches, otherwise unused with `uvOffset` 0 |
| Wallmark | 0 only | 32 | Float3 at 0 | Short2 at 24 or 28 |
| Forward | 0 only | 32 | Float3 at 0 | Short2 at 28, colour at 24 |
| Lightmap transparent | 0 only | 32 | Float3 at 0 | Short2 at 24 and 28 |

An opaque caster uses set 1 whenever the visual has valid alternate geometry. The packer copies the collector's choice and never makes its own. A cutout caster with alternate geometry is an error, as in `level_shadow.h`.

## Images and meshes

There are four index spaces. Name the space in every variable and failure token.

| Space | Used by | Lifetime |
|---|---|---|
| Level texture ID | `LevelDraw::image`, `hemiImage`, `lightImage`, `Wind::image`, static gloss and hemisphere bindings | World generation. Uploaded through `textureUpload`, below the count given to `textureBegin` |
| `Frame::images` | Model surfaces, equipment, grass, LODs, water, emissive, particles, light cookies, cutout models | One frame. Shared by all views |
| `Frame::cubes` | Environment reflections | One frame. Shared by all views |
| Packet weather images | Sky and clouds | One frame, unchanged from ABI 12 |

- `unused` means no image. ID 0 is an ordinary image.
- On the new route, `DeferredPacket::modelImages` must equal `Frame::images`, with the same count. Each image is then listed once per frame.
- The packer adds an object once by source address. The module identifies resident images by kind, format, dimensions, levels, byte count and hash. The name is diagnostic only.
- `DeferredModelImage::byteCount` covers all six faces for a cube. Faces are complete mip chains in the order +X, −X, +Y, −Y, +Z, −Z.
- `Mesh::hash` is the hash defined by the source header. The module identifies a resident mesh by kind, hash, influences, stride and both counts.
- The engine supplies bytes for every listed image and mesh each frame. The module copies them only when they are not resident, and recalculates the hash before accepting them.
- Resident images and meshes stay until the level unloads. The existing limits in `level_model_assets.h` apply. Reaching one is an error, never a silent eviction.

| Mesh kind | Stride | Indices |
|---|---:|---|
| Shadow model, also used by emissive and transparent models | 44 | Required |
| Normals, one row per vertex of the matching model mesh | 12 | None |
| Grass | 24 | Required |

Rigid, skinned and first-person draws keep the vertex pointers they have in ABI 12.

## Generations

| Field | Changes when | Used for |
|---|---|---|
| `worldGeneration` | Geometry and textures are uploaded again | Must equal the loaded world. Selects level buffers, level textures and resident assets |
| `sceneGeneration` | The collector starts a new level or lifetime | Must equal `FlatScene::generation`, `DeferredPacket::generation`, `weatherGeneration` and the generation in every rigid and skin receipt |
| `deviceFrame` | Every presented frame | Must equal `FlatFrame::deviceFrame` when UI is present. A frame marked `menu` has no scene and still uses `flatFrame` |

**Menu frames on a `createDeferred` device.** `flatFrame` with a null scene and `menu` set is drawn, with a level loaded or not. It reads and writes no world state (exposure history included). A minimised window or a size other than the frame's skips the frame: true, `issued` 0. With a scene, `flatFrame` is refused as before. (Claude Sonnet 5.6)

ABI 12 uses one number for both generations because the Vulkan collector shares the world's counter. DX12's collector has its own counter, so the new route must not assume they are equal. Any change of scene generation discards previous transforms and exposure history. Zero is invalid for both.

The packer checks that every active source stream has the same generation before it writes `sceneGeneration`. Sections don't repeat the field.

## Lifetime and copying

1. The collector finishes the view. Nothing may change it until `submitFrame` returns.
2. `vk_frame::Storage::pack` builds the frame. `Storage` owns the item lists and converted records and borrows vertices, indices, instances, palettes and texels from the source. It can't be copied or moved.
3. `submitFrame` checks the complete frame before it acquires a swapchain image or changes any state.
4. The module copies what it needs into the frame slot after that slot's fence has completed. It keeps no engine pointer after returning.
5. The engine calls `reset` after every attempt. `reset` keeps allocated capacity.

Everything runs on the render thread. No exception, STL object or allocation ownership crosses the boundary. Texels and mesh bytes are never copied on the engine side.

## Pass lists

`PassItem::index` selects an entry in the array for its kind. The module draws by walking the items in order. It never merges or sorts.

| List | Item kinds | Ordinals |
|---|---|---|
| `CasterGraph::order` | Level, tree, model | Exactly 0 to count − 1. Level and tree casters interleave, models follow |
| `Blended::additive` | Particle | Strictly increasing |
| `Blended::sorted` | Transparent, particle | Strictly increasing |
| `Blended::distort` | Transparent, particle | Strictly increasing |
| Wallmarks, emissive, forward | None, use the array order | Exactly 0 to count − 1 |

- Every array entry must be used by exactly one item, and an item's ordinal must equal the ordinal in its entry. `Blended::transparent` and `Blended::particles` serve all three blended lists.
- `skipped` is the number of missing ordinals below the last one. It must be zero for casters. For blended lists the module checks that the last ordinal equals `count + skipped - 1`, and that `skipped` is zero when the list is empty.
- A gap in a blended list is legal only when the collector logged that draw as one R4 also drops, or as a family outside N7. A draw omitted after the last item can't be seen here. The engine log must report it.
- The format doesn't define the order between passes. V4 and V5 take that from R4 and cite it.
- Where R4's order follows memory addresses, compare complete records per owner. Additive particles are one case. Always draw in list order.

## Sections

`View::sections` lists what the run enabled. Each bit must match a non-null pointer, so a collector that silently drops an enabled section is rejected. Unlike DX12, sections don't have to be enabled as one chain, because V4 enables shadows before V5 adds effects. The Sun section may be inactive while local lights stay active, for example at night.

| Section | Contents and source | Needs | Batch |
|---|---|---|---|
| Static extra | One per scene draw: resolved alpha test and wind kind. Wind is 0 none, 1 trunk, 2 still, 3 branch | Always present | V3 |
| Wind | `level_shadow::Stream::wind` | – | V2 |
| Sun | `shadows` and `receiver` | Wind, `sunActive` | V2 offscreen, V4 live |
| Local | `local` | Wind | V4 |
| Wallmarks | `wallmarks`, with their own view-projection | – | V5 |
| Meadow | `meadow`: grass and LOD quads | Wind | V5 |
| Equipment | `equipment` and `equipmentBindings` | Main view, hands | V5 |
| Emissive | `emissive` | – | V5 |
| Forward | `forward`, including water | – | V5 |
| Blended | `transparent` and `particles` | – | V5 |

`StaticExtra::cutout` is 1 when the collector confirmed an alpha-tested pass whose surface binding has no cutout, or when a tree alpha reference is set. `alphaRef` then replaces the threshold from `surfaceBegin`. Otherwise both are zero.

### Sun cascades

- There are always three cascades, near to far, with spans 25, 60 and 160 m. `nearEdge` applies to the first two and `farEdge` to the third.
- `transform`, `volume` and `shadow` are final. The module applies no fit, bias or texel adjustment of its own.
- `quality` is 0 to 4, giving 1, 8, 12, 20 or 32 samples.
- Each cascade carries its own casters. Never derive them from the camera's draw list. In DX12's reference, 1,245 of 3,706 static submissions were outside the camera view and absent from its list.

### Local lights

- Lights stay in `DeferredPacket::lights`. The ones that cast shadows come first. `volumes[i].light` must equal `i`, `count` must equal the length of that prefix, and no later light may have its shadow flag set.
- `cookie` replaces DX12's two cookie pointers and mask. It is required for spot lights and `unused` for omni faces.
- `atlasEdge` is R4's atlas size and only affects the projected cookie. `arrayEdge` is the physical layer size. Scale the tile UV by `edge / arrayEdge` in the module.

## Views and N8

ABI 13 accepts exactly one main view. The array, view kind and shared image tables leave room for PiP, which N8 adds as a new ABI version. Two views will share the device frame and scene generation, with PiP first and then main.

N8 also adds previous-frame matrices, lens, reticle and scope data. Don't add placeholder fields for them now.

**Before V5**, the lead specifies a display section for bloom, exposure and colour grading, under a new ABI version. DX12's inputs for these are changing in N8 M2, so freezing them now would guess at the result. The same step decides whether flares, sun shafts, depth of field and post-process noise are needed for the ordinary R4 comparison.

## Version and layout checks

- At startup the engine requires `abi == 13`, `bytes == sizeof(Api)` and `frameLayout == vk_frame::layout`.
- `vk_frame::layout` is a `constexpr` FNV-1a 64 hash over the size, alignment and every field offset of every struct in the header. It also covers `FlatScene`, `DeferredPacket` and every record type they or this header point to.
- `submitFrame` repeats the check through `Frame::version`, `bytes` and `layout`. `LevelBuffers::bytes` and `Result::bytes` must equal the size of their struct.
- Any change to a struct, enum value or rule here raises the version, even if the layout hash stays the same.

## Failure rules

| Status | Meaning | Return | Engine action |
|---|---|---|---|
| Submitted | The frame was recorded and queued | `true` | Continue |
| Skipped | Nothing was shown. Either there is no drawable surface, for example a minimised window, and nothing was recorded, or the frame was queued and only its present was dropped (`present_out_of_date`): its slot, captures and history then advance as for a submitted frame. The frame passed all checks | `true` | Continue without counting a presentation |
| Rejected | The frame broke a rule here. No GPU or resident state changed | `false` | Log the result once, set `vk_game::failed` and disconnect cleanly |
| Failed | A Vulkan call or resource failed | `false` | Same. The device can't be used again |

- Never fall back to an older entry point, drop the faulty draw or present the previous frame.
- Clamp nothing. Every float must be finite.
- `Result` names the view, section bit index and ordinal of the first fault. Tokens are short ASCII in the form `sun_caster_index_range`.
- If `result` is null or its size is wrong, return `false` before reading the frame.
- Skipping draws that R4 also drops happens in the collector, where the draw's name is known.

### Who checks what

The engine-side packer runs the existing `level_*` validators and the catalog checks, and compares generations. The module can't see the catalogs, so it checks everything it reads or uses as an index. Put the module's checks in one device-free function, called by both `submitFrame` and the tests:

```cpp
struct Resident                 // what the module has uploaded
{
    uint32_t worldGeneration, textureCount, width, height;
    const LevelBuffers* level;  // counts and strides only; data is not read
};
bool validate(const Frame& frame, const Resident& resident, Result& result) noexcept;
```

Its cost must stay linear in the number of draws. Scan indices, vertices and texels only when an asset is first uploaded.

## Limits

| Item | Limit | Source |
|---|---:|---|
| Casters per cascade | 65,536 | `level_shadow.h` |
| Tree instances per cascade | 1,048,576 | `level_shadow.h` |
| Shadowed local lights | 64 | `level_local.h` |
| Casters over all local lights | 65,536 | `level_local.h` |
| Lights | 1,024 | `level_lighting.h` |
| Bones per draw | 128 | `level_skin.h` |
| Wallmarks, forward, emissive, and each transparent list | 4,096 | Their headers |
| Grass batches, instances per batch, total instances | 1,024, 8,192, 524,288 | `level_meadow.h` |
| LOD groups, total quads | 4,096, 65,536 | `level_meadow.h` |
| Resident images and texture bytes | 512, 768 MiB | `level_model_assets.h` |

Use the source constants instead of copying the numbers. Check every sum and product in 64 bits before narrowing.

## V1 acceptance

Worker A delivers `vk_frame.h` with the structs, layout hash, `validate` and `Storage`, plus the entry points and startup check. In V1 `submitFrame` validates the frame and then returns `failed` with the token `frame_route_not_implemented`. `uploadLevel` returns `false` and logs the same token. Drawing starts in V2.

`Storage::pack` takes a `level_view::View`, the resolved hemisphere bindings and the scene. V1 may test it with synthetic views, since live ones arrive in V3.

Tests must cover:

1. A complete synthetic frame with every section passes. So does one with every section active and empty, and one with only sun and local lights.
2. Packing copies each value exactly. Compare fields against the source view, including matrix element order.
3. Sorted and distortion lists merge meshes and particles by ordinal. Swapping two source draws changes the list.
4. An off-camera caster, an alternate mesh caster and a cutout caster survive packing.
5. Each fault below is rejected with its own token, and correcting the one changed field makes the frame pass again:
   - wrong version, byte count, layout hash or reserved field;
   - wrong world generation, scene generation or generation in one source stream;
   - a null pointer with a nonzero count, or an enabled section that is missing;
   - an index past each of the four image spaces and the mesh table;
   - a wrong set, buffer ID, stride or UV offset, and an alternate draw when set 1 is empty;
   - a vertex or index range one element past its buffer, and one that overflows 32 bits;
   - a duplicate, missing or reversed ordinal, an unused array entry and a wrong `skipped` count;
   - a non-finite matrix, a missing palette and a mesh joint past the palette;
   - a spot light without a cookie, a volume for the wrong light and a shadow flag after the prefix;
   - two views, or a PiP view.
6. Repeated packing gives identical contents, and `reset` leaves nothing from the previous frame.
7. All existing ABI 12 packet tests still pass.

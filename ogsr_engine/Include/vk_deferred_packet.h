#pragma once
// N7 M1 deferred packet ABI 12: the borrowed-POD mirror of the deferred main
// view's N7 streams at the vk_game module boundary. Portable standard C++20
// (C++ standard library plus the portable level_*.h contracts only): no
// D3D/DXGI/Vulkan/engine types appear here. Api::deferredFrame receives one
// DeferredPacket next to the FlatScene that already carries the complete N6
// stream set, so the packet mirrors exactly the level_view.h deferred
// additions: View.lighting (the 64-byte level_lighting::Light records plus
// every matrix and parameter word), View.staticMaterial, View.staticGloss
// (level_gloss::Binding), View.direct, View.weather (both layers including
// WVP, color, the 24-byte vertices and indices, the cube and 2D images, the
// environment cubes and the flags/time/wind words) and View.modelSurface
// (rigid, skin and hands bindings in this order with the real
// material/hemisphere/mode words, alphaRef, parallax, the PN tessLod and
// tessProjection words, the geometry hash with its 32-byte vertex array and
// the six per-draw images with dimensions, format word, hash, mip count,
// byte length, name and name length).
//
// ABI 12 (still private) additionally carries the engine-resolved static
// hemisphere stream: one level_hemi::Binding per accepted draw ordinal. The
// engine builds that vector before packing by calling the unmodified
// level_hemi::resolve once per draw against its actual level_texture and
// level_catalog catalogs (vk_deferred::resolveHemi below); the DLL keeps no
// catalog access and never infers a lightmap from the vertex layout.
//
// Strictly borrowed POD arrays with explicit counts cross the DLL boundary.
// No std container, owning object, string or shared_ptr appears in any
// packet structure: image names are char/byte-length pairs, image texels are
// borrowed const byte pointers into the engine-side source images, and the
// portable plain level_lighting::Light, level_gloss::Binding,
// level_weather::Vertex and level_model_surface::Vertex records are
// forwarded as arrays of their original types (forward-declared in
// vk_game_api.h). Source texels are never copied.
//
// Images are deduplicated per frame by source identity, so one engine-side
// image object shared by any number of weather slots, environment slots or
// binding slots is packed exactly once and referenced by packet index.
// Weather and model images are distinct record types with distinct format
// numberings: DeferredWeatherImage carries a level_weather::Format word (one
// square mip0, cube faces +X,-X,+Y,-Y,+Z,-Z), DeferredModelImage carries a
// level_texture::Format word with an explicit mip level count. The
// deferredImageUnused sentinel marks every unused slot. Identity reuse maps
// equal source pointers to equal packet indices, while two distinct objects
// with identical bytes stay two entries; hash and name stay the
// backend's correlation keys for its own per-frame texture reuse.
//
// vk_deferred::PacketStorage is the std-only engine-side owner that packs
// one active deferred main view. pack() accepts exactly the level_view.h
// deferred stream set plus the scene and the resolved level texture count,
// validates the sources with the existing frozen validators
// (level_lighting::validate, level_lighting::validateDirect,
// level_weather::validate, level_gloss::validateParallax and
// level_model_surface::validateBinding), guards every narrowing conversion,
// generation agreement and per-draw stream length (including the
// active-empty zero forms), and publishes the packet only after every
// metadata array reached its final size, so growing metadata can never
// invalidate a published bind pointer. A non-null packet exists only for an
// active deferred main view with active lighting, weather and direct
// streams. On success the packet stays valid until reset() or the next
// pack() call and only as long as the source owners stay alive; a failed
// pack leaves the storage safely empty. PacketStorage is neither copyable nor
// movable: the published packet points into the owner's own arrays, so any
// copy or move would leave the packet of the new object aliasing the old one.
//
// M1 scope: layout and packing only. ABI acceptance and the Vulkan deferred
// backend are explicitly the next worker's scope.
// Author: GLM 5.3 Flash (Z.ai, T3 Code), 14 December 2026.
// ABI 12 correction (per-stream N6 vertex-count validation, null-stream and
// static material range guards, sampled weather rehash, non-copyable owner,
// capacity-preserving reset) by Claude Sonnet 5.5 (Anthropic, model ID
// claude-sonnet-5-5, T3 Code), 14 December 2026, to the brief by GPT-6.3 Astra
// (Codex). The DeferredPacket layout and vk_game_api.h are unchanged.
// ABI 12 static hemisphere extension (borrowed View.staticHemi mirror: one
// const level_hemi::Binding per accepted draw ordinal, the engine-side
// vk_deferred::resolveHemi catalog resolver and the pack guards) by GLM
// 5.3 Flash (Z.ai, model ID glm-5.3-flash, T3 Code), 14 December 2026, to
// the brief by GPT-6.3 Astra (Codex). The DeferredPacket prefix layout and
// vk_game_api.h are unchanged; the shared level_*.h contracts stay
// include-path references and are not mirrored here.
// ABI 12 static hemisphere catalog count agreement (exact
// level_texture::instance().names.size() check for non-empty scenes in
// resolveHemi) by Gemini 4 Hydrogen (Medium), 14 December 2026.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "vk_game_api.h"
#include "level_gloss.h"
#include "level_hemi.h"
#include "level_lighting.h"
#include "level_model_surface.h"
#include "level_weather.h"

namespace vk_game
{

// Sentinel image index for every unused slot; never a valid packet index.
constexpr uint32_t deferredImageUnused = 0xffffffffu;

// One borrowed weather image: a single square mip0, level_weather::Format
// numbering. name/nameBytes borrow the source image name; bytes/byteCount
// borrow the tight mip0 texels (all six faces in +X,-X,+Y,-Y,+Z,-Z order
// when cube is true).
struct DeferredWeatherImage
{
    const char* name;
    uint32_t nameBytes;
    uint32_t format; // level_weather::Format word
    uint32_t edge; // square edge in texels
    bool cube;
    uint64_t hash; // FNV-1a 64 over the borrowed texel bytes
    const uint8_t* bytes;
    uint32_t byteCount;
    // Levels 1..extraLevels, face by face; null and zero without them.
    const uint8_t* mips;
    uint32_t mipByteCount;
    uint32_t extraLevels;
};

// One borrowed model surface image: an explicit mip chain prefix,
// level_texture::Format numbering. name/nameBytes borrow the normalized
// source name; bytes/byteCount borrow the tight mip0..levels-1 bytes.
struct DeferredModelImage
{
    const char* name;
    uint32_t nameBytes;
    uint32_t width;
    uint32_t height;
    uint32_t levels; // mip count
    uint32_t format; // level_texture::Format word
    uint64_t hash; // FNV-1a 64 over the borrowed texel bytes
    const uint8_t* bytes;
    uint32_t byteCount;
};

// One weather layer. wvp holds row vectors, color the numeric 0xAARRGGBB
// word, vertices points to the whole 24-byte level_weather::Vertex VB and
// indices to the whole uint16_t IB. images holds packet indices into the
// frame's weather image array, deferredImageUnused where the layer needs no
// image; identity reuse may make both slots name the same entry.
struct DeferredWeatherLayer
{
    float wvp[16];
    uint32_t color;
    const level_weather::Vertex* vertices;
    uint32_t vertexCount;
    const uint16_t* indices;
    uint32_t indexCount;
    uint32_t images[2];
};

// One animated-surface binding: the plain POD mirror of one
// level_model_surface::Binding without its owning handles. mode carries the
// level_model_surface::Mode word; material, scale, parallax, positive,
// negative, alphaRef, tessLod and tessProjection mirror the source words
// exactly (tessProjection row-major, row vectors). geometryVertices points
// to the whole 32-byte level_model_surface::Vertex replica whose FNV-1a 64
// hash is geometryHash. images holds packet indices into the frame's model
// image array, exactly deferredImageUnused beyond the mode's stage count.
struct DeferredModelBinding
{
    uint32_t mode;
    float material;
    float scale;
    float parallax;
    float positive[3];
    float negative[3];
    float alphaRef;
    float tessLod;
    float tessProjection[16];
    uint64_t geometryHash;
    const level_model_surface::Vertex* geometryVertices;
    uint32_t geometryVertexCount;
    uint32_t images[6];
    // ABI 13, zero on the ABI 12 route (model modes 10-12 carry them).
    float foliageGloss;
    float wetness;
};

// One deferred main-view packet: borrowed arrays with explicit counts plus
// the copied scalar words of the active N7 streams. The static material,
// gloss and hemisphere arrays are ordinal-dense over exactly the draw list
// the scene carries (active-empty keeps count zero with no dereferenced
// pointer) and the model surface arrays match the scene rigid, skin and
// hands counts exactly.
struct DeferredPacket
{
    uint32_t generation; // == lighting, weather and scene generation

    // View.lighting: the 64-byte level_lighting::Light records in issue
    // order plus every stream matrix and parameter word.
    const level_lighting::Light* lights;
    uint32_t lightCount;
    float view[16];
    float projection[16];
    float ambient[4];
    float environment[4];
    float sunColor[4];
    float sunDirection[4];
    float fog[4];
    float rain;
    float wetness;
    float fogDensity;
    uint32_t sunActive;

    // View.staticMaterial: one L_material word per accepted draw, indexed by
    // the dense draw ordinal.
    const float* staticMaterial;
    uint32_t staticMaterialCount;

    // View.staticGloss: one level_gloss::Binding per accepted draw ordinal,
    // each validated against the scene's resolved level texture count.
    const level_gloss::Binding* staticGloss;
    uint32_t staticGlossCount;

    // View.direct: the deferred direct terms.
    bool directActive;
    float directResponse[4];
    float directSun[4];

    // View.weather: both layers, the environment cubes and the frame words.
    bool weatherActive;
    bool weatherClouds;
    uint32_t weatherGeneration;
    float weatherTime;
    uint32_t weatherWind;
    DeferredWeatherLayer weatherSky;
    DeferredWeatherLayer weatherDome;
    uint32_t weatherEnvironment[2];
    const DeferredWeatherImage* weatherImages;
    uint32_t weatherImageCount;

    // View.modelSurface: rigid, skin and hands bindings in this order.
    const DeferredModelBinding* rigid;
    uint32_t rigidCount;
    const DeferredModelBinding* skin;
    uint32_t skinCount;
    const DeferredModelBinding* hands;
    uint32_t handCount;
    const DeferredModelImage* modelImages;
    uint32_t modelImageCount;

    // Engine-resolved static hemisphere stream: one level_hemi::Binding per
    // accepted draw ordinal, dense in ordinal order, produced by the
    // unmodified level_hemi::resolve over the engine catalogs before
    // packing. staticHemi is null exactly when staticHemiCount is zero and
    // the borrowed array stays valid until reset() or the next pack().
    const level_hemi::Binding* staticHemi;
    uint32_t staticHemiCount;
};

} // namespace vk_game

namespace vk_deferred
{

// Engine-side std-only owner of one packed packet. PacketStorage itself
// never crosses the DLL boundary; only the borrowed POD packet does.
class PacketStorage
{
public:
    PacketStorage() = default;
    // The published packet and the bind arrays point into this object's own
    // vectors, so copying or moving would alias the original storage.
    PacketStorage(const PacketStorage&) = delete;
    PacketStorage& operator=(const PacketStorage&) = delete;
    PacketStorage(PacketStorage&&) = delete;
    PacketStorage& operator=(PacketStorage&&) = delete;
    ~PacketStorage() = default;

    // Packs one active deferred main view from the level_view.h deferred
    // streams and the scene's per-draw stream counts. Requires active
    // lighting, weather and direct streams; a lighting stream that passes
    // level_lighting::validate; a weather stream that passes
    // level_weather::validate (structure only, texels are never rehashed
    // here); a direct record that passes level_lighting::validateDirect;
    // generation agreement between lighting, weather and scene; static
    // material, gloss and hemisphere streams of exactly scene.count entries
    // with every gloss binding passing level_gloss::validateParallax against
    // textureCount and every hemisphere binding carrying a defined
    // level_hemi::Source word and a texture id below textureCount (so a
    // nonzero hemisphere stream requires textureCount > 0); model surface
    // streams of exactly the scene rigid, skin and hands counts with every
    // binding passing
    // level_model_surface::validateBinding against the same-ordinal N6 draw's
    // vertexCount (see the additional contract below). Returns
    // the packed packet on success; returns nullptr, writes one short
    // failure token into error and leaves the storage safely empty on any
    // violation. The packet stays valid until reset() or the next pack()
    // call and only as long as the source owners stay alive.
    //
    // Additional contract: every nonzero scene count (draws, rigid, skin,
    // hands) requires its scene array pointer to be non-null. Each model
    // surface binding is validated against the vertexCount of the scene
    // record with the same ordinal (scene.rigid[i], scene.skin[i],
    // scene.hands[i]); its geometry row count must equal that value. Static
    // material words must be finite and inside [0, 4/3]. On a sampled view
    // (scene.capturePlay >= 0, including 0) the weather stream is validated
    // with rehash (level_weather::validate(weather, true)); unsampled views
    // keep the structure-only check. Model images are never rehashed here.
    //
    // Failure tokens added by this correction: scene_draws_missing,
    // scene_rigid_missing, scene_skin_missing, scene_hands_missing,
    // static_material_range and weather_sample_invalid. Failure tokens
    // added by the static hemisphere extension: static_hemi_count,
    // static_hemi_source and static_hemi_image.
    const vk_game::DeferredPacket* pack(
        const level_lighting::Stream& lighting,
        const std::vector<float>& staticMaterial,
        const std::vector<level_gloss::Binding>& staticGloss,
        const std::vector<level_hemi::Binding>& staticHemi,
        const level_weather::Stream& weather,
        const level_lighting::Direct& direct,
        const level_model_surface::Stream& modelSurface,
        const vk_game::FlatScene& scene,
        uint32_t textureCount,
        std::string& error);

    // The last successfully packed packet.
    const vk_game::DeferredPacket& packet() const { return m_packet; }

    // ABI 13 (vk_frame::Storage): later sections add to the packet's image
    // table, then publishImages points the packet at the final table.
    uint32_t modelImage(const std::shared_ptr<const level_model_surface::Image>& image) { return modelSlot(image); }
    // Device.dwTimeContinual of the frame being packed: the clock R4 picks .seq frames by.
    void setTime(uint32_t timeMs) { m_timeMs = timeMs; }
    bool modelBinding(const level_model_surface::Binding& binding, bool hands, std::size_t rows,
        vk_game::DeferredModelBinding& out);
    const vk_game::DeferredPacket* publishImages()
    {
        m_packet.modelImages = m_modelImages.data();
        m_packet.modelImageCount = static_cast<uint32_t>(m_modelImages.size());
        return &m_packet;
    }

    // Drops the packed packet and every owned metadata entry. Capacity is kept
    // so repeated frames reuse the metadata allocations.
    void reset();

private:
    static bool fitsU32(std::size_t value) { return value <= std::size_t{0xffffffffu}; }

    // Frame-wide per-identity image slots. Every image was already
    // byte-validated (tight size at most 128 MiB) by the stream validators
    // above, so the uint32_t narrowing inside is bounded.
    uint32_t weatherSlot(const std::shared_ptr<const level_weather::Image>& image);
    uint32_t modelSlot(const std::shared_ptr<const level_model_surface::Image>& image);

    vk_game::DeferredPacket m_packet{};
    std::vector<vk_game::DeferredWeatherImage> m_weatherImages;
    std::vector<vk_game::DeferredModelImage> m_modelImages;
    std::vector<vk_game::DeferredModelBinding> m_rigid;
    std::vector<vk_game::DeferredModelBinding> m_skin;
    std::vector<vk_game::DeferredModelBinding> m_hands;
    std::unordered_map<const void*, uint32_t> m_weatherIds;
    std::unordered_map<const void*, uint32_t> m_modelIds;
    uint32_t m_timeMs = 0;
};

inline void PacketStorage::reset()
{
    m_packet = vk_game::DeferredPacket{};
    m_weatherImages.clear();
    m_modelImages.clear();
    m_rigid.clear();
    m_skin.clear();
    m_hands.clear();
    m_weatherIds.clear();
    m_modelIds.clear();
}

inline uint32_t PacketStorage::weatherSlot(const std::shared_ptr<const level_weather::Image>& image)
{
    if (!image)
        return vk_game::deferredImageUnused;
    const auto found = m_weatherIds.find(image.get());
    if (found != m_weatherIds.end())
        return found->second;
    vk_game::DeferredWeatherImage packed{};
    packed.name = image->name.c_str();
    packed.nameBytes = static_cast<uint32_t>(image->name.size());
    packed.format = static_cast<uint32_t>(image->format);
    packed.edge = image->size;
    packed.cube = image->cube;
    packed.hash = image->hash;
    packed.bytes = image->bytes.data();
    packed.byteCount = static_cast<uint32_t>(image->bytes.size());
    packed.mips = image->mips.empty() ? nullptr : image->mips.data();
    packed.mipByteCount = static_cast<uint32_t>(image->mips.size());
    packed.extraLevels = image->extraLevels;
    const uint32_t index = static_cast<uint32_t>(m_weatherImages.size());
    m_weatherImages.push_back(packed);
    m_weatherIds.emplace(image.get(), index);
    return index;
}

inline uint32_t PacketStorage::modelSlot(const std::shared_ptr<const level_model_surface::Image>& image)
{
    if (!image)
        return vk_game::deferredImageUnused;
    const auto found = m_modelIds.find(image.get());
    if (found != m_modelIds.end())
        return found->second;
    if (image->animation)
    {
        // Every frame enters the table, so all are uploaded together and a later switch
        // uploads nothing. The time is fixed for the packet: one frame index for all passes.
        const level_model_surface::Animation& animation = *image->animation;
        uint32_t current = vk_game::deferredImageUnused;
        const size_t chosen = vk_ui_seq::frameIndex(animation.sequence, m_timeMs);
        for (size_t i = 0; i < animation.images.size(); ++i)
        {
            const uint32_t index = modelSlot(animation.images[i]);
            if (i == chosen)
                current = index;
        }
        m_modelIds.emplace(image.get(), current);
        return current;
    }
    vk_game::DeferredModelImage packed{};
    packed.name = image->name.c_str();
    packed.nameBytes = static_cast<uint32_t>(image->name.size());
    packed.width = image->width;
    packed.height = image->height;
    packed.levels = image->levels;
    packed.format = static_cast<uint32_t>(image->format);
    packed.hash = image->hash;
    packed.bytes = image->bytes.data();
    packed.byteCount = static_cast<uint32_t>(image->bytes.size());
    const uint32_t index = static_cast<uint32_t>(m_modelImages.size());
    m_modelImages.push_back(packed);
    m_modelIds.emplace(image.get(), index);
    return index;
}


inline bool PacketStorage::modelBinding(const level_model_surface::Binding& binding, bool hands, std::size_t rows,
    vk_game::DeferredModelBinding& out)
{
    if (!level_model_surface::validateBinding(binding, hands, rows, false, true))
        return false;
    out = {};
    out.mode = static_cast<uint32_t>(binding.mode);
    out.material = binding.material;
    out.scale = binding.scale;
    out.parallax = binding.parallax;
    for (uint32_t i = 0; i < 3u; ++i)
    {
        out.positive[i] = binding.positive[i];
        out.negative[i] = binding.negative[i];
    }
    out.alphaRef = binding.alphaRef;
    out.tessLod = binding.tessLod;
    for (uint32_t i = 0; i < 16u; ++i)
        out.tessProjection[i] = binding.tessProjection[i];
    out.geometryHash = binding.geometry->hash;
    out.geometryVertices = binding.geometry->vertices.data();
    out.geometryVertexCount = static_cast<uint32_t>(binding.geometry->vertices.size());
    for (uint32_t i = 0; i < 6u; ++i)
        out.images[i] = modelSlot(binding.images[i]);
    out.foliageGloss = binding.foliageGloss;
    out.wetness = binding.wetness;
    return true;
}

inline const vk_game::DeferredPacket* PacketStorage::pack(
    const level_lighting::Stream& lighting,
    const std::vector<float>& staticMaterial,
    const std::vector<level_gloss::Binding>& staticGloss,
    const std::vector<level_hemi::Binding>& staticHemi,
    const level_weather::Stream& weather,
    const level_lighting::Direct& direct,
    const level_model_surface::Stream& modelSurface,
    const vk_game::FlatScene& scene,
    uint32_t textureCount,
    std::string& error)
{
    reset();
    error.clear();
    const auto fail = [&](const char* token) -> const vk_game::DeferredPacket*
    {
        error = token;
        reset();
        return nullptr;
    };

    // A packet exists only for an active deferred main view: all three N7
    // streams must be active, then each one is validated frozen-strict.
    if (!lighting.active)
        return fail("lighting_inactive");
    if (!weather.active)
        return fail("weather_inactive");
    if (!direct.active)
        return fail("direct_inactive");
    if (!level_lighting::validate(lighting, error))
    {
        const std::string token = error;
        return fail(token.c_str());
    }
    if (!level_weather::validate(weather, false))
        return fail("weather_invalid");
    // Sampled views (capturePlay >= 0, including 0) rehash every weather
    // image; the structure-only check above already passed.
    if (scene.capturePlay >= 0 && !level_weather::validate(weather, true))
        return fail("weather_sample_invalid");
    if (!level_lighting::validateDirect(direct))
        return fail("direct_invalid");
    if (lighting.generation != weather.generation || lighting.generation != scene.generation)
        return fail("generation_mismatch");

    // Per-draw stream lengths: the static material and gloss streams are
    // ordinal-dense over exactly the scene draw list and the model surface
    // streams mirror the scene N6 counts (all three active-empty forms keep
    // count zero).
    if (staticMaterial.size() != scene.count)
        return fail("static_material_count");
    if (staticGloss.size() != scene.count)
        return fail("static_gloss_count");
    for (const level_gloss::Binding& binding : staticGloss)
    {
        if (!level_gloss::validateParallax(binding, textureCount))
            return fail("static_gloss_binding");
    }
    // Static hemisphere stream: ordinal-dense over the scene draw list with
    // every binding fail-closed valid (defined source enum, texture id
    // below the resolved texture count; a nonzero stream therefore requires
    // textureCount > 0). The classification itself is never re-derived
    // here: the engine resolved it with the unmodified level_hemi::resolve.
    if (staticHemi.size() != scene.count)
        return fail("static_hemi_count");
    for (const level_hemi::Binding& binding : staticHemi)
    {
        if (static_cast<uint32_t>(binding.source) >
            static_cast<uint32_t>(level_hemi::Source::Tree))
            return fail("static_hemi_source");
        if (binding.image >= textureCount)
            return fail("static_hemi_image");
    }
    for (float word : staticMaterial)
    {
        if (!std::isfinite(word))
            return fail("static_material_finite");
        if (word < 0.0f || word > 4.0f / 3.0f)
            return fail("static_material_range");
    }
    if (modelSurface.rigid.size() != scene.rigidCount)
        return fail("model_rigid_count");
    if (modelSurface.skin.size() != scene.skinCount)
        return fail("model_skin_count");
    if (modelSurface.hands.size() != scene.handCount)
        return fail("model_hands_count");

    // Every nonzero count needs its borrowed scene array; zero counts keep
    // the active-empty form with no pointer requirement.
    if (scene.count != 0u && scene.draws == nullptr)
        return fail("scene_draws_missing");
    if (scene.rigidCount != 0u && scene.rigid == nullptr)
        return fail("scene_rigid_missing");
    if (scene.skinCount != 0u && scene.skin == nullptr)
        return fail("scene_skin_missing");
    if (scene.handCount != 0u && scene.hands == nullptr)
        return fail("scene_hands_missing");

    // Weather first: both layers and the environment cubes share one
    // frame-wide identity map.
    const auto fillLayer = [&](const level_weather::Layer& layer,
        vk_game::DeferredWeatherLayer& out) -> bool
    {
        for (uint32_t i = 0; i < 16u; ++i)
            out.wvp[i] = layer.wvp[i];
        out.color = layer.color;
        if (!fitsU32(layer.vertices.size()) || !fitsU32(layer.indices.size()))
        {
            error = "count_overflow";
            return false;
        }
        out.vertices = layer.vertices.data();
        out.vertexCount = static_cast<uint32_t>(layer.vertices.size());
        out.indices = layer.indices.data();
        out.indexCount = static_cast<uint32_t>(layer.indices.size());
        out.images[0] = weatherSlot(layer.images[0]);
        out.images[1] = weatherSlot(layer.images[1]);
        return true;
    };
    if (!fillLayer(weather.sky, m_packet.weatherSky) || !fillLayer(weather.dome, m_packet.weatherDome))
    {
        const std::string token = error;
        return fail(token.c_str());
    }
    m_packet.weatherEnvironment[0] = weatherSlot(weather.environment[0]);
    m_packet.weatherEnvironment[1] = weatherSlot(weather.environment[1]);

    // Model surface bindings: one POD mirror per source binding; the image
    // identity map is frame-wide across rigid, skin and hands.
    // draws is the scene stream of the same kind (non-null whenever source is
    // nonempty, checked above); source[i] pairs with draws[i] by ordinal.
    const auto fillBindings = [&](const auto* draws,
        const std::vector<level_model_surface::Binding>& source,
        std::vector<vk_game::DeferredModelBinding>& out, bool hands) -> bool
    {
        out.reserve(source.size());
        for (std::size_t ordinal = 0; ordinal < source.size(); ++ordinal)
        {
            const level_model_surface::Binding& binding = source[ordinal];
            // The replica row count is the same-ordinal N6 draw's vertexCount
            // (the binding geometry must have exactly that many rows) and
            // every other word is checked frozen-strict. The 128 MiB image
            // and 1 Mi-vertex validator bounds keep every narrowing below
            // inside uint32_t. Backend VB/IB validation is not duplicated.
            vk_game::DeferredModelBinding record{};
            if (!modelBinding(binding, hands, static_cast<std::size_t>(draws[ordinal].vertexCount), record))
            {
                error = "model_binding_invalid";
                return false;
            }
            out.push_back(record);
        }
        return true;
    };
    if (!fillBindings(scene.rigid, modelSurface.rigid, m_rigid, false) ||
        !fillBindings(scene.skin, modelSurface.skin, m_skin, false) ||
        !fillBindings(scene.hands, modelSurface.hands, m_hands, true))
    {
        const std::string token = error;
        return fail(token.c_str());
    }

    // Every metadata array reached its final size; only now are the bind
    // pointers published, so growth can never invalidate them.
    if (!fitsU32(m_modelImages.size()) || !fitsU32(m_weatherImages.size()))
        return fail("count_overflow");
    m_packet.generation = scene.generation;
    m_packet.lights = lighting.lights.data();
    m_packet.lightCount = static_cast<uint32_t>(lighting.lights.size());
    for (uint32_t i = 0; i < 16u; ++i)
    {
        m_packet.view[i] = lighting.view[i];
        m_packet.projection[i] = lighting.projection[i];
    }
    for (uint32_t i = 0; i < 4u; ++i)
    {
        m_packet.ambient[i] = lighting.ambient[i];
        m_packet.environment[i] = lighting.environment[i];
        m_packet.sunColor[i] = lighting.sunColor[i];
        m_packet.sunDirection[i] = lighting.sunDirection[i];
        m_packet.fog[i] = lighting.fog[i];
    }
    m_packet.rain = lighting.rain;
    m_packet.wetness = lighting.wetness;
    m_packet.fogDensity = lighting.fogDensity;
    m_packet.sunActive = lighting.sunActive;
    m_packet.staticMaterial = staticMaterial.data();
    m_packet.staticMaterialCount = static_cast<uint32_t>(staticMaterial.size());
    m_packet.staticGloss = staticGloss.data();
    m_packet.staticGlossCount = static_cast<uint32_t>(staticGloss.size());
    // Null exactly when the count is zero: the active-empty form keeps no
    // dereferenceable pointer (vector::data may legally return non-null).
    m_packet.staticHemi = staticHemi.empty() ? nullptr : staticHemi.data();
    m_packet.staticHemiCount = static_cast<uint32_t>(staticHemi.size());
    m_packet.directActive = direct.active;
    for (uint32_t i = 0; i < 4u; ++i)
    {
        m_packet.directResponse[i] = direct.response[i];
        m_packet.directSun[i] = direct.sun[i];
    }
    m_packet.weatherActive = weather.active;
    m_packet.weatherClouds = weather.clouds;
    m_packet.weatherGeneration = weather.generation;
    m_packet.weatherTime = weather.time;
    m_packet.weatherWind = weather.wind;
    m_packet.weatherImages = m_weatherImages.data();
    m_packet.weatherImageCount = static_cast<uint32_t>(m_weatherImages.size());
    m_packet.rigid = m_rigid.data();
    m_packet.rigidCount = static_cast<uint32_t>(m_rigid.size());
    m_packet.skin = m_skin.data();
    m_packet.skinCount = static_cast<uint32_t>(m_skin.size());
    m_packet.hands = m_hands.data();
    m_packet.handCount = static_cast<uint32_t>(m_hands.size());
    m_packet.modelImages = m_modelImages.data();
    m_packet.modelImageCount = static_cast<uint32_t>(m_modelImages.size());
    // Weather source keys are dropped here. m_modelIds lives until reset() or
    // the next pack, so later ABI 13 sections share the packet's image table;
    // its keys are only compared, never dereferenced.
    m_weatherIds.clear();
    return &m_packet;
}

// Engine-side resolver for the static hemisphere stream: fills out with one
// level_hemi::Binding per scene draw ordinal by calling the unmodified
// level_hemi::resolve exactly once per ordinal against the actual engine
// catalogs (level_texture and level_catalog data stays read-only here).
// textureCount is the resolved level texture count the packer guards
// against; every produced image id must fall below it, so a nonzero draw
// list with a zero texture count fails closed. The draws array stays
// ordinal-dense: scene.count bounds the loop and entry i must carry ordinal
// i, so ordinal and index always agree. out is written only on success: the
// bindings are staged in a local vector and published by one swap only
// after every ordinal passed, so any failure leaves the caller's vector
// untouched. For non-empty scenes, textureCount must also match
// level_texture::instance().names.size() exactly (checked after per-draw
// bounds so hemi_image_range still reports out-of-range ids). On failure
// error carries one short stable token (hemi_draws_missing,
// hemi_ordinal_mismatch, hemi_texture_count, hemi_image_range,
// hemi_texture_count_mismatch or hemi_resolve_rejected) and false is
// returned; on success error is null. No catalog state is mutated and no
// pointer is retained past the call.
inline bool resolveHemi(const vk_game::FlatScene& scene, uint32_t textureCount,
    std::vector<level_hemi::Binding>& out, const char*& error)
{
    if (scene.count != 0u && scene.draws == nullptr)
    {
        error = "hemi_draws_missing";
        return false;
    }
    if (scene.count != 0u && textureCount == 0u)
    {
        error = "hemi_texture_count";
        return false;
    }
    std::vector<level_hemi::Binding> resolved;
    resolved.reserve(scene.count);
    for (uint32_t ordinal = 0; ordinal < scene.count; ++ordinal)
    {
        if (scene.draws[ordinal].ordinal != ordinal)
        {
            error = "hemi_ordinal_mismatch";
            return false;
        }
        level_hemi::Binding binding{};
        if (!level_hemi::resolve(scene.draws[ordinal], binding))
        {
            error = "hemi_resolve_rejected";
            return false;
        }
        if (binding.image >= textureCount)
        {
            error = "hemi_image_range";
            return false;
        }
        resolved.push_back(binding);
    }
    if (scene.count != 0u &&
        static_cast<std::size_t>(textureCount) != level_texture::instance().names.size())
    {
        error = "hemi_texture_count_mismatch";
        return false;
    }
    out.swap(resolved);
    error = nullptr;
    return true;
}

} // namespace vk_deferred

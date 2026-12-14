#pragma once
// N7 M1 Vulkan-native animated model harvest builder. Reusable counterpart of
// the matched DX12 oracle level_model_harvest.h: it takes ALREADY RESOLVED
// model metadata (mode, normalized per-stage image names, material word,
// detail scale, parallax height, alpha-test threshold) plus the actual
// CSkeletonX / CROS_impl, hands flag, full replica row count, calcLOD word and
// row-major projection, and produces one validated
// level_model_surface::Binding. It mirrors and reuses the original DX12
// gatherRows, RigidPin/SkinPin pins, geometry cache, lifecycle, hemisphere
// words, geometry hashing and validation, but makes NO SPass, renderer or GPU
// calls: the pixel-stage walk of the oracle is replaced by the caller's
// already normalized inputs. Read-only inspection of live resources only,
// single render thread.
// compareBindings() checks one Vulkan-built binding against the real R4
// oracle binding word by word: every scalar word, every per-stage image name
// plus metadata/hash, and the geometry hash.
// Vulkan model harvest port by Mistral Vibe (mistral-large-4-0), 14 December 2026; oracle structure and
// ownership by Muse Spark (Meta, T3 Code); alphaRef/PN words by GLM 5.3 Flash (Z.ai, T3 Code).
// Repaired by Gemini 4 Hydrogen (Medium), 14 December 2026: bitwise float comparison and
// non-null geometry requirement in compareBindings.

#include <cstdint>
#include <cstring>

#include "../../Include/level_model_surface.h"
#include "level_model_images.h"
#include "level_model_harvest.h" // matched R4 oracle: gatherRows, RigidPin/SkinPin, logFail

namespace vk_model_harvest {

using level_model_harvest::gatherRows;
using level_model_harvest::logFail;
using level_model_harvest::RigidPin;
using level_model_harvest::SkinPin;

// Builds one binding from resolved metadata. stageImageNames holds exactly
// stageCount(mode) normalized names in stage order (caller-resolved, so no
// texture-list walk, no rain skip and no extraneous-stage check happens
// here). hands marks the first-person pairing (Hud/HudPN only);
// replicaRows is the accepted draw's own full replica row count (never a
// progressive window count). tessLod/tessProjection are the caller's
// harvest-time capture: the actual calcLOD word of the accepted draw and a
// row-major copy of the live projection it renders with; tessProjection must
// be 16 row-major floats whenever a PN mode can reach this call. Null return
// means success; any other return is the model_* token, already logged
// bounded.
inline const char* buildBinding(level_model_surface::Mode mode,
    const char* const* stageImageNames, uint32_t stages,
    float material, float scale, float parallax, float alphaRef,
    CSkeletonX* skeleton, CROS_impl* ros, bool hands,
    uint32_t replicaRows, float tessLod, const float* tessProjection,
    level_model_surface::Binding& out) {
    if (stageImageNames == nullptr)
        return logFail(nullptr, "model_image_names_missing");
    const uint32_t want = level_model_surface::stageCount(mode);
    if (want == 0u || want > 6u)
        return logFail(nullptr, "model_stage_count");
    if (stages != want)
        return logFail(nullptr, "model_stage_count");
    level_model_surface::Binding binding{};
    binding.mode = mode;
    for (uint32_t s = 0; s < stages; ++s) {
        if (stageImageNames[s] == nullptr)
            return logFail(stageImageNames[s], "model_image_missing");
        binding.images[s] = level_model_images::resolve(stageImageNames[s]);
        if (!binding.images[s])
            return logFail(stageImageNames[s], "model_image_missing");
    }
    binding.material = material;
    if (mode == level_model_surface::Mode::DetailClassic ||
        mode == level_model_surface::Mode::DetailPN)
        binding.scale = scale;
    if (mode == level_model_surface::Mode::Classic ||
        mode == level_model_surface::Mode::DetailClassic)
        binding.parallax = parallax;
    if (mode == level_model_surface::Mode::Aref)
        binding.alphaRef = alphaRef;
    // PN tessellation words, exclusively on the PN modes: the harvest lod
    // word and the row-major projection copied exactly as captured at this
    // accepted draw. A PN draw without a projection pointer fails loudly;
    // every other mode leaves both words zero.
    if (level_model_surface::isPN(mode)) {
        if (tessProjection == nullptr)
            return logFail(nullptr, "model_pn_projection_missing");
        binding.tessLod = tessLod;
        std::memcpy(binding.tessProjection, tessProjection, sizeof(binding.tessProjection));
    }
    if (ros == nullptr)
        return logFail(nullptr, "model_ros_missing");
    const float* hemi = ros->get_hemi_cube();
    if (hemi == nullptr)
        return logFail(nullptr, "model_hemi_missing");
    binding.positive[0] = hemi[CROS_impl::CUBE_FACE_POS_X];
    binding.positive[1] = hemi[CROS_impl::CUBE_FACE_POS_Y];
    binding.positive[2] = hemi[CROS_impl::CUBE_FACE_POS_Z];
    binding.negative[0] = hemi[CROS_impl::CUBE_FACE_NEG_X];
    binding.negative[1] = hemi[CROS_impl::CUBE_FACE_NEG_Y];
    binding.negative[2] = hemi[CROS_impl::CUBE_FACE_NEG_Z];
    if (skeleton == nullptr)
        return logFail(nullptr, "model_skeleton_missing");

    // Identity before allocation: the exact source block, influence count and
    // full replica row count are known without touching a vertex. A cache hit
    // reuses the resident entry with no gather, no pin and no replica rescan;
    // only a miss checks the budgets, sanitizes the replica once and moves it
    // into the cache.
    const char* error = nullptr;
    const void* vertexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;
    ref_smem<vertBoned1W> rigidHold;
    CSkeletonX::SSkinReplica skinHold{};
    const bool rigid = !hands && skeleton->rigidSingle();
    if (rigid) {
        // Single-bone rigid part: the whole 1W block, retained by handle.
        rigidHold = skeleton->retainRigidVertices1W();
        rows = rigidHold.size();
        if (*rigidHold == nullptr || rows == 0u)
            return logFail(nullptr, "model_replica_missing");
        influences = 1u;
        vertexBlock = rigidHold._get();
    } else {
        if (!skeleton->skinReplica(skinHold))
            return logFail(nullptr, "model_replica_missing");
        rows = skinHold.rows;
        if (skinHold.vertices == nullptr || rows == 0u)
            return logFail(nullptr, "model_replica_missing");
        influences = skinHold.influences;
        if (influences < 1u || influences > 4u)
            return logFail(nullptr, "model_influence_count");
        vertexBlock = skinHold.vertexBlock;
    }
    if (rows != replicaRows)
        return logFail(nullptr, "model_replica_mismatch");
    std::shared_ptr<const level_model_bridge::Geometry> geometry =
        level_model_bridge::findGeometry(vertexBlock, influences, rows);
    if (!geometry) {
        if (!level_model_bridge::checkGeometryBudget(rows, error))
            return logFail(nullptr, error);
        std::vector<level_model_bridge::Vertex> verts;
        uint32_t repaired = 0;
        uint32_t nonfinite = 0;
        if (rigid) {
            if (!gatherRows(*rigidHold, rows, verts, repaired, nonfinite, error))
                return logFail(nullptr, error);
        } else {
            switch (influences) {
            case 1:
                if (!gatherRows(static_cast<const vertBoned1W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(nullptr, error);
                break;
            case 2:
                if (!gatherRows(static_cast<const vertBoned2W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(nullptr, error);
                break;
            case 3:
                if (!gatherRows(static_cast<const vertBoned3W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(nullptr, error);
                break;
            default:
                if (!gatherRows(static_cast<const vertBoned4W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(nullptr, error);
                break;
            }
        }
        std::shared_ptr<const void> pin;
        if (rigid) {
            RigidPin* raw = new RigidPin();
            raw->hold = rigidHold;
            pin = std::shared_ptr<const void>(
                raw, [](const void* p) { delete static_cast<const RigidPin*>(p); });
        } else {
            SkinPin* raw = new SkinPin();
            raw->replica = skinHold;
            pin = std::shared_ptr<const void>(
                raw, [](const void* p) { delete static_cast<const SkinPin*>(p); });
        }
        geometry = level_model_bridge::publishGeometry(vertexBlock, influences, rows,
            std::move(verts), repaired, nonfinite, std::move(pin), error);
        if (!geometry)
            return logFail(nullptr, error != nullptr ? error : "model_geometry_invalid");
    }
    binding.geometry = std::move(geometry);
    // Per-draw validation without rehash, exactly like the oracle: the image
    // mip hashes were verified at resolve/publication time and the geometry
    // hash at publishGeometry on the cache miss.
    if (!level_model_surface::validateBinding(binding, hands, replicaRows, false))
        return logFail(nullptr, "model_binding_invalid");
    out = std::move(binding);
    return nullptr;
}

// One independent comparison of a Vulkan-built binding against the real R4
// oracle binding for the same accepted draw. Equal means: identical mode and
// every scalar word bitwise (material, scale, parallax, alphaRef, tessLod, all 16
// projection floats, all six hemisphere words), identical geometry
// hash with both geometries present, and for each of the six image slots the
// same presence, the same normalized name, the same metadata (width, height,
// levels, format) and the same mip-chain hash. firstMismatch names the first
// differing word, or nullptr when equal.
struct CompareResult {
    bool equal = true;
    const char* firstMismatch = nullptr;
};

namespace detail {

inline bool sameFloatBits(float a, float b) {
    uint32_t ba = 0;
    uint32_t bb = 0;
    std::memcpy(&ba, &a, sizeof(ba));
    std::memcpy(&bb, &b, sizeof(bb));
    return ba == bb;
}

} // namespace detail

inline CompareResult compareBindings(const level_model_surface::Binding& vk,
    const level_model_surface::Binding& r4) {
    CompareResult result;
    auto fail = [&result](const char* word) {
        if (result.equal) {
            result.equal = false;
            result.firstMismatch = word;
        }
    };
    if (vk.mode != r4.mode)
        fail("mode");
    if (!detail::sameFloatBits(vk.material, r4.material))
        fail("material");
    if (!detail::sameFloatBits(vk.scale, r4.scale))
        fail("scale");
    if (!detail::sameFloatBits(vk.parallax, r4.parallax))
        fail("parallax");
    if (!detail::sameFloatBits(vk.alphaRef, r4.alphaRef))
        fail("alphaRef");
    if (!detail::sameFloatBits(vk.tessLod, r4.tessLod))
        fail("tessLod");
    if (std::memcmp(vk.tessProjection, r4.tessProjection, sizeof(vk.tessProjection)) != 0)
        fail("tessProjection");
    for (uint32_t i = 0; i < 3u; ++i) {
        if (!detail::sameFloatBits(vk.positive[i], r4.positive[i]))
            fail("positive");
        if (!detail::sameFloatBits(vk.negative[i], r4.negative[i]))
            fail("negative");
    }
    if (vk.geometry == nullptr || r4.geometry == nullptr)
        fail("geometry_presence");
    else if (vk.geometry->hash != r4.geometry->hash)
        fail("geometry_hash");
    for (uint32_t s = 0; s < 6u; ++s) {
        const auto& a = vk.images[s];
        const auto& b = r4.images[s];
        if ((a != nullptr) != (b != nullptr)) {
            fail("image_presence");
            continue;
        }
        if (a == nullptr)
            continue;
        if (a->name != b->name)
            fail("image_name");
        else if (a->width != b->width || a->height != b->height || a->levels != b->levels ||
            a->format != b->format)
            fail("image_metadata");
        else if (a->hash != b->hash)
            fail("image_hash");
    }
    return result;
}

} // namespace vk_model_harvest

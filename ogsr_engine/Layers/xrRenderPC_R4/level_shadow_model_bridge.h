#pragma once
// N7 M2 sun dynamic model shadow caster producer (D). Included from R4
// translation units after stdafx.h / r4.h (level_shadow_bridge.h only: the
// sun harvest walks the genuine cascade graphs there); never from a backend
// header.
//
// Scope: the exact -level_sun arm parsed in level_lighting_bridge.h, no new
// switches. For every mapMatrixPasses[0][0] item of every sun cascade, in map
// order with items in stored order (rigidOrder is false on the deferred sun
// contexts, so the original r_dsgraph_render.cpp traversal order is the map
// order), consider() builds at most one level_shadow_model::Draw or fails the
// view loudly with one bounded LEVELSUNREJECT row. Camera and actor history
// are never touched: no draw, no D3D11 bind, no bone calculation, no
// update_smooth, no old-world read or write. Only the authoritative selected
// live pass (pass 0) is harvested; the caller already rejected every later
// pass before a single model is read.
//
// Identity: the caller resolves the R4 gameplay object id (same
// smart_cast<CObject*> as the DYNINV cast, unknown on null/failed/0xFFFF)
// and lod = calcLOD(item.ssa); consider() takes both as plain values. The
// model hash is FNV-1a 64 over the exact getDebugName() bytes, exactly like
// the DYNINV cast. child is skeleton->rigidChild(). objectWorld is always
// item.Matrix; rigid world is mul_43(item.Matrix, parent bone), skinned world
// is item.Matrix. wvp is Fmatrix::mul(cascade, world): xray mul(A,B) writes
// the B*A word product, which is exactly the row-major world*cascade product
// the portable validator checks (R4 backend order).
//
// VS/PS pairs: opaque shadow_direct_model_<0..4> with dumb, cutout
// shadow_direct_model_aref_<0..4> with shadow_direct_base_aref. The suffix
// must equal the selected influence count (0 rigid, 1..4 skinned); RM_SOFT
// and any other mode fail closed, as do real hull/domain stages (->sh).
// Cutout resolves its pixel stage-0 image through
// level_model_images::resolve with the live ps_r_alphatest_threshold; opaque
// draws carry no image and exactly zero threshold. Missing textures, nulls,
// oversized allocations, out-of-range windows and bad model names all fail
// closed with a short bounded token.
//
// Geometry: one immutable mesh per retained typed source block plus retained
// index block plus replica layout (influences/rows/indexCount), generalizing
// the rigidSingle 1W path with retained handles and reusing the skin replica
// pins for 1B..4B. Position comes from the replica rows, real uv from the
// originals on all influences, joints/weights for nonrigid from
// level_skin_bridge::packRow; rigid joints/weights are exactly zero.
// Nonrigid validation reuses level_skin::detail::validVertex semantics on a
// +Z-normal vertex, and maxJoint is cached on the mesh. The whole VB plus the
// whole IB are stored; every submitted index of the selected window is
// enforced below vertices. Publication runs level_shadow_model::validateMesh.
// At most 4096 geometries and 256 MiB aggregate; bounds are checked before
// any allocation. State drops on level load/unload/failure through
// clearCaches(), called from the live bridge.
//
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include "level_recover_bridge.h"
#include "../../Include/level_gloss.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../Include/level_peaks.h"
#include "../../xr_3da/fmesh.h" // MT_SKELETON_GEOMDEF_PM/ST
#include "../../Include/level_rigid.h" // modelHash over the exact debug name
#include "../../Include/level_shadow.h" // Cascade the draws join
#include "../../Include/level_shadow_model.h" // Draw/Mesh/validateMesh
#include "../xrRender/FBasicVisual.h" // dxRender_Visual
#include "../xrRender/FSkinned.h" // CSkeletonX_PM::rigidWindow
#include "../xrRender/FVisual.h" // Fvisual replica extents
#include "../xrRender/ResourceManager.h" // SPass/STextureList/CTexture
#include "../xrRender/r__dsgraph_types.h" // _MatrixItem
#include "../xrRender/xrRender_console.h" // ps_r_alphatest_threshold
#include "level_model_images.h" // cutout stage-0 resolve
#include "level_skin_bridge.h" // fillPalette/packRow (+SkeletonX.h)

namespace level_shadow_model_bridge
{

// Frozen per-slice caps: geometry entries and aggregate mesh bytes.
constexpr uint32_t kMaxGeometry = 4096u;
constexpr uint64_t kMaxGeometryBytes = 256ull * 1024ull * 1024ull;

// Immutable mesh identity: the retained typed source block plus the retained
// index block plus the replica layout. The entry keeps the replica pins, so
// a freed block can never collide with a later unrelated allocation.
struct GeometryKey
{
    const void* vertexBlock = nullptr;
    const void* indexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;
    uint32_t indexCount = 0;

    friend bool operator==(const GeometryKey&, const GeometryKey&) = default;
};

struct GeometryKeyHash
{
    size_t operator()(const GeometryKey& key) const
    {
        uint64_t state = 14695981039346656037ull;
        auto mix = [&state](uint64_t value) {
            for (int i = 0; i < 8; ++i)
            {
                state ^= (value >> (8 * i)) & 0xFFu;
                state *= 1099511628211ull;
            }
        };
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.vertexBlock)));
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.indexBlock)));
        mix(key.influences);
        mix(key.rows);
        mix(key.indexCount);
        return static_cast<size_t>(state);
    }
};

struct Pin
{
    ref_smem<vertBoned1W> rigidVertices;
    ref_smem<u16> rigidIndices;
    CSkeletonX::SSkinReplica skin;
};

struct GeometryEntry
{
    std::shared_ptr<const level_shadow_model::Mesh> mesh;
    Pin pin; // retains both replica blocks for the entry lifetime
};

struct State
{
    std::unordered_map<GeometryKey, GeometryEntry, GeometryKeyHash> geometry;
    uint64_t geometryBytes = 0;
};

inline State& state()
{
    static State s;
    return s;
}

// Load/unload/poison reset: drops every cached shadow mesh with its retained
// pins and the byte accounting, so a failed or replaced level never leaves
// stale geometry behind. The shared model image cache is owned by the model
// bridge clear path, never duplicated here.
inline void clearCaches()
{
    State& s = state();
    s.geometry.clear();
    s.geometryBytes = 0;
}

namespace detail
{

inline bool nameEq(const char* a, const char* b) noexcept
{
    if (a == nullptr || b == nullptr)
        return false;
    return std::strcmp(a, b) == 0;
}

inline bool startsWith(const char* s, const char* prefix) noexcept
{
    if (s == nullptr || prefix == nullptr)
        return false;
    return std::strncmp(s, prefix, std::strlen(prefix)) == 0;
}

inline const char* vsName(const SPass* pass) noexcept
{
    const SVS* vs = (pass != nullptr) ? pass->vs._get() : nullptr;
    const char* raw = (vs != nullptr) ? vs->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

inline const char* psName(const SPass* pass) noexcept
{
    const SPS* ps = (pass != nullptr) ? pass->ps._get() : nullptr;
    const char* raw = (ps != nullptr) ? ps->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

// Exact shadow model VS match: "<base>_<0..4>" with nothing before or after.
// The aref base is tested first: it starts with the opaque base. Suffix 0 is
// the rigid variant (m_skinning 0 at creation), 1..4 the skinned weights.
inline bool splitModelVs(const char* vsn, bool& cutout, uint32_t& suffix) noexcept
{
    static const char kOpaque[] = "shadow_direct_model";
    static const char kAref[] = "shadow_direct_model_aref";
    cutout = false;
    suffix = 0;
    if (vsn == nullptr)
        return false;
    const char* base = nullptr;
    if (startsWith(vsn, kAref))
    {
        base = kAref;
        cutout = true;
    }
    else if (startsWith(vsn, kOpaque))
    {
        base = kOpaque;
    }
    else
    {
        return false;
    }
    const size_t n = std::strlen(base);
    if (vsn[n] != '_' || vsn[n + 1] < '0' || vsn[n + 1] > '4' || vsn[n + 2] != '\0')
        return false;
    suffix = static_cast<uint32_t>(vsn[n + 1] - '0');
    return true;
}

} // namespace detail

// Geometry-only half of consider(): everything from the visual type check
// through the palette move, shared by the sun shadow path and the emissive
// path. The caller owns the VS/PS pair decision (and the shadow ordinal
// cap/push and the cutout alpha fill); this helper only enforces that the
// skeleton-derived influence count equals expectedSuffix. The output draw
// carries no alpha image and a zero threshold; the shadow caller fills those
// on the cutout path exactly as before.
// The caller must prove item.pVisual non-null. Item is a template so both
// _MatrixItem and _MatrixItemS (same leading fields, no inheritance) bind;
// objectMatrix is the actual world transform (item.Matrix on both callers)
// and cascade the cull/view-projection matrix the WVP is built against.
template <typename Item, typename Reject>
inline bool buildGeometryDraw(const Item& item, const Fmatrix& objectMatrix, const Fmatrix& cascade,
    uint32_t ordinal, float lod, uint32_t object, const char* vsn, const char* psn,
    uint32_t expectedSuffix, Reject&& reject, level_shadow_model::Draw& out, bool* omitted = nullptr)
{
    const uint32_t type = item.pVisual->Type;
    if (type != static_cast<uint32_t>(MT_SKELETON_GEOMDEF_PM) &&
        type != static_cast<uint32_t>(MT_SKELETON_GEOMDEF_ST))
        return reject(vsn, psn, "unknown_type");
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    if (skeleton == nullptr)
        return reject(vsn, psn, "skeleton_cast_failed");
    uint32_t influences = 0;
    if (skeleton->rigidSingle())
    {
        influences = 0;
    }
    else
    {
        influences = skeleton->skinInfluences();
        if (influences < 1u || influences > 4u)
            return reject(vsn, psn, "mode_unsupported");
    }
    if (expectedSuffix != influences)
        return reject(vsn, psn, "suffix_mismatch");
    if (object == 0xFFFFFFFFu || object >= 65535u)
        return reject(vsn, psn, "object_unknown");

    const shared_str modelName = item.pVisual->getDebugName();
    if (modelName.c_str() == nullptr || modelName.c_str()[0] == '\0')
        return reject(vsn, psn, "model_missing");
    const uint64_t model = level_rigid::modelHash(modelName.c_str());
    if (model == 0u)
        return reject(vsn, psn, "model_hash");
    const uint32_t child = skeleton->rigidChild();
    if (!std::isfinite(lod) || lod < level_shadow_model::detail::kMinLod ||
        lod > level_shadow_model::detail::kMaxLod)
        return reject(vsn, psn, "lod_range");

    Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual);
    if (mesh == nullptr)
        return reject(vsn, psn, "mesh_missing");
    // Skeleton parts are never placed in a shared index buffer: the actual
    // call starts at index 0 (ST) or at the PM window offset.
    if (mesh->iBase != 0u)
        return reject(vsn, psn, "index_base");
    uint32_t first = 0;
    uint32_t count = 0;
    uint32_t vertices = 0;
    if (type == static_cast<uint32_t>(MT_SKELETON_GEOMDEF_PM))
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(item.pVisual);
        if (pm == nullptr)
            return reject(vsn, psn, "pm_cast_failed");
        uint32_t numVerts = 0;
        uint32_t offset = 0;
        uint32_t numTris = 0;
        if (!pm->rigidWindow(lod, numVerts, offset, numTris))
            return reject(vsn, psn, "window_missing");
        if (numTris > (UINT32_MAX / 3u))
            return reject(vsn, psn, "index_count_overflow");
        vertices = numVerts;
        first = offset; // absolute: iBase is proven 0 above
        count = numTris * 3u;
    }
    else
    {
        // CSkeletonX_ST::Render passes offset 0 and the part's full range.
        if (mesh->dwPrimitives > (UINT32_MAX / 3u))
            return reject(vsn, psn, "index_count_overflow");
        vertices = mesh->vCount;
        first = 0;
        count = mesh->dwPrimitives * 3u;
    }
    if (count == 0u || (count % 3u) != 0u)
        return reject(vsn, psn, "index_count");

    // Replicas below: the retained typed source block plus the retained
    // index block. Raw pointers are only read while a pin is held.
    Pin pin;
    const void* vertexBlock = nullptr;
    const void* indexBlock = nullptr;
    uint32_t rows = 0;
    uint32_t indexCount = 0;
    const uint16_t* indices = nullptr;
    uint32_t boneCount = 0;
    CKinematics* parent = nullptr;
    Fmatrix worldF;
    if (influences == 0u)
    {
        pin.rigidVertices = skeleton->retainRigidVertices1W();
        rows = pin.rigidVertices.size();
        if (*pin.rigidVertices == nullptr || rows == 0u || rows != mesh->vCount)
            return reject(vsn, psn, "vertex_replica_mismatch");
        pin.rigidIndices = skeleton->retainRigidIndices();
        indexCount = pin.rigidIndices.size();
        indices = *pin.rigidIndices;
        if (indices == nullptr || indexCount != mesh->iCount || indexCount < 3u)
            return reject(vsn, psn, "index_replica_mismatch");
        vertexBlock = pin.rigidVertices._get();
        indexBlock = pin.rigidIndices._get();
        if (vertexBlock == nullptr || indexBlock == nullptr)
            return reject(vsn, psn, "replica_identity_missing");
        parent = skeleton->rigidParent();
        if (parent == nullptr)
            return reject(vsn, psn, "parent_missing");
        const uint32_t bone = skeleton->rigidBone();
        if (bone >= parent->LL_BoneCount())
            return reject(vsn, psn, "bone_out_of_range");
        worldF.mul_43(objectMatrix, parent->LL_GetTransform_R(static_cast<u16>(bone)));
    }
    else
    {
        if (!skeleton->skinReplica(pin.skin))
            return reject(vsn, psn, "replica_missing");
        if (pin.skin.influences != influences)
            return reject(vsn, psn, "replica_influence_mismatch");
        rows = pin.skin.rows;
        indexCount = pin.skin.indexCount;
        indices = pin.skin.index;
        if (pin.skin.vertices == nullptr || rows == 0u || rows != mesh->vCount)
            return reject(vsn, psn, "vertex_replica_mismatch");
        if (indices == nullptr || indexCount != mesh->iCount || indexCount < 3u)
            return reject(vsn, psn, "index_replica_mismatch");
        vertexBlock = pin.skin.vertexBlock;
        indexBlock = pin.skin.indexBlock;
        if (vertexBlock == nullptr || indexBlock == nullptr)
            return reject(vsn, psn, "replica_identity_missing");
        boneCount = skeleton->skinBones();
        if (boneCount == 0u || boneCount > 128u)
            return reject(vsn, psn, "bone_count");
        parent = skeleton->rigidParent();
        if (parent == nullptr)
            return reject(vsn, psn, "parent_missing");
        if (boneCount > parent->LL_BoneCount())
            return reject(vsn, psn, "bone_count_exceeds_parent");
        worldF = objectMatrix;
    }
    // Bounds before any allocation.
    if (rows < 1u || rows > 65536u)
        return reject(vsn, psn, "vertex_range");
    if (indexCount < 3u || indexCount > 3145728u)
        return reject(vsn, psn, "index_range");
    if (static_cast<uint64_t>(first) + static_cast<uint64_t>(count) > static_cast<uint64_t>(indexCount))
        return reject(vsn, psn, "window_range");
    if (vertices == 0u || vertices > rows)
        return reject(vsn, psn, "vertex_window");

    State& s = state();
    const GeometryKey key{vertexBlock, indexBlock, influences, rows, indexCount};
    std::shared_ptr<const level_shadow_model::Mesh> geometry;
    const auto found = s.geometry.find(key);
    if (found != s.geometry.end())
    {
        geometry = found->second.mesh;
    }
    else
    {
        if (s.geometry.size() >= kMaxGeometry)
            return reject(vsn, psn, "geometry_limit");
        const uint64_t bytes =
            static_cast<uint64_t>(rows) * 44ull + static_cast<uint64_t>(indexCount) * 2ull;
        if (s.geometryBytes + bytes > kMaxGeometryBytes)
            return reject(vsn, psn, "geometry_bytes");
        auto built = std::make_shared<level_shadow_model::Mesh>();
        built->influences = influences;
        built->ib.assign(indices, indices + indexCount);
        built->vb.resize(rows);
        uint32_t maxJoint = 0;
        if (influences == 0u)
        {
            const vertBoned1W* src = *pin.rigidVertices;
            for (uint32_t r = 0; r < rows; ++r)
            {
                if (!std::isfinite(src[r].P.x) || !std::isfinite(src[r].P.y) || !std::isfinite(src[r].P.z))
                    return reject(vsn, psn, "position_not_finite");
                if (!std::isfinite(src[r].u) || !std::isfinite(src[r].v))
                    return reject(vsn, psn, "uv_not_finite");
                level_shadow_model::Vertex& v = built->vb[r];
                v.position[0] = src[r].P.x;
                v.position[1] = src[r].P.y;
                v.position[2] = src[r].P.z;
                v.uv[0] = src[r].u;
                v.uv[1] = src[r].v;
                // Rigid joints/weights stay exactly zero (value-init).
            }
        }
        else
        {
            const char* error = nullptr;
            bool nonFinite = false;
            for (uint32_t r = 0; r < rows; ++r)
            {
                level_skin::Vertex packed{};
                if (!level_skin_bridge::packRow(pin.skin, r, influences, packed, error, &nonFinite))
                {
                    // Weight refusal: no draw and no reject, as in the main view.
                    if (level_skin_bridge::omitRefused(modelName.c_str(), error))
                    {
                        if (omitted)
                            *omitted = true;
                        return false;
                    }
                    return reject(vsn, psn, error);
                }
                float u = 0.f;
                float v = 0.f;
                switch (influences)
                {
                case 1u:
                {
                    const vertBoned1W* t = static_cast<const vertBoned1W*>(pin.skin.vertices);
                    u = t[r].u;
                    v = t[r].v;
                    break;
                }
                case 2u:
                {
                    const vertBoned2W* t = static_cast<const vertBoned2W*>(pin.skin.vertices);
                    u = t[r].u;
                    v = t[r].v;
                    break;
                }
                case 3u:
                {
                    const vertBoned3W* t = static_cast<const vertBoned3W*>(pin.skin.vertices);
                    u = t[r].u;
                    v = t[r].v;
                    break;
                }
                default:
                {
                    const vertBoned4W* t = static_cast<const vertBoned4W*>(pin.skin.vertices);
                    u = t[r].u;
                    v = t[r].v;
                    break;
                }
                }
                if (!std::isfinite(u) || !std::isfinite(v))
                    return reject(vsn, psn, "uv_not_finite");
                level_shadow_model::Vertex& dst = built->vb[r];
                dst.position[0] = packed.position[0];
                dst.position[1] = packed.position[1];
                dst.position[2] = packed.position[2];
                dst.uv[0] = u;
                dst.uv[1] = v;
                for (uint32_t j = 0; j < 4u; ++j)
                {
                    dst.joints[j] = packed.joints[j];
                    dst.weights[j] = packed.weights[j];
                }
                for (uint32_t j = 0; j < influences; ++j)
                {
                    const uint32_t joint = static_cast<uint32_t>(dst.joints[j]);
                    if (joint >= boneCount)
                        return reject(vsn, psn, "joint_out_of_range");
                    if (joint > maxJoint)
                        maxJoint = joint;
                }
            }
            if (nonFinite)
                level_skin_bridge::reportNonFinite(modelName.c_str());
        }
        built->maxJoint = maxJoint;
        built->hash = level_shadow_model::meshHash(*built);
        if (!level_shadow_model::validateMesh(*built))
            return reject(vsn, psn, "mesh_invalid");
        GeometryEntry entry;
        entry.mesh = built;
        entry.pin = std::move(pin);
        s.geometry.emplace(key, std::move(entry));
        s.geometryBytes +=
            static_cast<uint64_t>(rows) * 44ull + static_cast<uint64_t>(indexCount) * 2ull;
        geometry = built;
    }
    if (geometry == nullptr)
        return reject(vsn, psn, "mesh_missing");
    // Selected window, checked once per draw against the immutable mesh.
    for (uint32_t i = 0; i < count; ++i)
    {
        if (static_cast<uint32_t>(geometry->ib[static_cast<size_t>(first) + i]) >= vertices)
            return reject(vsn, psn, "index_window");
    }

    std::vector<level_skin::Bone> palette;
    if (influences != 0u)
    {
        if (!level_skin_bridge::fillPalette(parent, boneCount, palette))
            return reject(vsn, psn, "palette_not_finite");
    }

    level_shadow_model::Draw& drawn = out;
    drawn.ordinal = ordinal;
    drawn.type = type;
    drawn.object = object;
    drawn.child = child;
    drawn.model = model;
    drawn.lod = lod;
    drawn.first = first;
    drawn.count = count;
    drawn.vertices = vertices;
    static_assert(sizeof(drawn.objectWorld) == sizeof(objectMatrix), "objectWorld must be 16 floats");
    std::memcpy(drawn.objectWorld, &objectMatrix, sizeof(drawn.objectWorld));
    static_assert(sizeof(drawn.world) == sizeof(worldF), "world must be 16 floats");
    std::memcpy(drawn.world, &worldF, sizeof(drawn.world));
    if (!level_shadow_model::detail::finiteMatrix(drawn.objectWorld) ||
        !level_shadow_model::detail::affineMatrix(drawn.objectWorld))
        return reject(vsn, psn, "object_world_invalid");
    if (!level_shadow_model::detail::finiteMatrix(drawn.world) ||
        !level_shadow_model::detail::affineMatrix(drawn.world))
        return reject(vsn, psn, "world_invalid");
    Fmatrix wvpF;
    wvpF.mul(cascade, worldF);
    std::memcpy(drawn.wvp, &wvpF, sizeof(drawn.wvp));
    drawn.mesh = geometry;
    drawn.palette = std::move(palette);
    return true;
}

// One mapMatrixPasses[0][0] item of one cascade. lod is the caller's
// calcLOD(item.ssa) word and object its resolved R4 gameplay id (0xFFFFFFFF
// when the item has no attributable gameplay object). cascade is the
// cascade's Fmatrix cull_xform. Appends one draw and consumes one ordinal on
// success; logs one bounded LEVELSUNREJECT row and changes nothing on
// failure. The caller releases the sun and poisons the view.
inline bool consider(SPass* pass, const R_dsgraph::_MatrixItem& item, float lod, uint32_t object,
    const Fmatrix& cascade, uint32_t dev, uint32_t play, bool pip,
    level_shadow::Cascade& kc, uint32_t& ordinal, const char** why = nullptr)
{
    auto reject = [&](const char* vsn, const char* psn, const char* reason) {
        if (why)
            *why = reason;
        if (level_recover::rowDue(reason))
            Msg("LEVELSUNREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
            vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", object,
            reason != nullptr ? reason : "unknown");
        return false;
    };

    if (pass == nullptr)
        return reject(nullptr, nullptr, "null_pass");
    if (item.pVisual == nullptr)
        return reject(nullptr, nullptr, "null_visual");
    const char* vsn = detail::vsName(pass);
    const char* psn = detail::psName(pass);
    // Real hull/domain stages never belong to a depth pair.
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if (hs != nullptr && hs->present)
        return reject(vsn, psn, "hs_present");
    if (ds != nullptr && ds->present)
        return reject(vsn, psn, "ds_present");
    bool cutout = false;
    uint32_t suffix = 0;
    if (!detail::splitModelVs(vsn, cutout, suffix))
        return reject(vsn, psn, "unknown_pair");
    if (cutout)
    {
        if (!detail::nameEq(psn, "shadow_direct_base_aref"))
            return reject(vsn, psn, "unknown_pair");
    }
    else if (!detail::nameEq(psn, "dumb"))
    {
        return reject(vsn, psn, "unknown_pair");
    }

    level_shadow_model::Draw drawn{};
    bool omitted = false;
    if (!buildGeometryDraw(item, item.Matrix, cascade, ordinal, lod, object, vsn, psn,
            suffix, reject, drawn, &omitted))
        return omitted;
    if (cutout)
    {
        STextureList* list = pass->T._get();
        if (list == nullptr)
            return reject(vsn, psn, "cutout_texture_list_missing");
        // Stage 0 is the only sampled slot: a null entry rejects at once,
        // even when a second valid stage-0 entry follows it, and a second
        // entry of any kind is a duplicate.
        const CTexture* stage0 = nullptr;
        for (const auto& e : *list)
        {
            if (e.first != 0u)
                continue;
            const CTexture* tex = e.second._get();
            if (tex == nullptr)
                return reject(vsn, psn, "cutout_stage_null");
            if (stage0 != nullptr)
                return reject(vsn, psn, "cutout_stage_duplicate");
            stage0 = tex;
        }
        if (stage0 == nullptr)
            return reject(vsn, psn, "cutout_stage_missing");
        const char* stageName = stage0->GetName();
        if (stageName == nullptr || stageName[0] == '\0')
            return reject(vsn, psn, "cutout_stage_name");
        drawn.alpha = level_model_images::resolve(stageName);
        if (drawn.alpha == nullptr)
            return reject(vsn, psn, "cutout_image_missing");
        if (!level_model_surface::validateImage(*drawn.alpha, false))
            return reject(vsn, psn, "cutout_image_invalid");
        drawn.alphaRef = level_gloss::alphaRef(ps_r_alphatest_threshold);
        if (!std::isfinite(drawn.alphaRef) || drawn.alphaRef < 0.f || drawn.alphaRef > 1.f)
            return reject(vsn, psn, "alphatest_range");
    }
    // Cascade submission cap before the push: ordinals are dense from zero
    // across statics, trees and models, so the next ordinal must stay below
    // the portable per-cascade limit.
    level_peaks::note(level_peaks::List::shadow_ordinal, ordinal + 1, level_shadow::kMaxDrawsPerCascade);
    if (ordinal >= level_shadow::kMaxDrawsPerCascade)
        return reject(vsn, psn, "draw_limit");
    kc.models.push_back(std::move(drawn));
    ++ordinal;
    return true;
}

} // namespace level_shadow_model_bridge

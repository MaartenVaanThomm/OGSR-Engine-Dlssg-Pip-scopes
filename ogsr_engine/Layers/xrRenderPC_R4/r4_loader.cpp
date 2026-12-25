#include "stdafx.h"

// N6.1 rigid stream attach and level lifetime hooks by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.2 skin stream attach by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.

// N4.2 R4 control surface registration and N1 catalog bridge by Amazon Ergo
// 1.0 (Bedrock US), model ID us.amazon.ergo-1.0, provider amazon-bedrock,
// December 2026.
// N4.3 R4 ST/PM foliage registration by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N4.4 R4 lit atmosphere reference views by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0; amazon-bedrock).
// Marker fix byline: Mistral Vibe (mistral-large-4-0.0), 14 December 2026.
// N7.1 static gate integration hardening by Gemini 4 Hydrogen (Medium), 14 December 2026.
// N71StaticHook3 safe disconnect/quit on armed static gate failure by Gemini 4 Hydrogen (Medium) (Google Antigravity, T3 Code), 14 December 2026.
#include "r4.h"

#include "../xrRender/ResourceManager.h"
#include "../xrRender/fbasicvisual.h"

#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/xrLevel.h"
#include "../../xr_3da/x_ray.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xrCore/stream_reader.h"

#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../xrRender/FHierrarhyVisual.h"
#include "../xrRender/FVisual.h"
#include "r4_level_inventory.h"
#include "../../Include/level_catalog.h"
#include "../../Include/level_backend.h"
#include "level_collect_load.h"

#include <Utilities/FlexibleVertexFormat.h>

#include "../xrRenderDX10/3DFluid/dx103DFluidVolume.h"
#include "../../xr_3da/vk_startup.h"
#include "cordon_rigid.h" // N6.1 (Claude Sonnet 5.5)
#include "cordon_skin.h" // N6.2 (Claude Sonnet 5.5)
#include "cordon_hands.h" // N6.3 (Claude Sonnet 5.5)
#include "../../Include/cordon_camera.h"
#include <cmath>
#include <d3dcompiler.h>
#include "r4_level_diagnostic.h"
#include "cordon_live.h"
#include "../xrRender/FProgressive.h"
#include "../xrRender/FTreeVisual.h"
#include "../../Include/level_foliage.h"
#include "../../Include/level_reader.h"
#include "../../Include/level_reader_catalog.h"
#include "../../Include/vk_surface_draws.h"
#include "vk_level_textures.h"
#if !defined(OGSR_R4_STATIC_MATERIAL_ORACLE)
#define OGSR_R4_STATIC_MATERIAL_ORACLE 1
#define OGSR_R4_STATIC_MATERIAL_ORACLE_LOCAL 1
#endif
// The oracle keeps a smaller level_gloss_loader::State than the collector's loader;
// under one name the linker merges their static storage (C4743).
#define level_gloss_loader level_gloss_loader_oracle
#include "r4_static_material_oracle.h" // N7 M1 -level_static_inputs matched R4 oracle (Mistral Vibe, mistral-large-4-0); locally enabled for r4_loader.cpp only (Gemini 4 Hydrogen (Medium))
#undef level_gloss_loader
#if defined(OGSR_R4_STATIC_MATERIAL_ORACLE_LOCAL)
#undef OGSR_R4_STATIC_MATERIAL_ORACLE
#undef OGSR_R4_STATIC_MATERIAL_ORACLE_LOCAL
#endif

namespace {
// Adapter: the only place API vertex declarations become API-independent data
// (r4_level_inventory.h). D3DDECLTYPE / D3DDECLUSAGE numeric values are D3D9 (stable).
uint8_t levelInvType(unsigned t)
{
    static const uint8_t map[] = {r4level::Float1, r4level::Float2, r4level::Float3, r4level::Float4, r4level::Color4x8,
        r4level::UByte4, r4level::Short2, r4level::Short4, r4level::UByte4N, r4level::Short2N, r4level::Short4N,
        r4level::UShort2N, r4level::UShort4N, r4level::UDec3, r4level::Dec3N, r4level::Float16x2, r4level::Float16x4};
    return t < sizeof(map) ? map[t] : uint8_t(r4level::TypeUnknown);
}
uint8_t levelInvUsage(unsigned u)
{
    static const uint8_t map[] = {r4level::Position, r4level::BlendWeight, r4level::BlendIndices, r4level::Normal,
        r4level::PointSize, r4level::TexCoord, r4level::Tangent, r4level::Binormal, r4level::TessFactor,
        r4level::PositionT, r4level::Color, r4level::Fog, r4level::Depth, r4level::Sample};
    return u < sizeof(map) ? map[u] : uint8_t(r4level::UsageUnknown);
}
r4level::VertexLayout levelInvLayout(const D3DVERTEXELEMENT9* dcl, u32 stride, u32 vertexCount)
{
    r4level::VertexLayout l;
    l.stride = stride;
    l.vertexCount = vertexCount;
    for (const D3DVERTEXELEMENT9* e = dcl; e->Stream != 0xFF; ++e)
    {
        if (l.elementCount == r4level::maxElements)
        {
            l.truncated = true;
            break;
        }
        l.elements[l.elementCount++] = {uint8_t(e->Stream), levelInvType(e->Type), levelInvUsage(e->Usage), uint8_t(e->UsageIndex),
                                        uint8_t(e->Method), uint16_t(e->Offset)};
    }
    return l;
}
void registerLevelVisual(dxRender_Visual* V, u32 index)
{
    r4level::VisualMeta m;
    m.levelIndex = index;
    m.type = V->Type;
    m.shaderId = V->getLevelShaderId();
    if (const auto* f = smart_cast<Fvisual*>(V)) // other visual kinds stay "geometry unknown"
    {
        m.normal = f->lv_normal;
        m.alternate = f->lv_fast;
    }
    r4level::visual(V, m); // pointer is a lookup key only
}

// N3 diagnostic reference. Resolve from the R4 loader, without a Vulkan list,
// a second parse of the packed sources or an imported scene.
bool captureCordonWorld(CRender& renderer, const std::vector<std::string>& family)
{
    wchar_t output[32768];
    const DWORD size = GetEnvironmentVariableW(L"OGSR_R4_WORLD_CAPTURE", output, static_cast<DWORD>(std::size(output)));
    if (!size || size >= std::size(output) || strcmp(g_pGameLevel->name().c_str(), "l01_escape") != 0)
        return false;
    level_view::View view{};
    view.width = Device.dwWidth;
    view.height = Device.dwHeight;
    view.directory = output;
    const auto& camera = cordon_camera::poses[vk_startup::options.pose];
    std::memcpy(view.viewProjection, camera.vp, sizeof(camera.vp));
    for (u32 id = 0; id < renderer.Visuals.size(); ++id)
    {
        auto* visual = renderer.Visuals[id];
        if (visual->Type != MT_NORMAL)
            continue;
        const u32 material = visual->getLevelShaderId();
        if (material >= family.size())
            return false;
        const auto& name = family[material];
        if (name != "default" && name != "def_shaders\\def_vertex" && !name.starts_with("levels\\l01_escape_"))
            continue;
        const auto* mesh = smart_cast<Fvisual*>(visual);
        if (!mesh || !mesh->lv_normal.valid)
            return false;
        const auto& ref = mesh->lv_normal;
        if (ref.vbId >= renderer.nDC.size())
            return false;
        auto* decl = renderer.nDC[ref.vbId].begin();
        const u32 stride = FVF::ComputeVertexSize(decl, 0);
        if (!level_view::hasPositionFloat3Stream0Offset0(levelInvLayout(decl, stride, 0)))
            continue;
        view.draws.push_back({static_cast<u32>(view.draws.size()), id, material, ref.vbId, ref.ibId, stride,
            ref.vBase, ref.vCount, ref.iBase, ref.iCount});
    }
    const bool ok = r4diag::submit(view, renderer);
    Msg("R4WORLD pose=%s play=%u extent=%ux%u draws=%zu ok=%u", camera.name, camera.play, view.width, view.height,
        view.draws.size(), static_cast<unsigned>(ok));
    return ok;
}
// N4.2 R4 control sink: the same decoded LEVELTEX images as the native path,
// owned by the supplied r4surface factory. There is no DLL in this mode, so
// the marker mode is native=0 and upload leaves verifiedHash=0: the LEVELTEX
// image marker keeps '-' for the verified field and no GPU verification is
// claimed.
class R4SurfaceSink
{
    uint32_t expected = 0;
    uint32_t uploaded = 0;
    bool begun = false;
    bool ended = false;

public:
    static constexpr bool nativePath = false;

    bool begin(uint32_t count, const level_texture::Sampler& sampler)
    {
        if (begun || ended || !r4surface::begin(count, sampler)) return false;
        begun = true;
        expected = count;
        return true;
    }

    bool upload(const level_texture::Image& image, uint64_t& verifiedHash)
    {
        verifiedHash = 0;
        if (!begun || ended || !r4surface::active()) return false;
        // The shared loader already inspects the image just before upload, so
        // no duplicate inspect here; verifiedHash stays 0 on success.
        if (!r4surface::upload(image)) return false;
        ++uploaded;
        return true;
    }

    bool end()
    {
        if (!begun || ended || uploaded != expected || !r4surface::complete()) return false;
        ended = true;
        return true;
    }

    bool complete() const { return begun && ended && uploaded == expected; }

    void reset()
    {
        r4surface::reset();
        expected = uploaded = 0;
        begun = ended = false;
    }
};

bool readLevelFile(const char* name, std::vector<uint8_t>& bytes)
{
    IReader* reader = FS.r_open(fsgame::level, name);
    if (!reader) return false;
    const auto* data = static_cast<const uint8_t*>(reader->begin());
    if (data && reader->length())
        bytes.assign(data, data + reader->length());
    FS.r_close(reader);
    return !bytes.empty();
}

// N4.2 R4 control load: decode the same N1 bytes through FS, populate the
// shared level catalog (native=0) and run the common LEVELTEX/THM surface
// loader into the R4 control factory. No Vulkan DLL or R5 resource is used.
bool loadR4Surface(IReader& levelStream)
{
    const auto* levelData = static_cast<const uint8_t*>(levelStream.begin());
    std::vector<uint8_t> geom, geomx;
    if (!levelData || !levelStream.length() ||
        !readLevelFile("level.geom", geom) || !readLevelFile("level.geomx", geomx))
    {
        Msg("R4SURF error missing_packed_geometry");
        return false;
    }

    level_reader::Level level;
    std::string error;
    if (!level_reader::decode({levelData, levelData + levelStream.length()}, geom, geomx, level, error))
    {
        Msg("R4SURF error decode %s", error.c_str());
        return false;
    }
    if (!level_reader::verify_retained(level, error))
    {
        Msg("R4SURF error retained %s", error.c_str());
        return false;
    }
    if (!level_reader_catalog::populate(level, false, level_catalog::instance(), error))
    {
        Msg("R4SURF error catalog %s", error.c_str());
        return false;
    }

    R4SurfaceSink sink;
    const bool foliage = vk_startup::options.foliage;
    const bool atmosphere = vk_startup::options.atmosphere;
    if (atmosphere && !foliage)
    {
        Msg("R4SURF error atmosphere_without_foliage");
        return false;
    }
    const bool loaded = foliage
        ? vk_level_textures::load(level, true, true, sink, vk_startup::options.staticInputs, vk_startup::options.modelInputs)
        : vk_level_textures::load(level, true, false, sink, vk_startup::options.staticInputs, vk_startup::options.modelInputs);
    if (!loaded || !sink.complete())
    {
        r4surface::reset();
        level_catalog::instance().clear();
        Msg("R4SURF error textures");
        return false;
    }
    Msg("R4SURF source geometry=%016llx materials=%016llx graph=%016llx retained=%llu warnings=%u",
        level.geometryHash, level.materialsHash, level.graphHash, level.retainedBytes, level.warnings);
    return true;
}

bool registerLiveReference(CRender& renderer, const std::vector<std::string>& family)
{
    auto& scene = cordon_live::scene;
    scene.meshes.clear();
    scene.meshes.resize(renderer.Visuals.size());
    scene.ibCounts.clear();
    scene.surface = vk_startup::options.surface;
    scene.foliage = vk_startup::options.foliage;
    scene.atmosphere = vk_startup::options.atmosphere;
    uint32_t eligible = 0;
    if (scene.surface)
    {
        scene.ibCounts.reserve(renderer.nIB.size());
        for (auto* ib : renderer.nIB)
        {
            if (!ib)
            {
                scene.ibCounts.push_back(0);
                continue;
            }
            D3D11_BUFFER_DESC desc{};
            ib->GetDesc(&desc);
            scene.ibCounts.push_back((desc.ByteWidth & 1u) ? 0u : desc.ByteWidth / 2u);
        }
    }

    for (u32 id = 0; id < renderer.Visuals.size(); ++id)
    {
        auto* visual = renderer.Visuals[id];
        scene.ids.emplace(visual, id);
        const bool treeST = visual->Type == MT_TREE_ST;
        const bool treePM = visual->Type == MT_TREE_PM;
        const bool tree = treeST || treePM;
        if (visual->Type != MT_NORMAL && visual->Type != MT_PROGRESSIVE &&
            !(scene.surface && scene.foliage && tree))
            continue;
        const u32 material = visual->getLevelShaderId();
        if (!scene.surface)
        {
            if (material >= family.size()) return false;
            const auto& name = family[material];
            if (visual->Type == MT_NORMAL && name != "default" && name != "def_shaders\\def_vertex"
                && !name.starts_with("levels\\l01_escape_")) continue;
        }

        if (tree)
        {
            // N4.3 R4 foliage: use the actual FTreeVisual geometry and payload.
            // Every identity, range, declaration, catalog and payload check is
            // fail-closed; a malformed tree can never silently disappear.
            if (!scene.surface || !scene.foliage || !material)
                return false;
            auto* treeVisual = smart_cast<FTreeVisual*>(visual);
            if (!treeVisual)
                return false;
            const level_geometry::GeometryRef& ref = treeVisual->tree_geom;
            if (!ref.valid || ref.vbId >= renderer.nDC.size() || ref.vbId >= renderer.nVB.size() ||
                ref.ibId >= renderer.nIB.size() || ref.vCount == 0)
                return false;
            if (treeVisual->vBase != ref.vBase || treeVisual->vCount != ref.vCount ||
                treeVisual->iBase != ref.iBase || treeVisual->iCount != ref.iCount)
                return false;
            if (renderer.nVB[ref.vbId] != treeVisual->p_rm_Vertices ||
                renderer.nIB[ref.ibId] != treeVisual->p_rm_Indices)
                return false;
            auto* decl = renderer.nDC[ref.vbId].begin();
            const u32 stride = static_cast<u32>(FVF::ComputeVertexSize(decl, 0));
            if (stride != 32)
                return false;
            const level_geometry::VertexLayout layout = levelInvLayout(decl, stride, ref.vCount);
            if (!vk_surface::canonicalTreeLayout(layout))
                return false;
            auto* vb = renderer.nVB[ref.vbId];
            if (!vb)
                return false;
            D3D11_BUFFER_DESC vbDesc{};
            vb->GetDesc(&vbDesc);
            if ((static_cast<uint64_t>(ref.vBase) + ref.vCount) * stride > vbDesc.ByteWidth ||
                ref.ibId >= scene.ibCounts.size() ||
                static_cast<uint64_t>(ref.iBase) + ref.iCount > scene.ibCounts[ref.ibId])
                return false;

            const level_catalog::VisualEntry* entry = level_catalog::instance().findVisual(id);
            if (!entry || entry->type != visual->Type || entry->shaderId != material ||
                !entry->normal.ref.valid || entry->normal.ref.vbId != ref.vbId ||
                entry->normal.ref.ibId != ref.ibId || entry->normal.ref.vBase != ref.vBase ||
                entry->normal.ref.vCount != ref.vCount || entry->normal.ref.iBase != ref.iBase ||
                entry->normal.ref.iCount != ref.iCount ||
                entry->normal.ref.lodCount != ref.lodCount)
                return false;
            if (material >= family.size())
                return false;

            level_view::Draw draw{};
            draw.visual = id;
            draw.material = material;
            draw.vb = ref.vbId;
            draw.ib = ref.ibId;
            draw.stride = stride;
            draw.baseVertex = ref.vBase;
            draw.vertexCount = ref.vCount;
            draw.firstIndex = ref.iBase;
            draw.indexCount = ref.iCount;
            const level_surface::Binding* binding = nullptr;
            u32 resolvedUv = 0;
            if (!level_surface::resolve(draw, binding, resolvedUv) || !binding || resolvedUv != 24u)
                return false;

            cordon_live::Mesh registered;
            registered.draw = draw;
            registered.type = visual->Type;
            registered.tree = true;
            registered.treePm = treePM;
            registered.progressive = treePM;
            if (treePM)
            {
                if (ref.lodCount == 0)
                    return false;
                u32 windowCount = 0;
                const level_catalog::SlideWindow* windows =
                    level_catalog::instance().getWindows(entry->normal, windowCount);
                if (!windows || windowCount == 0 || windowCount != ref.lodCount ||
                    entry->normal.windowCount != windowCount)
                    return false;
                registered.windows.reserve(windowCount);
                for (u32 w = 0; w < windowCount; ++w)
                {
                    const level_catalog::SlideWindow& window = windows[w];
                    if (window.num_verts > ref.vCount)
                        return false;
                    if (window.num_tris != 0 && window.num_verts == 0)
                        return false;
                    const uint64_t relativeEnd =
                        static_cast<uint64_t>(window.offset) + static_cast<uint64_t>(window.num_tris) * 3u;
                    const uint64_t absoluteEnd = static_cast<uint64_t>(ref.iBase) + relativeEnd;
                    if (relativeEnd > ref.iCount || absoluteEnd > scene.ibCounts[ref.ibId] ||
                        absoluteEnd > UINT32_MAX)
                        return false;
                    registered.windows.push_back({window.offset, window.num_verts, window.num_tris});
                }
            }
            else
            {
                if (ref.lodCount != 0 || entry->normal.windowCount != 0 ||
                    ref.iCount == 0 || (ref.iCount % 3u) != 0u)
                    return false;
            }

            for (u32 f = 0; f < level_foliage::kInstanceFloats; ++f)
            {
                const float value = treeVisual->tree_data.data[f];
                if (!std::isfinite(value))
                    return false;
                registered.treeInstance.data[f] = value;
            }
            scene.meshes[id] = std::move(registered);
            ++eligible;
            continue;
        }

        const auto* mesh = smart_cast<Fvisual*>(visual);
        if (scene.surface)
        {
            if (!mesh || !mesh->lv_normal.valid) continue;
        }
        else
        {
            R_ASSERT(mesh && mesh->lv_normal.valid);
        }
        const auto& ref = mesh->lv_normal;
        if (ref.vbId >= renderer.nDC.size() || ref.ibId >= renderer.nIB.size()) return false;
        auto* decl = renderer.nDC[ref.vbId].begin();
        const u32 stride = FVF::ComputeVertexSize(decl, 0);
        if (!scene.surface)
        {
            if (!level_view::hasPositionFloat3Stream0Offset0(levelInvLayout(decl, stride, 0))) continue;
            auto& m = scene.meshes[id];
            m.draw = {0, id, material, ref.vbId, ref.ibId, stride, ref.vBase, ref.vCount, ref.iBase, ref.iCount};
            if (visual->Type == MT_PROGRESSIVE)
            {
                const auto& windows = smart_cast<FProgressive*>(visual)->normalWindows();
                R_ASSERT(windows.count);
                for (u32 i = 0; i < windows.count; ++i)
                {
                    const auto& w = windows.sw[i];
                    m.windows.push_back({w.offset, w.num_verts, w.num_tris});
                }
            }
            continue;
        }

        // N4.2 surface mode: select from the actual R4 Fvisual range and the
        // actual D3D declaration, then cross-check through the shared catalog
        // (which the native path populates independently from N1 bytes).
        if (material == 0 || ref.vCount == 0) continue;
        if (visual->Type == MT_NORMAL && (ref.iCount == 0 || (ref.iCount % 3u) != 0u)) continue;
        const level_geometry::VertexLayout layout = levelInvLayout(decl, stride, ref.vCount);
        const u32 layoutUv = vk_surface::canonicalUvOffset(layout);
        if (!layoutUv) continue;
        if (material >= family.size()) return false;

        level_view::Draw draw{};
        draw.visual = id;
        draw.material = material;
        draw.vb = ref.vbId;
        draw.ib = ref.ibId;
        draw.stride = stride;
        draw.baseVertex = ref.vBase;
        draw.vertexCount = ref.vCount;
        draw.firstIndex = ref.iBase;
        draw.indexCount = ref.iCount;
        const level_catalog::VisualEntry* entry = level_catalog::instance().findVisual(id);
        if (!entry || entry->type != visual->Type || entry->shaderId != material ||
            !entry->normal.ref.valid || entry->normal.ref.vbId != ref.vbId ||
            entry->normal.ref.ibId != ref.ibId || entry->normal.ref.vBase != ref.vBase ||
            entry->normal.ref.vCount != ref.vCount || entry->normal.ref.iBase != ref.iBase ||
            entry->normal.ref.iCount != ref.iCount ||
            (visual->Type == MT_PROGRESSIVE && entry->normal.ref.lodCount != ref.lodCount))
        {
            Msg("! R4SURF Fvisual range mismatch visual=%u", id);
            return false;
        }
        if (visual->Type == MT_PROGRESSIVE && ref.lodCount == 0) continue;
        const level_surface::Binding* binding = nullptr;
        u32 resolvedUv = 0;
        if (!level_surface::resolve(draw, binding, resolvedUv) || !binding || resolvedUv != layoutUv)
        {
            Msg("! R4SURF resolve visual=%u material=%u vb=%u ib=%u", id, material, ref.vbId, ref.ibId);
            return false;
        }

        auto& m = scene.meshes[id];
        m.draw = draw;
        ++eligible;
        if (visual->Type == MT_NORMAL) continue;

        const auto* progressive = smart_cast<FProgressive*>(visual);
        if (!progressive) return false;
        const auto& windows = progressive->normalWindows();
        if (!windows.count || !windows.sw)
        {
            Msg("! R4SURF progressive windows missing visual=%u", id);
            return false;
        }
        u32 catalogWindowCount = 0;
        const level_catalog::SlideWindow* catalogWindows =
            level_catalog::instance().getWindows(entry->normal, catalogWindowCount);
        if (!catalogWindows || catalogWindowCount != windows.count)
        {
            Msg("! R4SURF progressive window count visual=%u r4=%u n1=%u", id, windows.count, catalogWindowCount);
            return false;
        }
        m.progressive = true;
        m.windows.reserve(windows.count);
        for (u32 i = 0; i < windows.count; ++i)
        {
            const auto& w = windows.sw[i];
            const level_catalog::SlideWindow& check = catalogWindows[i];
            if (w.offset != check.offset || w.num_tris != check.num_tris || w.num_verts != check.num_verts)
            {
                Msg("! R4SURF progressive window mismatch visual=%u index=%u", id, i);
                return false;
            }
            if (w.num_verts > ref.vCount)
            {
                Msg("! R4SURF progressive vertex window visual=%u index=%u", id, i);
                return false;
            }
            if (w.num_tris != 0 && w.num_verts == 0)
            {
                Msg("! R4SURF progressive triangle window has no vertices visual=%u index=%u", id, i);
                return false;
            }
            if (w.num_tris != 0)
            {
                for (const auto& existing : m.windows)
                {
                    if (existing.offset == w.offset && existing.triangles == w.num_tris &&
                        existing.vertices != w.num_verts)
                    {
                        Msg("! R4SURF progressive window span conflict visual=%u index=%u", id, i);
                        return false;
                    }
                }
            }
            const uint64_t relativeEnd =
                static_cast<uint64_t>(w.offset) + static_cast<uint64_t>(w.num_tris) * 3u;
            const uint64_t absoluteEnd = static_cast<uint64_t>(ref.iBase) + relativeEnd;
            if (relativeEnd > ref.iCount || ref.ibId >= scene.ibCounts.size() ||
                absoluteEnd > scene.ibCounts[ref.ibId] || absoluteEnd > UINT32_MAX)
            {
                Msg("! R4SURF progressive absolute IB visual=%u index=%u", id, i);
                return false;
            }
            m.windows.push_back({w.offset, w.num_verts, w.num_tris});
        }
    }
    if (scene.surface && eligible == 0)
    {
        Msg("! R4SURF no eligible static surfaces");
        return false;
    }
    cordon_rigid::onLevelLoad(); // [N6.1] new level generation, no continuity across levels
    return true;
}
bool g_staticGateFailed = false;

void failStaticGate(const char* reason)
{
    g_staticGateFailed = true;
    cordon_live::scene = {};
    r4_static_material_oracle::oracleUnload();
    vk_level_textures::unload();
    level_catalog::instance().clear();
    r4surface::reset();
    if (reason && reason[0] != '\0')
        Msg("LEVELSTATIC error %s", reason);
    // Disconnect before quit so CApplication::OnEvent(eDisconnect) tears down
    // g_pGameLevel and invokes CRender::level_Unload() while Device/Resources
    // are still live, preventing CRender::~CRender() -> Shader::~Shader() atexit crash.
    if (Engine.Event.Peek("KERNEL:disconnect") == FALSE)
        Engine.Event.Defer("KERNEL:disconnect");
    if (Engine.Event.Peek("KERNEL:quit") == FALSE)
        Engine.Event.Defer("KERNEL:quit");
}
} // namespace

void cordon_live::referenceFrame()
{
    if (g_staticGateFailed) return;
    const auto& s = scene.sample;
    const int capture = capturePlay(s.play);
    if (capture < 0) return;
    // [N6.3] -level_ui: the sampled world planes go to OGSR_VK_OUTPUT\f<device frame>, the same
    // root and naming as the Vulkan side (the UI bridge reads main.color.raw from there).
    const bool flat = vk_startup::options.flat;
    wchar_t root[32768];
    const DWORD size = GetEnvironmentVariableW(flat ? L"OGSR_VK_OUTPUT" : L"OGSR_R4_WORLD_CAPTURE", root, static_cast<DWORD>(std::size(root)));
    if (!size || size >= std::size(root) || s.invalid)
    {
        Msg("! CORDONLIVE invalid reference");
        return;
    }
    level_view::View view{};
    view.width = Device.dwWidth;
    view.height = Device.dwHeight;
    view.directory = std::wstring(root) + L"\\f" + std::to_wstring(flat ? capture : s.play);
    std::memcpy(view.viewProjection, &s.vp._11, sizeof(view.viewProjection));
    view.draws = s.draws;
    view.foliage = scene.foliage;
    if (scene.foliage)
        view.trees = s.trees;
    if (vk_startup::options.rigid)
    {
        // [N6.1] The stream committed for exactly this device frame, or no frame:
        // a failed or missing rigid harvest never renders a static-only view.
        if (!cordon_rigid::attach(view.rigid, Device.dwFrame))
        {
            Msg("! CORDONREF rigid stream unavailable play=%d dev=%u", s.play, Device.dwFrame);
            Msg("CORDONREF play=%d draws=%zu ok=0", s.play, view.draws.size());
            return;
        }
        // [N6.2] -r4_skin: the skin stream of the same device frame, with the same
        // fail-closed rule (the rigid stream above already proved the frame).
        if (vk_startup::options.skin && !cordon_skin::attach(view.skin, Device.dwFrame))
        {
            Msg("! CORDONREF skin stream unavailable play=%d dev=%u", s.play, Device.dwFrame);
            Msg("CORDONREF play=%d draws=%zu ok=0", s.play, view.draws.size());
            return;
        }
        // [N6.3] -level_hands: the hand stream and HUD projection of the same device
        // frame (active, possibly empty), with the same fail-closed rule: a failed
        // or missing hand harvest never renders a hand-free view.
        if (vk_startup::options.hands && !cordon_hands::attach(view.hands, view.handsProjection, Device.dwFrame))
        {
            Msg("! CORDONREF hands stream unavailable play=%d dev=%u", s.play, Device.dwFrame);
            Msg("CORDONREF play=%d draws=%zu ok=0", s.play, view.draws.size());
            return;
        }
    }
    if (scene.atmosphere)
    {
        if (!s.atmosphereValid)
        {
            Msg("! R4 atmosphere snapshot failed: %s",
                s.atmosphereError.empty() ? "atmosphere_validation_failed" : s.atmosphereError.c_str());
            return;
        }
        std::string atmosphereError;
        if (!level_atmosphere::validate(s.atmosphere, atmosphereError))
        {
            Msg("! R4 atmosphere validation failed: %s", atmosphereError.c_str());
            return;
        }
        view.atmosphere = s.atmosphere;
        view.lit = true;
    }
    bool valid = true;
    if (scene.foliage)
    {
        std::string error;
        valid = level_foliage::validate(view, error);
        if (!valid)
            Msg("! R4FOLIAGE validation failed: %s", error.c_str());
    }
    const bool ok = valid && CreateDirectoryW(view.directory.c_str(), nullptr) &&
        r4diag::submit(view, RImplementation);
    Msg("CORDONREF play=%d draws=%zu ok=%u", s.play, view.draws.size(), unsigned(ok));
}

void CRender::level_Load(IReader* fs)
{
    R_ASSERT(0 != g_pGameLevel);
    R_ASSERT(!b_loaded);
    g_staticGateFailed = false;

    u32 m_base, c_base, m_lmaps, c_lmaps;
    Device.m_pRender->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("~ LevelResources load...");
    Msg("~ LevelResources - base: %d, %d K", c_base, m_base / 1024);
    Msg("~ LevelResources - lmap: %d, %d K", c_lmaps, m_lmaps / 1024);

    // Begin
    pApp->LoadBegin();
    Device.m_pRender->DeferredLoad(TRUE);

    // Catalog and uploads of the shared collector (-vk_collect only).
    const bool catalogActive = level_backend::catalogUploads();
    if (catalogActive)
        level_collect_load::begin();

    IReader* chunk;

    const bool referenceWorld = vk_startup::options.reference || vk_startup::options.liveReference;
    std::vector<std::string> worldFamilies;
    // Shaders
    g_pGamePersistent->LoadTitle("st_loading_shaders");
    {
        chunk = fs->open_chunk(fsL_SHADERS);
        R_ASSERT(chunk, "Level doesn't builded correctly.");
        const u32 count = chunk->r_u32();
        Shaders.resize(count);
        if (referenceWorld) worldFamilies.resize(count);
        if (catalogActive && !level_catalog::instance().beginShaders(count))
            FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
        for (u32 i = 0; i < count; i++) // skip first shader as "reserved" one
        {
            string512 n_sh, n_tlist;
            LPCSTR n = LPCSTR(chunk->pointer());
            chunk->skip_stringZ();
            if (catalogActive && !level_catalog::instance().addShader(i, n))
                FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
            if (0 == n[0])
                continue;
            xr_strcpy(n_sh, n);
            const LPSTR delim = strchr(n_sh, '/');
            *delim = 0;
            xr_strcpy(n_tlist, delim + 1);
            if (referenceWorld)
            {
                auto& family = worldFamilies[i];
                family = n_sh;
                for (auto& ch : family)
                    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            Shaders[i] = dxRenderDeviceRender::Instance().Resources->Create(n_sh, n_tlist);
            if (r4level::enabled())
                r4level::shader(i, n);
        }
        chunk->close();
    }

    // Components
    Wallmarks = xr_new<CWallmarksEngine>();
    Details = xr_new<CDetailManager>();

    {
        // VB,IB,SWI
        g_pGamePersistent->LoadTitle("st_loading_geometry");
        {
            CStreamReader* geom = FS.rs_open(fsgame::level, fsgame::level_files::level_geom);
            R_ASSERT(geom, "level.geom");
            LoadBuffers(geom, FALSE);
            LoadSWIs(geom);
            FS.r_close(geom);
        }

        //...and alternate/fast geometry
        {
            CStreamReader* geom = FS.rs_open(fsgame::level, fsgame::level_files::level_geomx);
            R_ASSERT(geom, "level.geomX");
            LoadBuffers(geom, TRUE);
            FS.r_close(geom);
        }

        // Visuals
        g_pGamePersistent->LoadTitle("st_loading_spatial_db");
        chunk = fs->open_chunk(fsL_VISUALS);
        LoadVisuals(chunk);
        chunk->close();
        if (catalogActive)
            level_collect_load::finish(Shaders);
        if (vk_startup::options.liveReference)
        {
            const bool staticArmed = vk_startup::options.staticInputs;
            bool liveRefOk = true;
            if (vk_startup::options.surface && !loadR4Surface(*fs))
            {
                if (staticArmed)
                {
                    failStaticGate("r4surf_load_failed");
                    liveRefOk = false;
                }
                else
                {
                    level_catalog::instance().clear();
                    vk_level_textures::unload();
                    r4surface::reset();
                    FATAL("R4SURF surface load failed");
                    return;
                }
            }
            if (vk_startup::options.modelInputs && !vk_model_material::ready())
            {
                failStaticGate("model_material_not_ready");
                liveRefOk = false;
            }
            if (liveRefOk && !registerLiveReference(*this, worldFamilies))
            {
                Msg("! R4SURF live registration failed");
                if (staticArmed)
                {
                    failStaticGate("live_registration_failed");
                    liveRefOk = false;
                }
                else
                {
                    cordon_live::scene = {};
                    level_catalog::instance().clear();
                    vk_level_textures::unload();
                    r4surface::reset();
                    FATAL("R4SURF live registration failed");
                    return;
                }
            }

            // [N7 M1] -level_static_inputs: hook the matched R4 oracle exactly once,
            // after the renderer's real Shaders have loaded above and the new static
            // material catalog is ready (loadR4Surface ran the vk_level_textures
            // hook). The comparison is based on the actual per-generation SPass
            // inventory. The active catalog keeps the appended real names during
            // oracleCheckAll so realNames and bind() catalog-size checks stay
            // consistent, and an RAII guard restores the active catalog on every
            // path before any fail-closed cleanup runs.
            if (staticArmed && liveRefOk)
            {
                if (!vk_startup::options.surface || !vk_static_material::ready())
                {
                    failStaticGate("missing_catalog");
                }
                else
                {
                    const char* failReason = nullptr;
                    {
                        auto& texCat = level_texture::instance();
                        const size_t activeNames = texCat.names.size();
                        const bool activeReady = texCat.ready;
                        struct OracleCatalogGuard
                        {
                            level_texture::Catalog& cat;
                            size_t activeNames;
                            bool activeReady;
                            ~OracleCatalogGuard()
                            {
                                if (cat.names.size() > activeNames)
                                    cat.names.resize(activeNames);
                                cat.ready = activeReady;
                                r4_static_material_oracle::oracleUnload();
                            }
                        } oracleGuard{texCat, activeNames, activeReady};

                        if (!r4_static_material_oracle::oracleLoad(Shaders))
                        {
                            Msg("! LEVELSTATIC oracle load failed");
                            Msg("LEVELSTATIC oracle ok=0 stage=load");
                            failReason = "oracle_load_failed";
                        }
                        else
                        {
                            const std::vector<std::string> vkNames(texCat.names.begin(),
                                texCat.names.begin() + static_cast<ptrdiff_t>(activeNames));
                            const std::vector<std::string>& realNames = texCat.names;
                            const level_static_material::LiveParams live =
                                r4_static_material_oracle::oracleLiveParams();
                            const auto report = r4_static_material_oracle::oracleCheckAll(Shaders,
                                vk_static_material::generation().resolver, live, vkNames, realNames);

                            level_catalog::Fnv1a64 digest;
                            for (const std::string& name : realNames)
                                digest.updateStringWithNul(name.c_str());
                            char digestHex[17];
                            level_catalog::Fnv1a64::formatHex(digest.state, digestHex, sizeof(digestHex));
                            Msg("LEVELSTATIC oracle checked=%u matched=%u mismatched=%u real_classified_vk_not=%u digest=%s",
                                report.checked, report.matched, report.mismatched, report.realClassifiedVkNot,
                                digestHex);
                            for (const std::string& line : report.first) // bounded per-shader diagnostics (max 16)
                                Msg("LEVELSTATIC mismatch %s", line.c_str());

                            const bool ok = report.checked > 0 &&
                                            report.matched == report.checked &&
                                            report.mismatched == 0 &&
                                            report.realClassifiedVkNot == 0;
                            if (!ok)
                            {
                                Msg("! LEVELSTATIC oracle comparison failed checked=%u matched=%u mismatched=%u real_classified_vk_not=%u",
                                    report.checked, report.matched, report.mismatched, report.realClassifiedVkNot);
                                Msg("LEVELSTATIC oracle ok=0 stage=compare");
                                failReason = report.checked == 0 ? "oracle_checked_empty" : "oracle_mismatch";
                            }
                            else
                            {
                                Msg("LEVELSTATIC oracle ok=1");
                            }
                        }
                    }
                    if (failReason != nullptr)
                        failStaticGate(failReason);
                }
            }
        }
        else if (referenceWorld && !captureCordonWorld(*this, worldFamilies))
            Msg("! R4WORLD diagnostic failed");

        // Details
        g_pGamePersistent->LoadTitle("st_loading_details");
        Details->Load();
    }

    // Sectors
    g_pGamePersistent->LoadTitle("st_loading_sectors_portals");
    LoadSectors(fs);

    // 3D Fluid
    Load3DFluid();

    // HOM
    HOM.Load();

    // Lights
    // pApp->LoadTitle			("Loading lights...");
    LoadLights(fs);

    current_level_puddles.clear();
    string_path puddles_file{};
    if (FS.exist(puddles_file, "$level$", "level.puddles"))
    {
        CInifile ini(puddles_file);

        const auto& sects = ini.sections_ordered();

        current_level_puddles.reserve(sects.size());

        for (const auto& _sect : sects | std::views::values)
        {
            const auto& sect = _sect->Name;

            auto& puddle = current_level_puddles.emplace_back();

            const Fvector position{_sect->line_exist("center") ? ini.r_fvector3(sect, "center") : ini.r_fvector3(sect, "position")};
            const float max_height{_sect->line_exist("max_depth") ? ini.r_float(sect, "max_depth") : ini.r_float(sect, "max_height")};

            Fvector2 size_xz{_sect->line_exist("radius") ? ini.r_fvector2(sect, "radius") : ini.r_fvector2(sect, "size_xz")};
            if (fis_zero(size_xz.y))
                size_xz.y = size_xz.x;

            if (_sect->line_exist("rotation"))
            {
                const Fvector rot = ini.r_fvector3(sect, "rotation");
                if (fis_zero(rot.y) && fis_zero(rot.z))
                {
                    if (!fis_zero(rot.x))
                        puddle.xform.rotateY(rot.x);
                }
                else
                {
                    puddle.xform.rotateX(-rot.x);
                    puddle.xform.rotateY(-rot.y);
                    puddle.xform.rotateZ(-rot.z);
                }
            }

            puddle.xform.mulB_43(Fmatrix{}.scale(size_xz.x, 1.0f, size_xz.y));

            puddle.xform.translate_over(position);

            puddle.height = max_height;
            puddle.radius = size_xz.magnitude();

            // Msg("~~Loaded puddle with center: [%f,%f,%f], size: [%f,%f]", position.x, position.y, position.z, size_xz.x, size_xz.y);
        }
    }

    // End
    pApp->LoadEnd();

    //u32 m_base, c_base, m_lmaps, c_lmaps;
    Device.m_pRender->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("~ LevelResources load completed!");
    Msg("~ LevelResources - base: %d, %d K", c_base, m_base / 1024);
    Msg("~ LevelResources - lmap: %d, %d K", c_lmaps, m_lmaps / 1024);

    // signal loaded
    b_loaded = TRUE;
}

void CRender::level_Unload()
{
    if (nullptr == g_pGameLevel)
        return;

    if (!b_loaded)
        return;
    
    u32 m_base, c_base, m_lmaps, c_lmaps;
    Device.m_pRender->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("~ LevelResources unload...");
    Msg("~ LevelResources - base: %d, %d K", c_base, m_base / 1024);
    Msg("~ LevelResources - lmap: %d, %d K", c_lmaps, m_lmaps / 1024);

    u32 I;

    // HOM
    HOM.Unload();

    //*** Details
    Details->Unload();

    //*** Sectors
    // 1.
    xr_delete(rmPortals);
    last_sector_id = IRender_Sector::INVALID_SECTOR_ID;
    Device.vCameraPositionSaved.set(0, 0, 0);

    cleanup_contexts();

    for (auto& id : contexts_pool)
    {
        id.unload();
    }

    sector_portals_structure.unload();

    //*** Lights
    Lights.Unload();

    const bool r4Surface = vk_startup::options.surface && vk_startup::options.liveReference;
    if (r4Surface)
        r4surface::reset();
    r4level::unload();
    if (level_backend::catalogUploads())
        level_collect_load::unload();
    if (vk_startup::options.liveReference)
    {
        cordon_rigid::onLevelUnload(); // [N6.1] drop history, mesh cache and any open view
        cordon_live::scene = {};
    }
    if (r4Surface || vk_startup::options.staticInputs || vk_startup::options.modelInputs)
    {
        level_catalog::instance().clear();
        vk_level_textures::unload(); // unloads model material before static material generation
    }
    r4_static_material_oracle::oracleUnload(); // N7 M1: drop the separate real catalog
    g_staticGateFailed = false;

    //*** Visuals
    for (I = 0; I < Visuals.size(); I++)
    {
        Visuals[I]->Release();
        xr_delete(Visuals[I]);
    }
    Visuals.clear();

    //*** SWI
    for (I = 0; I < SWIs.size(); I++)
        xr_free(SWIs[I].sw);
    SWIs.clear();

    //*** VB/IB
    for (I = 0; I < nVB.size(); I++)
        _RELEASE(nVB[I]);
    for (I = 0; I < xVB.size(); I++)
        _RELEASE(xVB[I]);
    nVB.clear();
    xVB.clear();
    for (I = 0; I < nIB.size(); I++)
        _RELEASE(nIB[I]);
    for (I = 0; I < xIB.size(); I++)
        _RELEASE(xIB[I]);
    nIB.clear();
    xIB.clear();
    nDC.clear();
    xDC.clear();

    //*** Components
    xr_delete(Details);
    xr_delete(Wallmarks);

    //*** Shaders
    Shaders.clear();

    // u32 m_base, c_base, m_lmaps, c_lmaps;
    Device.m_pRender->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("~ LevelResources unload completed!");
    Msg("~ LevelResources - base: %d, %d K", c_base, m_base / 1024);
    Msg("~ LevelResources - lmap: %d, %d K", c_lmaps, m_lmaps / 1024);

    b_loaded = FALSE;
}

void CRender::LoadBuffers(CStreamReader* base_fs, BOOL _alternative)
{
    R_ASSERT(base_fs, "Could not load geometry. File not found.");

    xr_vector<VertexDeclarator>& _DC = _alternative ? xDC : nDC;
    xr_vector<ID3DVertexBuffer*>& _VB = _alternative ? xVB : nVB;
    xr_vector<ID3DIndexBuffer*>& _IB = _alternative ? xIB : nIB;

    const bool inventory = r4level::enabled();

    // Vertex buffers
    {
        // Use DX9-style declarators
        CStreamReader* fs = base_fs->open_chunk(fsL_VB);
        R_ASSERT(fs, "Could not load geometry. File 'level.geom?' corrupted.");
        const u32 count = fs->r_u32();
        _DC.resize(count);
        _VB.resize(count);
        if (inventory)
            r4level::beginVertexBuffers(_alternative != FALSE, count);
        if (level_catalog::instance().active && level_backend::catalogUploads() &&
            !level_catalog::instance().beginVertexBuffers(_alternative != FALSE, count))
            FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());

        // decl
        const u32 buffer_size = (MAXD3DDECLLENGTH + 1) * sizeof(D3DVERTEXELEMENT9);
        auto* dcl = (D3DVERTEXELEMENT9*)_alloca(buffer_size);

        for (u32 i = 0; i < count; i++)
        {
            fs->r(dcl, buffer_size);
            fs->advance(-(int)buffer_size);

            const u32 dcl_len = FVF::GetDeclLength(dcl) + 1;
            _DC[i].resize(dcl_len);
            fs->r(_DC[i].begin(), dcl_len * sizeof(D3DVERTEXELEMENT9));

            // count, size
            const u32 vCount = fs->r_u32();
            const u32 vSize = FVF::ComputeVertexSize(dcl, 0);
            Msg("* [Loading VB] %d verts, %d Kb", vCount, (vCount * vSize) / 1024);

            //	TODO: DX10: Check fragmentation.
            //	Check if buffer is less then 2048 kb
            BYTE* pData = xr_alloc<BYTE>(vCount * vSize);
            fs->r(pData, vCount * vSize);
            if (level_catalog::instance().active && level_backend::catalogUploads())
            {
                uint64_t verifiedHash = 0;
                const u32 byteSize = vCount * vSize;
                if (!level_backend::levelBuffer(_alternative != FALSE, false, i, pData, byteSize, verifiedHash))
                    FATAL("level_backend::levelBuffer VB failed (alt=%u id=%u bytes=%u)", _alternative ? 1u : 0u, i, byteSize);
                auto& cat = level_catalog::instance();
                if (!cat.addVertexBuffer(_alternative != FALSE, i, levelInvLayout(dcl, vSize, vCount), pData, byteSize, true, verifiedHash))
                    FATAL("level_catalog: %s", cat.lastError.c_str());
            }
            if (inventory)
                r4level::vertexBuffer(_alternative != FALSE, i, levelInvLayout(dcl, vSize, vCount));
            if (!HW.noLegacy)
            {
                R_CHK(dx10BufferUtils::CreateVertexBuffer(&_VB[i], pData, vCount * vSize));
                DXUT_SetDebugName(_VB[i], "fsL_VB");
            }
            xr_free(pData);

            //			fs->advance			(vCount*vSize);
        }
        fs->close();
    }

    // Index buffers
    {
        CStreamReader* fs = base_fs->open_chunk(fsL_IB);
        const u32 count = fs->r_u32();
        _IB.resize(count);
        if (inventory)
            r4level::beginIndexBuffers(_alternative != FALSE, count);
        if (level_catalog::instance().active && level_backend::catalogUploads() &&
            !level_catalog::instance().beginIndexBuffers(_alternative != FALSE, count))
            FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
        for (u32 i = 0; i < count; i++)
        {
            const u32 iCount = fs->r_u32();
            if (inventory)
                r4level::indexBuffer(_alternative != FALSE, i, iCount);
            Msg("* [Loading IB] %d indices, %d Kb", iCount, (iCount * 2) / 1024);

            //	TODO: DX10: Check fragmentation.
            //	Check if buffer is less then 2048 kb
            BYTE* pData = xr_alloc<BYTE>(iCount * 2);
            fs->r(pData, iCount * 2);
            if (level_catalog::instance().active && level_backend::catalogUploads())
            {
                uint64_t verifiedHash = 0;
                const u32 byteSize = iCount * 2;
                if (!level_backend::levelBuffer(_alternative != FALSE, true, i, pData, byteSize, verifiedHash))
                    FATAL("level_backend::levelBuffer IB failed (alt=%u id=%u bytes=%u)", _alternative ? 1u : 0u, i, byteSize);
                auto& cat = level_catalog::instance();
                if (!cat.addIndexBuffer(_alternative != FALSE, i, iCount, pData, byteSize, true, verifiedHash))
                    FATAL("level_catalog: %s", cat.lastError.c_str());
            }
            if (!HW.noLegacy)
            {
                R_CHK(dx10BufferUtils::CreateIndexBuffer(&_IB[i], pData, iCount * 2));
                DXUT_SetDebugName(_IB[i], "fsL_IB");
            }
            xr_free(pData);

            //			fs().advance		(iCount*2);
        }
        fs->close();
    }
}

void CRender::LoadVisuals(IReader* fs)
{
    u32 index = 0;
    dxRender_Visual* V = nullptr;
    ogf_header H;

    IReader* chunk;

    while ((chunk = fs->open_chunk(index)) != nullptr)
    {
        chunk->r_chunk_safe(OGF_HEADER, &H, sizeof(H));

        V = Models->Instance_Create(H.type);
        V->Load(nullptr, chunk, 0);
        V->is_level_static = true;
        if (r4level::enabled())
            registerLevelVisual(V, index);
        if (level_backend::catalogUploads() && level_catalog::instance().active)
            level_collect_load::visual(V, index, H, chunk);

        Visuals.push_back(V);

        chunk->close();

        index++;
    }

    Msg("Loaded [%d] models from level.", Visuals.size());
}

void CRender::LoadLights(IReader* fs)
{
    // lights
    Lights.Load(fs);
    Lights.LoadHemi();
}

void CRender::LoadSectors(IReader* fs)
{
    // allocate memory for portals
    const u32 size = fs->find_chunk(fsL_PORTALS);
    R_ASSERT(0 == size % sizeof(CPortal::level_portal_data_t));

    // load sectors
    xr_vector<CSector::level_sector_data_t> sectors_data;

    float largest_sector_vol = 0.0f;

    // load sectors
    IReader* S = fs->open_chunk(fsL_SECTORS);
    for (u32 i = 0;; i++)
    {
        IReader* P = S->open_chunk(i);
        if (!P)
            break;

        {
            u32 size = P->find_chunk(fsP_Portals);
            R_ASSERT(0 == (size & 1));
            u32 portals_in_sector = size / sizeof(u16);

            auto& sector_data = sectors_data.emplace_back();
            sector_data.portals_id.reserve(portals_in_sector);
            while (portals_in_sector)
            {
                const u16 ID = P->r_u16();
                sector_data.portals_id.emplace_back(ID);
                --portals_in_sector;
            }

            size = P->find_chunk(fsP_Root);
            R_ASSERT(size == 4);
            sector_data.root_id = P->r_u32();

            // Search for default sector - assume "default" or "outdoor" sector is the largest one
            // XXX: hack: need to know real outdoor sector
            auto* V = smart_cast<dxRender_Visual*>(RImplementation.getVisual(sector_data.root_id));
            const float vol = V->getVisData().box.getvolume();
            if (vol > largest_sector_vol)
            {
                largest_sector_vol = vol;
                largest_sector_id = /*static_cast<IRender_Sector::sector_id_t>*/(i);
            }
        }

        P->close();
    }
    S->close();

    const u32 portals_count = size / sizeof(CPortal::level_portal_data_t);
    xr_vector<CPortal::level_portal_data_t> portals_data{portals_count};

    // load portals
    if (portals_count)
    {
        CDB::Collector CL;
        fs->find_chunk(fsL_PORTALS);
        for (u32 i = 0; i < portals_count; i++)
        {
            auto& P = portals_data[i];
            fs->r(&P, sizeof(P));

            {
                for (u32 j = 2; j < P.vertices.size(); j++)
                    CL.add_face_packed_D(P.vertices[0], P.vertices[j - 1], P.vertices[j], u32(i));
            }
        }

        if (CL.getTS() < 2)
        {
            constexpr Fvector v1{-20000.f, -20000.f, -20000.f};
            constexpr Fvector v2{-20001.f, -20001.f, -20001.f};
            constexpr Fvector v3{-20002.f, -20002.f, -20002.f};
            CL.add_face_packed_D(v1, v2, v3, 0);
        }

        {
            // build portal model
            rmPortals = xr_new<CDB::MODEL>();
            rmPortals->build(CL.getV(), CL.getVS(), CL.getT(), CL.getTS());
        }
    }
    else
    {
        rmPortals = nullptr;
    }

    Msg("Level sector data:");
    for (const auto& sector_data : sectors_data)
    {
        auto* V = smart_cast<dxRender_Visual*>(RImplementation.getVisual(sector_data.root_id));
        const float vol = V->getVisData().box.getvolume();

        Msg("root_id=[%d] volume=[%f]", sector_data.root_id, vol);
    }

    // debug
    //	for (int d=0; d<Sectors.size(); d++)
    //		Sectors[d]->DebugDump	();

    for (auto& dsgraph : contexts_pool)
    {
        dsgraph.reset();
        dsgraph.load(sectors_data, portals_data);
    }
    ZeroMemory(&contexts_used, sizeof contexts_used);

    sector_portals_structure.load(sectors_data, portals_data);

    last_sector_id = IRender_Sector::INVALID_SECTOR_ID;
}

void CRender::LoadSWIs(CStreamReader* base_fs)
{
    // allocate memory for portals
    if (base_fs->find_chunk(fsL_SWIS))
    {
        CStreamReader* fs = base_fs->open_chunk(fsL_SWIS);
        const u32 item_count = fs->r_u32();

        xr_vector<FSlideWindowItem>::iterator it = SWIs.begin();
        const xr_vector<FSlideWindowItem>::iterator it_e = SWIs.end();

        for (; it != it_e; ++it)
            xr_free((*it).sw);

        SWIs.clear();

        SWIs.resize(item_count);
        const bool catalogActive = level_backend::catalogUploads() && level_catalog::instance().active;
        if (catalogActive && !level_catalog::instance().beginGlobalSWIs(item_count))
            FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
        for (u32 c = 0; c < item_count; c++)
        {
            FSlideWindowItem& swi = SWIs[c];
            swi.reserved[0] = fs->r_u32();
            swi.reserved[1] = fs->r_u32();
            swi.reserved[2] = fs->r_u32();
            swi.reserved[3] = fs->r_u32();
            swi.count = fs->r_u32();
            VERIFY(NULL == swi.sw);
            swi.sw = xr_alloc<FSlideWindow>(swi.count);
            fs->r(swi.sw, sizeof(FSlideWindow) * swi.count);
            if (catalogActive)
            {
                std::vector<level_catalog::SlideWindow> wins(swi.count);
                for (u32 w = 0; w < swi.count; ++w)
                    wins[w] = {swi.sw[w].offset, swi.sw[w].num_tris, swi.sw[w].num_verts};
                if (!level_catalog::instance().addGlobalSWI(c, wins.data(), swi.count))
                    FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
            }
        }
        fs->close();
    }
}

void CRender::Load3DFluid()
{
    levelFogVolumes = 0;
    {
        string_path name;
        if (FS.exist(name, fsgame::level, fsgame::level_files::level_fog_vol))
        {
            IReader* file = FS.r_open(name);
            if (file->r_u16() == 3)
                levelFogVolumes = file->r_u32();
            FS.r_close(file);
        }
        Msg("R5 level fog_volumes=%u", levelFogVolumes);
    }

    if (HW.noLegacy) // fluid volumes are D3D11 simulations; not collected
        return;

    if (!ps_r2_ls_flags.test(R3FLAG_VOLUMETRIC_SMOKE))
        return;

#ifdef DX10_FLUID_ENABLE

    string_path fn_game;
    if (FS.exist(fn_game, fsgame::level, fsgame::level_files::level_fog_vol))
    {
        IReader* F = FS.r_open(fn_game);
        const u16 version = F->r_u16();

        if (version == 3)
        {
            xrXRC xrc;

            const u32 cnt = F->r_u32();
            for (u32 i = 0; i < cnt; ++i)
            {
                dx103DFluidVolume* pVolume = xr_new<dx103DFluidVolume>();
                pVolume->Load("", F, 0);

                const auto& v = pVolume->getVisData().sphere.P;

                Msg("~ Loading fog volume with profile [%s]. Position x=[%f] y=[%f] z=[%f]", pVolume->getProfileName().c_str(), v.x, v.y, v.z);

                //	Attach to sector's static geometry
                const auto sector_id = RImplementation.detect_sector(xrc, pVolume->getVisData().sphere.P);
                auto* pSector = smart_cast<CSector*>(RImplementation.get_sector(sector_id));
                if (!pSector)
                {
                    Msg("Cannot find sector for fog volume. Position x=[%f] y=[%f] z=[%f]!", v.x, v.y, v.z);

                    xr_delete(pVolume);

                    continue;
                }

                //	3DFluid volume must be in render sector
                R_ASSERT(pSector);

                dxRender_Visual* pRoot = pSector->root();
                //	Sector must have root
                R_ASSERT(pRoot);
                R_ASSERT(pRoot->getType() == MT_HIERRARHY);

                smart_cast<FHierrarhyVisual*>(pRoot)->children.push_back(pVolume);
            }
        }

        FS.r_close(F);
    }

#endif
}

#include "stdafx.h"
#include "../../Include/r5_diag_gate.h"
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
#include "../../Include/level_fog_inventory.h"
#include "../../Include/r5_audit.h"
#include "../xrRenderDX10/r5_device.h"
#include "../xrRenderDX10/r5_level_upload.h"
#include "../xrRenderDX10/r5_level_life_log.h"
#include "level_live_bridge.h"
#include "../xrRenderDX10/native_read_ahead.h"
#include "level_texture_loader.h"
#include "../../Include/memory_priority.h"
#include "../../Include/shader_stage.h"
#include "level_gloss_loader.h"
#include "level_ui_images.h"

#include <limits>
#include <Utilities/FlexibleVertexFormat.h>

#include "../xrRenderDX10/3DFluid/dx103DFluidVolume.h"

extern ENGINE_API bool g_r5_native;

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
bool g_m2cProbing = false; // -m2c_catalog: no diagnostics or live bridge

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

bool hasLevelCatalogSwitch()
{
    static bool cached = false;
    static bool value = false;
    if (!cached)
    {
        cached = true;
        int argc = 0;
        if (auto argv = r5_diag_gate::argv(&argc))
        {
            for (int i = 1; i < argc; ++i)
            {
                if (std::wcscmp(argv[i], L"-level_catalog") == 0)
                {
                    value = true;
                    break;
                }
            }
            LocalFree(argv);
        }
    }
    return value;
}

void readSlideWindows(IReader* reader, u32 visualIndex, const char* tag, std::vector<level_catalog::SlideWindow>& out)
{
    if (!reader)
        FATAL("level_catalog: failed to open %s SWI chunk for visual %u", tag, visualIndex);
    if (reader->length() < 20)
        FATAL("level_catalog: truncated %s SWI header for visual %u", tag, visualIndex);
    reader->advance(16);
    const u32 swCount = reader->r_u32();
    const u64 expectedBytes = static_cast<u64>(swCount) * sizeof(FSlideWindow);
    if (expectedBytes > (std::numeric_limits<u32>::max)() || expectedBytes != static_cast<u64>(reader->elapsed()))
        FATAL("level_catalog: invalid %s SWI count %u for visual %u", tag, swCount, visualIndex);
    out.resize(swCount);
    for (u32 i = 0; i < swCount; ++i)
    {
        FSlideWindow sw{};
        reader->r(&sw, sizeof(FSlideWindow));
        out[i] = {sw.offset, sw.num_tris, sw.num_verts};
    }
}

void registerCatalogVisual(dxRender_Visual* V, u32 index, const ogf_header& H, IReader* chunk)
{
    auto& cat = level_catalog::instance();
    if (V->Type != H.type || V->getLevelShaderId() != H.shader_id)
        FATAL("level_catalog: header mismatch at visual %u (type %u vs %u, shader %u vs %u)",
              index, unsigned(V->Type), unsigned(H.type), unsigned(V->getLevelShaderId()), unsigned(H.shader_id));

    level_catalog::VisualEntry entry{};
    entry.levelIndex = index;
    entry.type = H.type;
    entry.shaderId = H.shader_id;

    std::vector<level_catalog::SlideWindow> normalWins;
    std::vector<level_catalog::SlideWindow> altWins;

    chunk->seek(0);
    const u32 gSize = chunk->find_chunk(OGF_GCONTAINER);
    if (gSize != 0)
    {
        if (gSize != 24)
            FATAL("level_catalog: invalid OGF_GCONTAINER size %u at visual %u", gSize, index);
        entry.normal.ref.valid = true;
        entry.normal.ref.vbId = chunk->r_u32();
        entry.normal.ref.vBase = chunk->r_u32();
        entry.normal.ref.vCount = chunk->r_u32();
        entry.normal.ref.ibId = chunk->r_u32();
        entry.normal.ref.iBase = chunk->r_u32();
        entry.normal.ref.iCount = chunk->r_u32();

        chunk->seek(0);
        const bool hasInlineSWI = chunk->find_chunk(OGF_SWIDATA) != 0;
        chunk->seek(0);
        const u32 globalSWISize = chunk->find_chunk(OGF_SWICONTAINER);
        if (hasInlineSWI && globalSWISize != 0)
            FATAL("level_catalog: visual %u has both OGF_SWIDATA and OGF_SWICONTAINER", index);

        if (hasInlineSWI)
        {
            chunk->seek(0);
            IReader* lods = chunk->open_chunk(OGF_SWIDATA);
            readSlideWindows(lods, index, "normal", normalWins);
            lods->close();
            entry.normal.ref.lodCount = static_cast<u32>(normalWins.size());
        }
        else if (globalSWISize != 0)
        {
            if (globalSWISize != 4)
                FATAL("level_catalog: invalid OGF_SWICONTAINER size %u at visual %u", globalSWISize, index);
            const u32 swiId = chunk->r_u32();
            if (swiId >= cat.globalSWIs.size())
                FATAL("level_catalog: OGF_SWICONTAINER id %u out of bounds (%zu) at visual %u", swiId, cat.globalSWIs.size(), index);
            normalWins = cat.globalSWIs[swiId];
            entry.normal.ref.lodCount = static_cast<u32>(normalWins.size());
        }

        chunk->seek(0);
        if (chunk->find_chunk(OGF_FASTPATH) != 0)
        {
            chunk->seek(0);
            IReader* fast = chunk->open_chunk(OGF_FASTPATH);
            if (!fast)
                FATAL("level_catalog: failed to open OGF_FASTPATH at visual %u", index);
            const u32 fastGSize = fast->find_chunk(OGF_GCONTAINER);
            if (fastGSize != 24)
                FATAL("level_catalog: invalid OGF_FASTPATH OGF_GCONTAINER size %u at visual %u", fastGSize, index);
            entry.alternate.ref.valid = true;
            entry.alternate.ref.vbId = fast->r_u32();
            entry.alternate.ref.vBase = fast->r_u32();
            entry.alternate.ref.vCount = fast->r_u32();
            entry.alternate.ref.ibId = fast->r_u32();
            entry.alternate.ref.iBase = fast->r_u32();
            entry.alternate.ref.iCount = fast->r_u32();

            fast->seek(0);
            if (fast->find_chunk(OGF_SWIDATA) != 0)
            {
                fast->seek(0);
                IReader* def = fast->open_chunk(OGF_SWIDATA);
                readSlideWindows(def, index, "alternate", altWins);
                def->close();
                entry.alternate.ref.lodCount = static_cast<u32>(altWins.size());
            }
            fast->close();
        }
    }
    else
    {
        chunk->seek(0);
        if (chunk->find_chunk(OGF_FASTPATH) != 0)
            FATAL("level_catalog: visual %u has OGF_FASTPATH without OGF_GCONTAINER", index);
    }

    if (const auto* f = smart_cast<const Fvisual*>(V))
    {
        auto checkRef = [&](const char* tag, const level_geometry::GeometryRef& a, const level_geometry::GeometryRef& b) {
            if (a.valid != b.valid || (a.valid && (a.vbId != b.vbId || a.vBase != b.vBase || a.vCount != b.vCount ||
                a.ibId != b.ibId || a.iBase != b.iBase || a.iCount != b.iCount || a.lodCount != b.lodCount)))
            {
                FATAL("level_catalog: Fvisual %s mismatch at visual %u", tag, index);
            }
        };
        checkRef("normal", entry.normal.ref, f->lv_normal);
        checkRef("alternate", entry.alternate.ref, f->lv_fast);
    }

    if (!cat.addVisual(entry, normalWins.data(), static_cast<u32>(normalWins.size()), altWins.data(), static_cast<u32>(altWins.size())))
        FATAL("level_catalog: %s", cat.lastError.c_str());
}
} // namespace

void CRender::level_Load(IReader* fs)
{
    R_ASSERT(0 != g_pGameLevel);
    R_ASSERT(!b_loaded);

    const bool catalogActive = g_r5_native || hasLevelCatalogSwitch();
    if (catalogActive)
    {
        auto& cat = level_catalog::instance();
        if (!cat.begin(g_r5_native))
            FATAL("level_catalog: %s", cat.lastError.c_str());
        if (g_r5_native && !r5::levelBegin())
            FATAL("r5::levelBegin failed");
        Msg("LEVELCAT begin native=%u", g_r5_native ? 1u : 0u);
        level_live_bridge::onLevelLoad();
    }

    u32 m_base, c_base, m_lmaps, c_lmaps;
    Device.m_pRender->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("~ LevelResources load...");
    Msg("~ LevelResources - base: %d, %d K", c_base, m_base / 1024);
    Msg("~ LevelResources - lmap: %d, %d K", c_lmaps, m_lmaps / 1024);

    // Begin
    pApp->LoadBegin();
    Device.m_pRender->DeferredLoad(TRUE);

    IReader* chunk;

    // Shaders
    g_pGamePersistent->LoadTitle("st_loading_shaders");
    {
        chunk = fs->open_chunk(fsL_SHADERS);
        R_ASSERT(chunk, "Level doesn't builded correctly.");
        const u32 count = chunk->r_u32();
        Shaders.resize(count);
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
        {
            auto& cat = level_catalog::instance();
            if (!cat.finalize())
                FATAL("level_catalog: %s", cat.lastError.c_str());
            if (cat.nativeMode && !r5::levelEnd())
                FATAL("r5::levelEnd failed");
            char matHex[17], geoHex[17];
            level_catalog::Fnv1a64::formatHex(cat.materialsHash, matHex, sizeof(matHex));
            level_catalog::Fnv1a64::formatHex(cat.geometryHash, geoHex, sizeof(geoHex));
            Msg("LEVELCAT ready shaders=%u visuals=%u normal=%u alternate=%u windows=%u materials=%s geometry=%s",
                static_cast<u32>(cat.shaders.size()),
                static_cast<u32>(cat.visuals.size()),
                cat.normalCount,
                cat.alternateCount,
                cat.windowRefCount,
                matHex,
                geoHex);
        }

        if (HW.nativeOnly)
        {
            {
                // The model images decode some of these files again later in play.
                const memory_priority::NormalScope keep;
                level_texture_loader::load(Shaders);
            }
            native_read_ahead::loaded(level_texture::instance().names);
        }
        else
            level_texture_loader::load(Shaders);
        r5::logLevelLife("load");
        if (HW.nativeOnly)
        {
            CTimer timer;
            timer.Start();
            unsigned created = 0;
            const HRESULT hr = r5::prepareLevelPipelines(HW.m_ChainDesc.BufferDesc.Format, created);
            if (hr != S_FALSE)
                Msg("%s R5PIPELINES prepared=%u ms=%.0f hr=0x%08x", FAILED(hr) ? "!" : "*", created,
                    timer.GetElapsed_sec() * 1000.f, static_cast<unsigned>(hr));
            prepareShaders("load");
        }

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

void CRender::release_live_caches() { level_live_bridge::onLevelUnload(); }
void CRender::release_dynamic_caches() { level_live_bridge::releaseDynamicCaches(); }

void CRender::level_Unload()
{
    if (nullptr == g_pGameLevel)
        return;

    if (!b_loaded)
        return;
    if (HW.nativeOnly)
        native_read_ahead::levelUnload();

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

    r4level::unload();
    level_live_bridge::onLevelUnload();

    {
        auto& cat = level_catalog::instance();
        if (cat.active)
        {
            if (cat.nativeMode && !r5::levelUnload())
                FATAL("r5::levelUnload failed");
            r5::logLevelLife("unload");
            cat.clear();
            Msg("LEVELCAT unload");
        }
    }

    level_texture_loader::unload();
    level_gloss_loader::unload();

    // N6 M4 level_ui: drop the shared sample-image cache (G) with the level.
    level_ui_images::clear();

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

    const bool inventory = r4level::enabled() && !g_m2cProbing;
    const bool catalogActive = level_catalog::instance().active;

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
        if (catalogActive && !level_catalog::instance().beginVertexBuffers(_alternative != FALSE, count))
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
            if (catalogActive)
            {
                const u64 byteSize64 = static_cast<u64>(vCount) * static_cast<u64>(vSize);
                if (byteSize64 > (std::numeric_limits<u32>::max)())
                    FATAL("level_catalog: VB %u byte size overflow (%u * %u)", i, vCount, vSize);
            }
            Msg("* [Loading VB] %d verts, %d Kb", vCount, (vCount * vSize) / 1024);

            //	TODO: DX10: Check fragmentation.
            //	Check if buffer is less then 2048 kb
            BYTE* pData = xr_alloc<BYTE>(vCount * vSize);
            fs->r(pData, vCount * vSize);
            if (inventory)
                r4level::vertexBuffer(_alternative != FALSE, i, levelInvLayout(dcl, vSize, vCount));
            if (catalogActive)
            {
                auto& cat = level_catalog::instance();
                const u32 byteSize = vCount * vSize;
                uint64_t verifiedHash = 0;
                if (cat.nativeMode && !r5::levelBuffer(_alternative != FALSE, false, i, pData, byteSize, verifiedHash))
                    FATAL("r5::levelBuffer VB failed (alt=%u id=%u bytes=%u)", _alternative ? 1u : 0u, i, byteSize);
                level_catalog::VertexBufferMeta vbMeta;
                if (!cat.addVertexBuffer(_alternative != FALSE, i, levelInvLayout(dcl, vSize, vCount), pData, byteSize, cat.nativeMode, verifiedHash, &vbMeta))
                    FATAL("level_catalog: %s", cat.lastError.c_str());
                char layoutHex[17], srcHex[17], verHex[17];
                level_catalog::Fnv1a64::formatHex(vbMeta.layoutHash, layoutHex, sizeof(layoutHex));
                level_catalog::Fnv1a64::formatHex(vbMeta.srcHash, srcHex, sizeof(srcHex));
                if (cat.nativeMode)
                    level_catalog::Fnv1a64::formatHex(vbMeta.verifiedHash, verHex, sizeof(verHex));
                else
                    std::strcpy(verHex, "-");
                Msg("LEVELCAT buffer %c v %u %u %u %s %s %s", _alternative ? 'x' : 'n', i, vCount, vSize, layoutHex, srcHex, verHex);
            }
            if (HW.noLegacy)
            {
                // _VB[i] stays null. The negative forces one D3D11 buffer,
                // which the buffer guard must stop.
                if (i == 0 && !_alternative && r5_diag_gate::has("-m2c_neg_vb"))
                {
                    r5_audit::count(r5_audit::Id::LevelVb);
                    const HRESULT hr = dx10BufferUtils::CreateVertexBuffer(&_VB[i], pData, vCount * vSize);
                    Msg("M2C negative vb hr=0x%08x buffer=%d", static_cast<unsigned>(hr), int(_VB[i] != nullptr));
                }
            }
            else
            {
                r5_audit::count(r5_audit::Id::LevelVb);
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
        if (catalogActive && !level_catalog::instance().beginIndexBuffers(_alternative != FALSE, count))
            FATAL("level_catalog: %s", level_catalog::instance().lastError.c_str());
        for (u32 i = 0; i < count; i++)
        {
            const u32 iCount = fs->r_u32();
            if (catalogActive)
            {
                const u64 byteSize64 = static_cast<u64>(iCount) * 2ULL;
                if (byteSize64 > (std::numeric_limits<u32>::max)())
                    FATAL("level_catalog: IB %u byte size overflow (%u)", i, iCount);
            }
            if (inventory)
                r4level::indexBuffer(_alternative != FALSE, i, iCount);
            Msg("* [Loading IB] %d indices, %d Kb", iCount, (iCount * 2) / 1024);

            //	TODO: DX10: Check fragmentation.
            //	Check if buffer is less then 2048 kb
            BYTE* pData = xr_alloc<BYTE>(iCount * 2);
            fs->r(pData, iCount * 2);
            if (catalogActive)
            {
                auto& cat = level_catalog::instance();
                const u32 byteSize = iCount * 2;
                uint64_t verifiedHash = 0;
                if (cat.nativeMode && !r5::levelBuffer(_alternative != FALSE, true, i, pData, byteSize, verifiedHash))
                    FATAL("r5::levelBuffer IB failed (alt=%u id=%u bytes=%u)", _alternative ? 1u : 0u, i, byteSize);
                level_catalog::IndexBufferMeta ibMeta;
                if (!cat.addIndexBuffer(_alternative != FALSE, i, iCount, pData, byteSize, cat.nativeMode, verifiedHash, &ibMeta))
                    FATAL("level_catalog: %s", cat.lastError.c_str());
                char srcHex[17], verHex[17];
                level_catalog::Fnv1a64::formatHex(ibMeta.srcHash, srcHex, sizeof(srcHex));
                if (cat.nativeMode)
                    level_catalog::Fnv1a64::formatHex(ibMeta.verifiedHash, verHex, sizeof(verHex));
                else
                    std::strcpy(verHex, "-");
                Msg("LEVELCAT buffer %c i %u %u 2 - %s %s", _alternative ? 'x' : 'n', i, iCount, srcHex, verHex);
            }
            if (!HW.noLegacy) // _IB[i] stays null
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
        if (r4level::enabled() && !g_m2cProbing)
            registerLevelVisual(V, index);
        if (level_catalog::instance().active)
            registerCatalogVisual(V, index, H, chunk);
        if (level_live_bridge::enabled() && !g_m2cProbing)
        {
            level_geometry::GeometryRef liveNormal{};
            level_geometry::GeometryRef liveAlternate{};
            if (const auto* liveMesh = smart_cast<const Fvisual*>(V))
            {
                liveNormal = liveMesh->lv_normal;
                liveAlternate = liveMesh->lv_fast;
            }
            level_live_bridge::noteVisual(V, index, V->Type, V->getLevelShaderId(), liveNormal, liveAlternate);
        }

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
        const bool catalogActive = level_catalog::instance().active;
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
            if (catalogActive && static_cast<u64>(swi.count) * sizeof(FSlideWindow) > (std::numeric_limits<u32>::max)())
                FATAL("level_catalog: global SWI %u count overflow (%u)", c, swi.count);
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
    if (!ps_r2_ls_flags.test(R3FLAG_VOLUMETRIC_SMOKE))
        return;

#ifdef DX10_FLUID_ENABLE

    string_path fn_game;
    if (FS.exist(fn_game, fsgame::level, fsgame::level_files::level_fog_vol))
    {
        IReader* F = FS.r_open(fn_game);
        if (HW.noLegacy && (!F || F->elapsed() < static_cast<int>(sizeof(u16))))
        {
            Msg("! R5OMIT %u fog_volume reason=truncated_header file=[%s]", Device.dwFrame, fn_game);
            if (F)
                FS.r_close(F);
            return;
        }
        const u16 version = F->r_u16();

        if (version == 3 && HW.noLegacy)
        {
            // M4 A1: no volume is constructed without a D3D11 device. Name what
            // R4 would load, per load, so the omission can be compared.
            std::vector<level_fog_inventory::Volume> volumes;
            if (!level_fog_inventory::parse(F->pointer(), F->elapsed(), volumes))
                Msg("! R5OMIT %u fog_volume reason=file_ends_early file=[%s]", Device.dwFrame, fn_game);
            for (const auto& volume : volumes)
            {
                Fmatrix transform;
                static_assert(sizeof(transform) == sizeof(volume.transform));
                CopyMemory(&transform, volume.transform, sizeof(transform));
                // The position R4 logs: centre of the transformed unit box.
                Fbox box;
                box.min.set(-0.5f, -0.5f, -0.5f);
                box.max.set(0.5f, 0.5f, 0.5f);
                box.xform(transform);
                Fvector v;
                box.getcenter(v);
                Msg("R5OMIT %u fog_volume profile=[%s] position=[%f %f %f]", Device.dwFrame, volume.profile.c_str(), v.x, v.y, v.z);
            }
            Msg("R5OMIT %u limit name=fog_volumes_not_drawn count=%u", Device.dwFrame, static_cast<u32>(volumes.size()));
        }
        else if (version == 3)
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

#include "../xrRender/m2c_catalog.h"

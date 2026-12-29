#pragma once
#include "../../Include/r5_diag_gate.h"
// N8 M2 2C: opt-in (-m2c_catalog -m2c_level <folder>) level asset metadata probe
// for R4, hybrid and no-legacy. Loads the level's shader list, geometry, visuals
// and textures, plus the material catalog per level shader id and the movie and
// sequence textures. Unloads them, does it again and compares.
// -m2c_dump_id <id> logs the full catalog lines of one level shader.
// Claude Sonnet 5.6 (Claude Code). Included only by r4_loader.cpp.

#include "ModelPool.h"
#include "m2b_digest.h"
#include "../../Include/texture_meta.h"

#include <map>
#include <set>
#include <string>

namespace m2c
{
struct Result
{
    std::uint64_t textures{shader_stage::kHashSeed}, formats{shader_stage::kHashSeed}, geoms{shader_stage::kHashSeed};
    std::uint64_t buffers{shader_stage::kHashSeed};
    std::uint64_t materials{}, geometry{};
    u32 textureCount{}, movies{}, rounded{}, visuals{}, legacyBuffers{};
    std::map<std::string, std::string> lines; // texture or asset -> strict record
    std::uint64_t catalog{shader_stage::kHashSeed}, assets{shader_stage::kHashSeed};
    std::map<u32, std::string> materialLines; // level shader id -> catalog record
    bool noFrameChoice{}; // -m2c_neg_frame found no usable movie
    u32 errors{}; // failed checks within one pass; any fails the probe
    u32 ownBuffers{}, meshCount{}, geomCount{}, captures{};
    std::uint64_t ownBytes{shader_stage::kHashSeed};
};

struct Negatives // applied to the reload only
{
    bool width{}, round{}, constant{}, frame{};
};

// -m2c_neg_frame: a movie whose two chosen frames both decode and differ.
struct FrameChoice
{
    std::string movie;
    u32 first{}, later{};
};

inline bool flag(const char* token) { return r5_diag_gate::has(token); }

inline void describeTexture(CTexture& texture, const char* name, bool sequence, texture_meta::Info& info)
{
    info = {};
    if (sequence)
    {
    }
    else if (HW.noLegacy)
        texture_meta::read(name, info);
    else if (ID3DBaseTexture* surface = texture.surface_get())
    {
        D3D_RESOURCE_DIMENSION dimension;
        surface->GetType(&dimension);
        if (dimension == D3D_RESOURCE_DIMENSION_TEXTURE2D)
        {
            D3D_TEXTURE2D_DESC desc;
            static_cast<ID3DTexture2D*>(surface)->GetDesc(&desc);
            info.mips = desc.MipLevels;
            info.array = desc.ArraySize;
            info.format = static_cast<u32>(desc.Format);
            info.cube = (desc.MiscFlags & D3D_RESOURCE_MISC_TEXTURECUBE) != 0;
        }
    }
    // Width and height are what consumers read.
    info.width = texture.get_Width();
    info.height = texture.get_Height();
}

inline void digestTextures(const xr_vector<ref_shader>& shaders, Result& out, const Negatives& negative)
{
    std::map<std::string, CTexture*> textures;
    for (const auto& shader : shaders)
    {
        if (!shader._get())
            continue;
        for (const auto& element : shader->E)
        {
            if (!element._get())
                continue;
            for (const auto& pass : element->passes)
            {
                if (!pass->T._get())
                    continue;
                for (const auto& [stage, texture] : *pass->T)
                {
                    const char* name = texture._get() ? texture->cName.c_str() : nullptr;
                    if (name && xr_strcmp(name, "$null") && !strstr(name, "$user$"))
                        textures.emplace(name, texture._get());
                }
            }
        }
    }

    for (const auto& [name, texture] : textures)
    {
        string_path fn;
        if (FS.exist(fn, fsgame::game_textures, name.c_str(), ".avi"))
        {
            ++out.movies;
            Msg("MCAT texture name=%s status=movie_deferred", name.c_str());
            continue;
        }
        // Sequences and movies have no DDS of their own: compare the size only.
        const bool sequence = FS.exist(fn, fsgame::game_textures, name.c_str(), ".seq") || FS.exist(fn, fsgame::game_textures, name.c_str(), ".ogm");

        const bool wasLoaded = texture->flags.bLoaded;
        texture->Load();
        if (r5_audit::stopped())
            return;

        texture_meta::Info info;
        describeTexture(*texture, name.c_str(), sequence, info);
        if (negative.width && out.textureCount == 0)
        {
            Msg("M2C negative width name=%s", name.c_str());
            ++info.width;
        }

        // How many textures depend on the block round-up at all.
        if (!sequence)
        {
            texture_meta::Info rounded, raw;
            texture_meta::read(name.c_str(), rounded);
            texture_meta::setRoundingDisabled(true);
            texture_meta::read(name.c_str(), raw);
            texture_meta::setRoundingDisabled(false);
            out.rounded += rounded.width != raw.width || rounded.height != raw.height;
            // The negative: this pass reads headers without the round-up.
            if (HW.noLegacy && negative.round)
            {
                info.width = raw.width;
                info.height = raw.height;
            }
        }

        char line[1024];
        texture_meta::formatRecord(line, sizeof(line), name.c_str(), info);
        out.textures = shader_stage::hashLine(out.textures, line);
        out.lines.emplace(name, line);
        Msg("MCAT %s format=%u", line, info.format);
        xr_sprintf(line, "%s %u", name.c_str(), info.format);
        out.formats = shader_stage::hashLine(out.formats, line);
        ++out.textureCount;

        if (!wasLoaded)
        {
            texture->Unload();
            if (HW.noLegacy && (texture->get_Width() || texture->get_Height()))
            {
                Msg("! M2C error: size survives unload name=%s", name.c_str());
                ++out.errors;
            }
        }
    }
}
// Passes, shader names, stage presence, constants, texture stages with their
// metadata, state words and geometry references, per level shader id.
inline void digestMaterials(const xr_vector<ref_shader>& shaders, const xr_vector<dxRender_Visual*>& visuals, const level_catalog::Catalog& cat,
    Result& out, const Negatives& negative)
{
    u32 dumpId = u32(-1);
    if (const std::string text = r5_diag_gate::value("-m2c_dump_id"); !text.empty())
        dumpId = static_cast<u32>(atoi(text.c_str()));

    std::map<u32, std::pair<std::uint64_t, u32>> geometry; // shader id -> hash, visuals
    R_ASSERT(cat.visuals.size() == visuals.size());
    for (std::size_t i = 0; i < visuals.size(); ++i)
    {
        const auto& entry = cat.visuals[i];
        const auto* mesh = dynamic_cast<const IRender_Mesh*>(visuals[i]);
        const auto& n = entry.normal.ref;
        const auto& x = entry.alternate.ref;
        char line[512];
        xr_sprintf(line, "geom visual=%u type=%u n=%u %u %u %u %u %u %u x=%u %u %u %u %u %u %u mesh=%u %u %u %u %u", u32(i), entry.type, u32(n.valid), u32(n.vbId),
            u32(n.vBase), u32(n.vCount), u32(n.ibId), u32(n.iBase), u32(n.iCount), u32(x.valid), u32(x.vbId), u32(x.vBase), u32(x.vCount), u32(x.ibId), u32(x.iBase),
            u32(x.iCount), mesh && mesh->rm_geom._get() ? mesh->rm_geom->vb_stride : 0, mesh ? mesh->vBase : 0, mesh ? mesh->vCount : 0, mesh ? mesh->iBase : 0,
            mesh ? mesh->iCount : 0);
        auto& slot = geometry.try_emplace(entry.shaderId, shader_stage::kHashSeed, 0u).first->second;
        slot.first = shader_stage::hashLine(slot.first, line);
        ++slot.second;
    }

    bool altered = false;
    for (u32 id = 0; id < shaders.size(); ++id)
    {
        Shader* shader = shaders[id]._get();
        if (!shader)
            continue;
        const char* name = cat.shaders[id].c_str();
        m2b::Digest digest;
        digest.log = id == dumpId;
        u32 passes = 0, constants = 0, states = 0;
        digest.line("material id=%u name=%s", id, name);
        for (u32 e = 0; e < std::size(shader->E); ++e)
        {
            ShaderElement* element = shader->E[e]._get();
            if (!element)
                continue;
            const auto& flags = element->flags;
            digest.line("element %u priority=%u strict=%u emissive=%u distort=%u wmark=%u scope=%u tree=%u", e, u32(flags.iPriority), u32(flags.bStrictB2F),
                u32(flags.bEmissive), u32(flags.bDistort), u32(flags.bWmark), u32(flags.iScopeLense), u32(flags.bTreeBranch));
            for (u32 p = 0; p < element->passes.size(); ++p)
            {
                SPass* pass = element->passes[p]._get();
                ++passes;
                R_constant* changed = nullptr;
                if (pass->constants._get())
                {
                    constants += u32(pass->constants->table.size());
                    if (negative.constant && !altered && !pass->constants->table.empty())
                    {
                        changed = pass->constants->table.front()._get();
                        changed->destination ^= 0x40000000u;
                        altered = true;
                        Msg("M2C negative constant id=%u name=%s constant=%s", id, name, changed->name.c_str());
                    }
                }
                m2b::digestPass(digest, name, e, p, pass);
                if (changed) // constant tables are shared: restore at once
                    changed->destination ^= 0x40000000u;
                if (pass->state._get())
                    pass->state->state_code.for_each([&states](u32, u32, u32, u32) { ++states; });
                if (!pass->T._get())
                    continue;
                for (const auto& [stage, texture] : *pass->T)
                {
                    if (!texture._get())
                        continue;
                    const auto it = out.lines.find(texture->cName.c_str());
                    if (it != out.lines.end())
                        digest.line("texmeta stage=%u %s", stage, it->second.c_str());
                }
            }
        }

        const auto found = geometry.find(id);
        const std::uint64_t geomHash = found == geometry.end() ? shader_stage::kHashSeed : found->second.first;
        const u32 users = found == geometry.end() ? 0 : found->second.second;
        char line[1024];
        xr_sprintf(line, "material id=%u name=%s passes=%u consts=%u states=%u visuals=%u hash=%016llx geom=%016llx", id, name, passes, constants, states, users,
            digest.hash, geomHash);
        Msg("MCAT %s", line);
        out.catalog = shader_stage::hashLine(out.catalog, line);
        out.materialLines.emplace(id, line);
    }
}

// Every sequence and movie asset (bounded), plus one synthetic block-compressed
// header whose size is not a multiple of 4.
inline std::uint64_t frameHash(const texture_meta::MovieFrame& frame)
{
    return shader_stage::hashLine(shader_stage::kHashSeed, std::string_view(reinterpret_cast<const char*>(frame.vuya.data()), frame.vuya.size()));
}

// Searches every movie, so the frame negative cannot compare a clip that never
// decodes or does not change. Empty movie name: none qualifies.
inline FrameChoice chooseFrames(const xr_vector<std::string>& movies)
{
    constexpr std::pair<u32, u32> kTimes[]{{500, 1000}, {500, 2000}, {500, 4000}, {40, 200}};
    string_path fn;
    for (const auto& movie : movies)
    {
        if (!FS.exist(fn, fsgame::game_textures, movie.c_str(), ".ogm"))
            continue;
        for (const auto& [first, later] : kTimes)
        {
            texture_meta::MovieFrame a, b;
            const bool decodedA = texture_meta::decodeMovieFrame(fn, first, a);
            const bool decodedB = decodedA && texture_meta::decodeMovieFrame(fn, later, b);
            if (decodedB && a.vuya != b.vuya)
                return {movie, first, later};
            Msg("M2C frame candidate rejected name=%s ms=%u,%u decoded=%u,%u", movie.c_str(), first, later, u32(decodedA), u32(decodedB));
        }
    }
    return {};
}

// R4 and hybrid: what the legacy apply_theora path uploaded, read back and
// compared with the device-free decode over the decoded rows.
inline bool matchesLegacyUpload(CTexture& texture, u32 timeMs, const texture_meta::MovieFrame& cpu)
{
    texture.video_Play(FALSE, 0);
    texture.video_Sync(timeMs);
    texture.bind(RCache, 0); // apply_theora
    RCache.Invalidate(); // drop the cached view before the texture is unloaded

    auto* source = static_cast<ID3DTexture2D*>(texture.surface_get());
    if (!source)
        return false;
    D3D_TEXTURE2D_DESC desc;
    source->GetDesc(&desc);
    if (desc.Width != cpu.width || desc.Height != cpu.height)
        return false;
    desc.Usage = D3D_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ID3DTexture2D* staging{};
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &staging)))
        return false;

    auto* context = HW.get_context(RCache.context_id);
    context->CopyResource(staging, source);
    D3D_MAPPED_TEXTURE2D mapped{};
    bool equal = SUCCEEDED(context->Map(staging, 0, D3D_MAP_READ, 0, &mapped));
    if (equal)
    {
        const std::size_t rowBytes = std::size_t(cpu.width) * 4;
        for (u32 y = 0; y < cpu.frameHeight && equal; ++y)
            equal = 0 == memcmp(static_cast<const u8*>(mapped.pData) + std::size_t(y) * mapped.RowPitch, cpu.vuya.data() + y * rowBytes, std::size_t(cpu.frameWidth) * 4);
        context->Unmap(staging, 0);
    }
    _RELEASE(staging);
    return equal;
}

// Unload, and fail if anything of the load is still there.
inline void unloadChecked(CTexture& texture, const char* name, Result& out)
{
    texture.Unload();
    const bool stale = texture.flags.bLoaded || (HW.noLegacy ? texture.get_Width() || texture.get_Height() : texture.surface_get() != nullptr);
    if (stale)
    {
        Msg("! M2C error: asset survives unload name=%s", name);
        ++out.errors;
    }
}

inline void digestAssets(Result& out, const Negatives& negative)
{
    constexpr u32 kMaxCaptures = 3, kFrameMs = 500;

    const auto record = [&out](const std::string& key, const char* line) {
        out.assets = shader_stage::hashLine(out.assets, line);
        out.lines.emplace(key, line);
        Msg("MCAT %s", line);
    };
    char line[1024];

    {
        const auto bytes = texture_meta::syntheticBc1Header(10, 6);
        texture_meta::Info info;
        texture_meta::setRoundingDisabled(negative.round);
        const bool ok = texture_meta::readMemory(bytes.data(), bytes.size(), info);
        texture_meta::setRoundingDisabled(false);
        xr_sprintf(line, "synthetic name=bc1_10x6 read=%u w=%u h=%u", u32(ok), info.width, info.height);
        record("synthetic bc1_10x6", line);
        if (!negative.round && (!ok || info.width != 12 || info.height != 8))
        {
            Msg("! M2C error: synthetic size");
            ++out.errors;
        }
    }

    const auto list = [](const char* mask) {
        FS_FileSet files;
        FS.file_list(files, fsgame::game_textures, FS_ListFiles, mask);
        xr_vector<std::string> names;
        for (const auto& file : files)
        {
            std::string name = file.name.c_str();
            const auto dot = name.rfind('.');
            if (dot != std::string::npos)
                name.resize(dot);
            if (name.find("#alpha") == std::string::npos) // companion of a movie
                names.push_back(name);
        }
        std::sort(names.begin(), names.end());
        return names;
    };
    const auto sequences = list("*.seq");
    const auto movies = list("*.ogm");
    Msg("MCAT assets seq=%u ogm=%u avi=%u", u32(sequences.size()), u32(movies.size()), u32(list("*.avi").size()));

    string_path fn;
    for (u32 i = 0; i < sequences.size(); ++i)
    {
        const char* name = sequences[i].c_str();
        if (!FS.exist(fn, fsgame::game_textures, name, ".seq"))
            continue;
        texture_meta::Sequence sequence;
        texture_meta::readSequence(fn, sequence);
        std::uint64_t names = shader_stage::kHashSeed;
        for (const auto& frame : sequence.frames)
            names = shader_stage::hashLine(names, frame);

        ref_texture texture;
        texture.create(name);
        texture->Unload(); // a level binding may still hold it loaded
        texture->Load();
        if (r5_audit::stopped())
            return;
        // Cross-check with what CTexture itself loaded.
        const u32 expectedMSPF = sequence.msPerFrame + (i == 0 && flag("-m2c_neg_seq") ? 1 : 0);
        if (texture->seqMSPF != expectedMSPF || (texture->flags.seqCycles != 0) != sequence.cycled)
        {
            Msg("! M2C error: sequence state name=%s mspf=%u expected=%u", name, texture->seqMSPF, expectedMSPF);
            ++out.errors;
        }
        xr_sprintf(line, "seq name=%s frames=%u mspf=%u cycled=%u w=%u h=%u names=%016llx", name, u32(sequence.frames.size()), texture->seqMSPF,
            u32(texture->flags.seqCycles), texture->get_Width(), texture->get_Height(), names);
        record(std::string("seq ") + name, line);
        unloadChecked(*texture._get(), name, out);
    }

    for (u32 i = 0; i < movies.size(); ++i)
    {
        const char* name = movies[i].c_str();
        if (!FS.exist(fn, fsgame::game_textures, name, ".ogm"))
            continue;
        ref_texture texture;
        texture.create(name);
        texture->Unload(); // a level binding may still hold it loaded
        texture->Load();
        if (r5_audit::stopped())
            return;

        texture_meta::MovieFrame frame;
        const bool decoded = texture_meta::decodeMovieFrame(fn, kFrameMs, frame);
        const std::uint64_t hash = frameHash(frame);
        xr_sprintf(line, "movie name=%s w=%u h=%u frame=%ux%u decoded=%u vuya=%016llx", name, texture->get_Width(), texture->get_Height(), frame.frameWidth,
            frame.frameHeight, u32(decoded), hash);
        record(std::string("movie ") + name, line);

        // Not hashed: only R4 and hybrid have the upload to compare with.
        if (!HW.noLegacy && decoded && out.captures < kMaxCaptures)
        {
            if (flag("-m2c_neg_capture"))
                frame.vuya[0] ^= 0xFF;
            const bool equal = matchesLegacyUpload(*texture._get(), kFrameMs, frame);
            ++out.captures;
            Msg("MCAT capture name=%s ms=%u equal=%u", name, kFrameMs, u32(equal));
            if (!equal)
            {
                Msg("! M2C error: legacy upload differs name=%s", name);
                ++out.errors;
            }
        }
        unloadChecked(*texture._get(), name, out);
    }
    if (!HW.noLegacy && !movies.empty() && out.captures == 0)
    {
        Msg("! M2C error: no movie frame was compared with the legacy upload");
        ++out.errors;
    }

    // Only with the flag: the positive records above stay unchanged without it.
    if (flag("-m2c_neg_frame"))
    {
        const FrameChoice choice = chooseFrames(movies);
        if (choice.movie.empty() || !FS.exist(fn, fsgame::game_textures, choice.movie.c_str(), ".ogm"))
        {
            out.noFrameChoice = true;
            return;
        }
        const u32 time = negative.frame ? choice.later : choice.first;
        if (negative.frame)
            Msg("M2C negative frame name=%s ms=%u", choice.movie.c_str(), time);
        texture_meta::MovieFrame frame;
        const bool decoded = texture_meta::decodeMovieFrame(fn, time, frame);
        xr_sprintf(line, "frame name=%s decoded=%u vuya=%016llx", choice.movie.c_str(), u32(decoded), frameHash(frame));
        record("frame " + choice.movie, line);
    }
}
} // namespace m2c

#include "m2c_models.h"

// One load of everything level_Load reads that 2C covers. No native upload, no
// live bridge and no game objects.
bool CRender::m2cLoadAssets(m2c::Result& out, const m2c::Negatives& negative)
{
    auto& cat = level_catalog::instance();
    R_ASSERT(!cat.active && Shaders.empty() && Visuals.empty() && nVB.empty());
    if (!cat.begin(false))
        FATAL("level_catalog: %s", cat.lastError.c_str());

    IReader* level = FS.r_open(fsgame::level, fsgame::level_files::level);
    R_ASSERT(level);
    {
        IReader* chunk = level->open_chunk(fsL_SHADERS);
        R_ASSERT(chunk);
        const u32 count = chunk->r_u32();
        Shaders.resize(count);
        if (!cat.beginShaders(count))
            FATAL("level_catalog: %s", cat.lastError.c_str());
        for (u32 i = 0; i < count; i++)
        {
            string512 n_sh, n_tlist;
            LPCSTR n = LPCSTR(chunk->pointer());
            chunk->skip_stringZ();
            if (!cat.addShader(i, n))
                FATAL("level_catalog: %s", cat.lastError.c_str());
            if (0 == n[0])
                continue;
            xr_strcpy(n_sh, n);
            const LPSTR delim = strchr(n_sh, '/');
            if (!delim)
                FATAL("m2c: level shader entry %u has no '/': [%s]", i, n_sh);
            *delim = 0;
            xr_strcpy(n_tlist, delim + 1);
            Shaders[i] = dxRenderDeviceRender::Instance().Resources->Create(n_sh, n_tlist);
        }
        chunk->close();
    }

    for (const BOOL alternative : {FALSE, TRUE})
    {
        CStreamReader* geom = FS.rs_open(fsgame::level, alternative ? fsgame::level_files::level_geomx : fsgame::level_files::level_geom);
        R_ASSERT(geom);
        LoadBuffers(geom, alternative);
        if (!alternative)
            LoadSWIs(geom);
        FS.r_close(geom);
    }
    if (r5_audit::stopped())
    {
        FS.r_close(level);
        return false;
    }

    {
        IReader* chunk = level->open_chunk(fsL_VISUALS);
        LoadVisuals(chunk);
        chunk->close();
    }
    FS.r_close(level);
    if (!cat.finalize())
        FATAL("level_catalog: %s", cat.lastError.c_str());
    out.materials = cat.materialsHash;
    out.geometry = cat.geometryHash;
    out.visuals = u32(Visuals.size());

    const auto legacy = [&out](const auto& buffers) {
        for (const auto* buffer : buffers)
            out.legacyBuffers += buffer != nullptr;
    };
    legacy(nVB);
    legacy(xVB);
    legacy(nIB);
    legacy(xIB);

    // Buffer layouts and source bytes (catalog.geometry covers visuals only).
    const auto hashBuffers = [&out](const char* kind, const auto& buffers, auto layout) {
        for (const auto& meta : buffers)
        {
            char line[128];
            xr_sprintf(line, "%s %016llx %016llx", kind, layout(meta), meta.srcHash);
            out.buffers = shader_stage::hashLine(out.buffers, line);
        }
    };
    const auto vertexLayout = [](const auto& meta) { return meta.layoutHash; };
    const auto noLayout = [](const auto&) { return std::uint64_t{}; };
    hashBuffers("vn", cat.normalVBs, vertexLayout);
    hashBuffers("vx", cat.alternateVBs, vertexLayout);
    hashBuffers("in", cat.normalIBs, noLayout);
    hashBuffers("ix", cat.alternateIBs, noLayout);

    // SGeometry content each mesh ends up with (buffers excluded).
    for (const auto* visual : Visuals)
    {
        const auto* mesh = dynamic_cast<const IRender_Mesh*>(visual);
        if (!mesh || !mesh->rm_geom._get())
            continue;
        char line[256];
        xr_sprintf(line, "mesh type=%u stride=%u v=%u %u i=%u %u", visual->Type, mesh->rm_geom->vb_stride, mesh->vBase, mesh->vCount, mesh->iBase, mesh->iCount);
        out.geoms = shader_stage::hashLine(out.geoms, line);
    }

    // Own-buffer CPU bytes (no-legacy only) and SGeometry identity.
    std::set<const SGeometry*> geometries;
    const auto visit = [&](const IRender_Mesh* mesh) {
        if (!mesh)
            return;
        if (mesh->rm_geom._get())
        {
            ++out.meshCount;
            geometries.insert(mesh->rm_geom._get());
        }
        for (const auto& bytes : {mesh->cpuVertices, mesh->cpuIndices})
        {
            if (!bytes)
                continue;
            ++out.ownBuffers;
            out.ownBytes = shader_stage::hashLine(out.ownBytes, std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        }
    };
    for (const auto* visual : Visuals)
    {
        visit(dynamic_cast<const IRender_Mesh*>(visual));
        if (const auto* fixed = dynamic_cast<const Fvisual*>(visual))
            visit(fixed->m_fast);
    }
    out.geomCount = u32(geometries.size());
    if (HW.noLegacy && out.geomCount != out.meshCount)
    {
        Msg("! M2C error: geometries merged meshes=%u distinct=%u", out.meshCount, out.geomCount);
        ++out.errors;
    }

    m2c::digestTextures(Shaders, out, negative);
    if (r5_audit::stopped())
        return false;
    m2c::digestMaterials(Shaders, Visuals, cat, out, negative);
    m2c::digestAssets(out, negative);
    return !r5_audit::stopped();
}

void CRender::m2cUnloadAssets()
{
    for (auto* visual : Visuals)
    {
        visual->Release();
        xr_delete(visual);
    }
    Visuals.clear();
    for (auto& swi : SWIs)
        xr_free(swi.sw);
    SWIs.clear();
    for (auto* buffers : {&nVB, &xVB})
    {
        for (auto*& buffer : *buffers)
            _RELEASE(buffer);
        buffers->clear();
    }
    for (auto* buffers : {&nIB, &xIB})
    {
        for (auto*& buffer : *buffers)
            _RELEASE(buffer);
        buffers->clear();
    }
    nDC.clear();
    xDC.clear();
    Shaders.clear();
    level_catalog::instance().clear();
}

void m2c::probeLevelAssets()
{
    const bool models = flag("-m2c_models"), catalog = flag("-m2c_catalog");
    if ((!models && !catalog) || flag("-m2b_no_shader_vm"))
        return;
    const auto fail = [](const char* id) {
        Msg("! M2C fault=%s", id);
        if (r5_audit::noLegacyRequested())
            r5_audit::emitStop([](const char* line) { Msg("%s", line); }, id);
    };

    if (models)
    {
        CRender& render = RImplementation;
        const bool ownPool = !render.Models;
        if (ownPool)
            render.Models = xr_new<CModelPool>();
        const u32 smap = render.m_SMAPSize;
        render.m_SMAPSize = 0;
        g_m2cProbing = true;

        xr_vector<std::string> lines[2];
        u32 errors{};
        for (u32 i = 0; i < 2 && !r5_audit::stopped(); ++i)
        {
            Msg("MCAT models pass=%u", i + 1);
            render.m2cModels(i == 1 && flag("-m2c_neg_model"), lines[i], errors);
        }

        g_m2cProbing = false;
        render.m_SMAPSize = smap;
        if (ownPool)
            xr_delete(render.Models);
        if (r5_audit::stopped())
            return;

        const bool same = !lines[0].empty() && lines[0] == lines[1];
        for (std::size_t i = 0; i < lines[0].size() && i < lines[1].size(); ++i)
            if (lines[0][i] != lines[1][i])
                Msg("M2C mismatch model first=[%s] reload=[%s]", lines[0][i].c_str(), lines[1][i].c_str());
        Msg("MCAT models reload equal=%d", int(same));
        Msg("MCAT models verdict=%s equal=%d errors=%u", same && !errors ? "PASS" : "FAIL", int(same), errors);
        if (!same)
            fail("m2c_reload_mismatch");
        else if (errors)
            fail("m2c_asset_error");
        if (r5_audit::stopped())
            return;
    }
    if (!catalog)
        return;

    string_path folder{};
    if (const std::string text = r5_diag_gate::value("-m2c_level"); !text.empty())
        sscanf_s(text.c_str(), "%259s", folder, static_cast<unsigned>(sizeof(folder)));
    string_path fn;
    if (folder[0])
    {
        xr_strcat(folder, "\\");
        FS.get_path(fsgame::level)->_set(folder);
    }
    if (!folder[0] || !FS.exist(fn, fsgame::level, fsgame::level_files::level))
    {
        fail("m2c_level");
        return;
    }

    CRender& render = RImplementation;
    const bool ownModels = !render.Models;
    if (ownModels)
        render.Models = xr_new<CModelPool>();
    const u32 smapSize = render.m_SMAPSize;
    render.m_SMAPSize = 0; // same shader defines with and without render targets
    g_m2cProbing = true;

    Result pass[2];
    bool complete = true;
    for (u32 i = 0; i < 2 && complete; ++i)
    {
        // Negatives alter the reload only, so the first pass stays a reference.
        Negatives negative;
        if (i == 1)
            negative = {flag("-m2c_neg_width"), flag("-m2c_neg_round"), flag("-m2c_neg_constant"), flag("-m2c_neg_frame")};
        complete = render.m2cLoadAssets(pass[i], negative);
        if (!complete)
        {
            // Release before teardown deletes the resource manager.
            render.m2cUnloadAssets();
            break;
        }
        const Result& r = pass[i];
        Msg("MCAT pass=%u materials=%016llx geometry=%016llx meshes=%016llx buffers=%016llx textures=%016llx formats=%016llx", i + 1, r.materials, r.geometry, r.geoms,
            r.buffers, r.textures, r.formats);
        Msg("MCAT pass=%u visuals=%u textures=%u movies=%u rounded=%u legacy_buffers=%u", i + 1, r.visuals, r.textureCount, r.movies, r.rounded, r.legacyBuffers);
        Msg("MCAT pass=%u shaders=%u catalog=%016llx assets=%016llx", i + 1, u32(r.materialLines.size()), r.catalog, r.assets);
        Msg("MCAT pass=%u own_buffers=%u own_bytes=%016llx meshes=%u sgeometries=%u captures=%u errors=%u", i + 1, r.ownBuffers, r.ownBytes, r.meshCount, r.geomCount,
            r.captures, r.errors);
        render.m2cUnloadAssets();
    }

    g_m2cProbing = false;
    render.m_SMAPSize = smapSize;
    if (ownModels)
        xr_delete(render.Models);
    if (!complete)
        return; // the stop is already logged

    const Result &a = pass[0], &b = pass[1];
    bool same = a.materials == b.materials && a.geometry == b.geometry && a.geoms == b.geoms && a.buffers == b.buffers && a.textures == b.textures && a.formats == b.formats &&
        a.catalog == b.catalog && a.assets == b.assets && a.ownBuffers == b.ownBuffers && a.ownBytes == b.ownBytes;
    for (const auto& [id, line] : a.materialLines)
    {
        const auto it = b.materialLines.find(id);
        if (it == b.materialLines.end() || it->second != line)
        {
            Msg("M2C mismatch material id=%u first=[%s] reload=[%s]", id, line.c_str(), it == b.materialLines.end() ? "-" : it->second.c_str());
            break;
        }
    }
    for (const auto& [name, line] : a.lines)
    {
        const auto it = b.lines.find(name);
        if (it == b.lines.end() || it->second != line)
        {
            Msg("M2C mismatch first=[%s] reload=[%s]", line.c_str(), it == b.lines.end() ? "-" : it->second.c_str());
            break;
        }
    }
    Msg("MCAT reload equal=%d", int(same));
    const u32 errors = a.errors + b.errors;
    const bool noFrame = a.noFrameChoice || b.noFrameChoice;
    Msg("MCAT verdict=%s equal=%d errors=%u", same && !errors && !noFrame ? "PASS" : "FAIL", int(same), errors);
    if (noFrame) // the negative could not be applied
        fail("m2c_neg_frame_none");
    else if (!same)
        fail("m2c_reload_mismatch");
    else if (errors)
        fail("m2c_asset_error");
}

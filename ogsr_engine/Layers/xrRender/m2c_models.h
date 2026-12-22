#pragma once
// N8 M2 2C: opt-in (-m2c_models) own-buffer comparison on two real OGF assets,
// one non-skinned and one skinned: what the engine loader keeps (or uploaded)
// against bytes read by this file's own chunk walker. Load, unload, reload.
// Uses CModelPool::Instance_Load from a reader, so no game object is needed.
// -m2c_neg_model hands the loader one altered vertex byte per part on the reload.
// Claude Sonnet 5.6 (Claude Code). Included only by m2c_catalog.h.

#include "FHierrarhyVisual.h"
#include "FSkinned.h"

#include <cstring>

namespace m2c
{
struct ModelPart
{
    u32 type{}, vcount{}, icount{}, links{}; // links 0: not skinned
    std::size_t vbAt{}, vbBytes{}, ibAt{}, ibBytes{}; // offsets into the file
};

// Plain {id, size, data} walk, independent of IReader.
inline bool findChunk(const u8* file, std::size_t from, std::size_t size, u32 id, std::size_t& at, std::size_t& bytes)
{
    for (std::size_t p = from; p + 8 <= from + size;)
    {
        u32 chunk, length;
        memcpy(&chunk, file + p, 4);
        memcpy(&length, file + p + 4, 4);
        if (p + 8 + length > from + size)
            return false;
        if (chunk == id) // a compressed chunk has the top bit set and never matches
        {
            at = p + 8;
            bytes = length;
            return true;
        }
        p += 8 + std::size_t(length);
    }
    return false;
}

inline bool parsePart(const u8* file, std::size_t from, std::size_t size, ModelPart& part)
{
    std::size_t at, bytes;
    if (!findChunk(file, from, size, OGF_HEADER, at, bytes) || bytes < 2)
        return false;
    part.type = file[at + 1];
    if (!findChunk(file, from, size, OGF_VERTICES, at, bytes) || bytes <= 8)
        return false;
    u32 format;
    memcpy(&format, file + at, 4);
    memcpy(&part.vcount, file + at + 4, 4);
    if (part.type == MT_SKELETON_GEOMDEF_PM || part.type == MT_SKELETON_GEOMDEF_ST)
        part.links = format >= OGF_VERTEXFORMAT_FVF_1L ? format / OGF_VERTEXFORMAT_FVF_1L : format;
    part.vbAt = at + 8;
    part.vbBytes = bytes - 8;
    if (!findChunk(file, from, size, OGF_INDICES, at, bytes) || bytes <= 4)
        return false;
    memcpy(&part.icount, file + at, 4);
    part.ibAt = at + 4;
    part.ibBytes = std::size_t(part.icount) * 2;
    return part.vcount && part.icount && part.links <= 4 && part.ibBytes + 4 <= bytes && part.vbBytes % part.vcount == 0;
}

inline bool parseModel(const xr_vector<u8>& file, xr_vector<ModelPart>& parts)
{
    std::size_t at, bytes;
    parts.clear();
    if (!findChunk(file.data(), 0, file.size(), OGF_CHILDREN, at, bytes))
    {
        ModelPart part;
        if (!parsePart(file.data(), 0, file.size(), part))
            return false;
        parts.push_back(part);
        return true;
    }
    const std::size_t childrenAt = at, childrenBytes = bytes;
    for (u32 i = 0; findChunk(file.data(), childrenAt, childrenBytes, i, at, bytes); ++i)
    {
        ModelPart part;
        if (!parsePart(file.data(), at, bytes, part))
            return false;
        parts.push_back(part);
    }
    return !parts.empty();
}

inline std::uint64_t fnv1a(const void* data, std::size_t size) // Matches tools/ogf_ref.py.
{
    std::uint64_t hash = 0xcbf29ce484222325ull;
    for (std::size_t i = 0; i < size; ++i)
        hash = (hash ^ static_cast<const u8*>(data)[i]) * 0x100000001b3ull;
    return hash;
}

// R4 and hybrid: the bytes of a created D3D11 buffer.
inline bool readBuffer(ID3DBuffer* source, xr_vector<u8>& out)
{
    out.clear();
    if (!source)
        return false;
    D3D_BUFFER_DESC desc;
    source->GetDesc(&desc);
    desc.Usage = D3D_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ID3DBuffer* staging{};
    if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &staging)))
        return false;
    auto* context = HW.get_context(RCache.context_id);
    context->CopyResource(staging, source);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    const bool ok = SUCCEEDED(context->Map(staging, 0, D3D_MAP_READ, 0, &mapped));
    if (ok)
    {
        const auto* bytes = static_cast<const u8*>(mapped.pData);
        out.assign(bytes, bytes + desc.ByteWidth);
        context->Unmap(staging, 0);
    }
    _RELEASE(staging);
    return ok;
}
} // namespace m2c

// One load of both assets; lines must be the same on every pass and mode.
bool CRender::m2cModels(bool corrupt, xr_vector<std::string>& lines, u32& errors)
{
    constexpr const char* kModels[]{"objects\\dynamics\\plitka\\plitka1", "monsters\\dog\\dog_bulterier"};
    for (const char* name : kModels)
    {
        string_path fn;
        if (!FS.exist(fn, fsgame::game_meshes, name, ".ogf"))
        {
            Msg("! M2C error: model missing name=%s", name);
            ++errors;
            return false;
        }
        IReader* source = FS.r_open(fn);
        const auto* begin = static_cast<const u8*>(source->pointer());
        const xr_vector<u8> file(begin, begin + source->length());
        FS.r_close(source);

        xr_vector<m2c::ModelPart> parts;
        if (!m2c::parseModel(file, parts))
        {
            Msg("! M2C error: model parse name=%s", name);
            ++errors;
            return false;
        }

        xr_vector<u8> input = file;
        if (corrupt)
        {
            constexpr u32 kPositionAt[]{0, 0, 4, 6, 8}; // by link count; bone ids stay
            for (const auto& part : parts)
                input[part.vbAt + kPositionAt[part.links]] ^= 0x01;
            Msg("M2C negative model name=%s parts=%u", name, u32(parts.size()));
        }

        IReader reader(input.data(), input.size());
        const BOOL duplicate = Models->bAllowChildrenDuplicate;
        Models->bAllowChildrenDuplicate = FALSE; // as CModelPool::Create does
        dxRender_Visual* visual = Models->Instance_Load(name, &reader, FALSE);
        Models->bAllowChildrenDuplicate = duplicate;

        xr_vector<dxRender_Visual*> loaded;
        if (auto* group = dynamic_cast<FHierrarhyVisual*>(visual))
            loaded = group->children;
        else
            loaded.push_back(visual);
        if (loaded.size() != parts.size())
        {
            Msg("! M2C error: model parts name=%s file=%u loaded=%u", name, u32(parts.size()), u32(loaded.size()));
            ++errors;
        }

        for (u32 i = 0; i < parts.size() && i < loaded.size(); ++i)
        {
            const auto& part = parts[i];
            auto* mesh = dynamic_cast<Fvisual*>(loaded[i]);
            auto* skin = dynamic_cast<CSkeletonX*>(loaded[i]);
            if (!mesh || (part.links != 0) != (skin != nullptr) || mesh->vCount != part.vcount || mesh->iCount != part.icount)
            {
                Msg("! M2C error: model shape name=%s part=%u", name, i);
                ++errors;
                continue;
            }

            bool equal = true;
            std::uint64_t vb{}, ib{}, gpuVb{};
            const u8* refVb = file.data() + part.vbAt;
            const u8* refIb = file.data() + part.ibAt;
            const auto same = [](const void* data, std::size_t size, const u8* ref, std::size_t refSize) {
                return data && size == refSize && 0 == memcmp(data, ref, refSize);
            };

            // The visual's own buffers: CPU bytes in no-legacy, read back otherwise.
            const auto own = [&](const std::shared_ptr<const std::vector<u8>>& cpu, ID3DBuffer* gpu, const u8* ref, std::size_t refSize, std::uint64_t& hash) {
                if (HW.noLegacy)
                {
                    hash = cpu ? m2c::fnv1a(cpu->data(), cpu->size()) : 0;
                    return !gpu && cpu && same(cpu->data(), cpu->size(), ref, refSize);
                }
                xr_vector<u8> bytes;
                const bool read = m2c::readBuffer(gpu, bytes);
                hash = read ? m2c::fnv1a(bytes.data(), bytes.size()) : 0;
                return !cpu && read && same(bytes.data(), bytes.size(), ref, refSize);
            };

            if (!skin)
            {
                equal &= own(mesh->cpuVertices, mesh->p_rm_Vertices, refVb, part.vbBytes, vb);
                equal &= own(mesh->cpuIndices, mesh->p_rm_Indices, refIb, part.ibBytes, ib);
            }
            else
            {
                // The skinned vertex replica is the file's vertex block in every mode.
                CSkeletonX::SSkinReplica replica;
                u32 rows{}, indexCount{};
                const void* vertices{};
                if (skin->skinReplica(replica))
                {
                    rows = replica.rows;
                    vertices = replica.vertices;
                }
                else if (skin->rigidSingle())
                    vertices = skin->rigidVertices1W(rows);
                const std::size_t vbSize = std::size_t(rows) * (part.vbBytes / part.vcount);
                vb = vertices && vbSize == part.vbBytes ? m2c::fnv1a(vertices, vbSize) : 0;
                equal &= same(vertices, vbSize, refVb, part.vbBytes);

                const u16* indices = skin->rigidIndices(indexCount);
                ib = indices && indexCount == part.icount ? m2c::fnv1a(indices, part.ibBytes) : 0;
                equal &= same(indices, std::size_t(indexCount) * 2, refIb, part.ibBytes);

                // Its own index buffer is a second copy.
                std::uint64_t second{};
                equal &= own(mesh->cpuIndices, mesh->p_rm_Indices, refIb, part.ibBytes, second);

                // The converted hardware vertices have no file form: identity only.
                if (HW.noLegacy)
                    equal &= !mesh->p_rm_Vertices;
                else
                {
                    xr_vector<u8> bytes;
                    equal &= m2c::readBuffer(mesh->p_rm_Vertices, bytes);
                    gpuVb = m2c::fnv1a(bytes.data(), bytes.size());
                }
            }

            const std::uint64_t referenceVb = m2c::fnv1a(refVb, part.vbBytes), referenceIb = m2c::fnv1a(refIb, part.ibBytes);
            const auto zero = [](u8 byte) { return byte == 0; };
            if (std::all_of(refVb, refVb + part.vbBytes, zero) || std::all_of(refIb, refIb + part.ibBytes, zero))
                equal = false;

            char line[1024];
            xr_sprintf(line, "model name=%s part=%u type=%u vcount=%u icount=%u vb_bytes=%u ib_bytes=%u ref_vb=%016llx ref_ib=%016llx vb=%016llx ib=%016llx equal=%u", name, i,
                part.type, part.vcount, part.icount, u32(part.vbBytes), u32(part.ibBytes), referenceVb, referenceIb, vb, ib, u32(equal));
            Msg("MCAT %s", line);
            lines.emplace_back(line);
            // Mode specific; compared between the passes only.
            xr_sprintf(line, "storage name=%s part=%u links=%u source=%s gpu_vb=%016llx", name, i, part.links, HW.noLegacy ? "cpu" : "d3d11", gpuVb);
            Msg("M2C %s", line);
            lines.emplace_back(line);
            if (!equal)
            {
                Msg("! M2C error: model bytes differ name=%s part=%u", name, i);
                ++errors;
            }
        }

        visual->Release();
        xr_delete(visual);
        // Drop the shared replica blocks so the reload copies from its input again.
        g_pSharedMemoryContainer->clean();
        Msg("M2C model unloaded name=%s", name);
    }
    return true;
}

#include "stdafx.h"

#include <DirectXTex.h>

#include "../../Include/texture_meta.h"
#include "../../Include/r5_audit.h"

void fix_texture_name(const char* fn)
{
    char* _ext = strext(fn);
    if (_ext && (0 == _stricmp(_ext, ".tga") || 0 == _stricmp(_ext, ".dds") || 0 == _stricmp(_ext, ".bmp") || 0 == _stricmp(_ext, ".ogm")))
        *_ext = 0;
}

// Name to DDS file, with the bump and missing-texture fallbacks. Shared by the
// D3D11 load and the device-free metadata read.
static void resolveTexturePath(LPCSTR fRName, string_path& fn)
{
    // validation
    R_ASSERT(fRName && fRName[0]);

    // make file name
    string_path fname;
    xr_strcpy(fname, fRName);
    fix_texture_name(fname);

    if (strstr(fname, "_bump") && !FS.exist(fn, "$game_textures$", fname, ".dds"))
    {
        Msg("! Fallback to default bump map: [%s]", fname);

        if (strstr(fname, "_bump#"))
            R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump#", ".dds"), "ed_dummy_bump#");
        else
            R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump", ".dds"), "ed_dummy_bump");
    }
    else if (!FS.exist(fn, "$level$", fname, ".dds") && !FS.exist(fn, "$game_saves$", fname, ".dds") && !FS.exist(fn, "$game_textures$", fname, ".dds"))
    {
        Msg("! Can't find texture [%s]", fname);

        R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_not_existing_texture", ".dds"));
    }
}

namespace texture_meta
{
static bool g_roundingDisabled = false;

void setRoundingDisabled(bool disabled) { g_roundingDisabled = disabled; }

bool read(const char* name, Info& out)
{
    out = {};
    string_path fn;
    resolveTexturePath(name, fn);

    IReader* file = FS.r_open(fn);
    R_ASSERT(file);
    DirectX::TexMetadata meta{};
    const bool ok = readMemory(file->pointer(), file->length(), out);
    FS.r_close(file);
    if (!ok)
        Msg("! Failed to read DDS header: [%s]", fn);
    return ok;
}

bool readMemory(const void* data, std::size_t size, Info& out)
{
    out = {};
    DirectX::TexMetadata meta{};
    if (FAILED(DirectX::GetMetadataFromDDSMemory(reinterpret_cast<const uint8_t*>(data), size, DirectX::DDS_FLAGS_PERMISSIVE, meta)))
        return false;

    out.format = static_cast<u32>(meta.format);
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D)
        return true;

    out.width = static_cast<u32>(meta.width);
    out.height = static_cast<u32>(meta.height);
    out.mips = static_cast<u32>(meta.mipLevels);
    out.array = static_cast<u32>(meta.arraySize);
    out.cube = meta.IsCubemap();
    applyBlockRounding(out, DirectX::IsCompressed(meta.format) && !g_roundingDisabled);
    return true;
}
} // namespace texture_meta

ID3DBaseTexture* CRender::texture_load(LPCSTR fRName, u32& ret_msize)
{
    if (HW.nativeOnly)
    {
        r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, "legacy_texture");
        FATAL("R5 native-only: unsupported D3D11 texture allocation");
    }
    string_path fn;
    resolveTexturePath(fRName, fn);

    // Load and get header
    IReader* File = FS.r_open(fn);
    R_ASSERT(File);
#ifdef DEBUG
    Msg("* Loaded: %s[%zu]", fn, File->length());
#endif
    ID3DBaseTexture* pTexture2D{};
    DirectX::TexMetadata IMG{};
    DirectX::DDS_FLAGS dds_flags{DirectX::DDS_FLAGS_PERMISSIVE};
    bool allowFallback = true;

    do
    {
        DirectX::ScratchImage texture{};
        if (const auto hr = LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(File->pointer()), File->length(), dds_flags, &IMG, texture); FAILED(hr))
        {
            Msg("! Failed to load DDS texture from memory: [%s], hr: [%d]", fn, hr);
            break;
        }

        // DirectX requires compressed texture size to be
        // a multiple of 4. Make sure to meet this requirement.
        if (DirectX::IsCompressed(IMG.format))
        {
            IMG.width = texture_meta::roundBlockCompressed(IMG.width);
            IMG.height = texture_meta::roundBlockCompressed(IMG.height);
        }

        const auto hr = CreateTextureEx(HW.pDevice, texture.GetImages(), texture.GetImageCount(), IMG, D3D_USAGE_IMMUTABLE, D3D_BIND_SHADER_RESOURCE, 0, IMG.miscFlags,
                                        DirectX::CREATETEX_DEFAULT, &pTexture2D);

        if (SUCCEEDED(hr))
        {
            // Получилось. Считаем сколько весит текстура и сваливаем.
            ret_msize = texture.GetImages()[0].slicePitch * IMG.arraySize * IMG.depth;
            break;
        }

        if (!allowFallback)
        {
            Msg("! Failed CreateTextureEx: [%s], hr: [%d]", fn, hr);
            break; // Уже была вторая попытка, прекращаем.
        }

        // Помянем, не получилось загрузить текстуру...
        // Давай заново, с конвертацией текстур. Может помочь.
        dds_flags |= DirectX::DDS_FLAGS::DDS_FLAGS_NO_16BPP | DirectX::DDS_FLAGS_FORCE_RGB;
        allowFallback = false;
    } while (true);

    FS.r_close(File);

    return pTexture2D;
}
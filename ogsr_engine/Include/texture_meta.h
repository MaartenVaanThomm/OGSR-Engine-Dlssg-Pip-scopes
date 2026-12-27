#pragma once
// N8 M2 2C: device-free texture metadata helpers. Claude Sonnet 5.6 (Claude Code).
// Pure std header so tests/ can exercise it without the engine.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace texture_meta
{
// What CTexture exposes after a load. A 2D resource (including arrays and
// cubes) reports its size; volume and 1D resources report all zeros, matching
// CTexture::Load, which only reads D3D11_TEXTURE2D_DESC.
struct Info
{
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t mips{};
    std::uint32_t array{};
    std::uint32_t format{}; // DXGI_FORMAT; may differ from the created one
    bool cube{};
};

// CRender::texture_load rounds block-compressed sizes up to a multiple of 4.
inline std::size_t roundBlockCompressed(std::size_t dimension) { return (dimension + 3u) & ~static_cast<std::size_t>(3u); }

// The round-up texture_load applies before it creates the resource.
inline void applyBlockRounding(Info& info, bool blockCompressed)
{
    if (!blockCompressed)
        return;
    info.width = static_cast<std::uint32_t>(roundBlockCompressed(info.width));
    info.height = static_cast<std::uint32_t>(roundBlockCompressed(info.height));
}

// Header-only BC1 DDS for the probe's synthetic non-multiple-of-4 case: no
// shipped level texture needs the round-up.
inline std::vector<std::uint8_t> syntheticBc1Header(std::uint32_t width, std::uint32_t height)
{
    std::vector<std::uint8_t> bytes(128, 0);
    const auto put = [&bytes](std::size_t at, std::uint32_t value) {
        for (std::size_t i = 0; i < 4; ++i)
            bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    };
    put(0, 0x20534444u); // "DDS "
    put(4, 124); // header size
    put(8, 0x00081007u); // caps, height, width, pixel format, linear size
    put(12, height);
    put(16, width);
    put(20, ((width + 3) / 4) * ((height + 3) / 4) * 8);
    put(76, 32); // pixel format size
    put(80, 4); // FOURCC
    put(84, 0x31545844u); // "DXT1"
    put(108, 0x1000); // texture
    return bytes;
}

// Strict fields only: format is compared separately.
inline int formatRecord(char* out, std::size_t size, const char* name, const Info& info)
{
    return std::snprintf(out, size, "texture name=%s w=%u h=%u mips=%u array=%u cube=%u", name, info.width, info.height, info.mips, info.array, info.cube ? 1u : 0u);
}

// Engine side (xrRenderDX10/dx10Texture.cpp); not used by the unit tests.
// read() resolves a texture name like texture_load and reads the DDS header.
bool read(const char* name, Info& out);
// The header part of read(), for a DDS already in memory.
bool readMemory(const void* data, std::size_t size, Info& out);
// -m2c_neg_round only: drop the block-compressed round-up in read().
void setRoundingDisabled(bool disabled);

// Sequence and movie textures (xrRenderDX10/dx10SH_Texture.cpp).
struct Sequence
{
    bool cycled{};
    std::uint32_t msPerFrame{};
    std::vector<std::string> frames;
};

// The exact CTexture::apply_seq clock calculation, shared with the native
// metadata-only binder. Cycled sequences repeat both endpoints, as the legacy
// binder does: 0,1,...,N-1,N-1,...,1,0,0,1,... . The output is unchanged on
// invalid input.
inline bool sequenceFrameIndex(std::uint32_t timeMs, std::uint32_t msPerFrame,
    std::size_t frameCount, bool cycled, std::uint32_t& out)
{
    if (msPerFrame == 0 || frameCount == 0 ||
        frameCount > std::numeric_limits<std::uint32_t>::max())
        return false;
    const std::uint32_t count = static_cast<std::uint32_t>(frameCount);
    std::uint32_t frame = timeMs / msPerFrame;
    if (cycled)
    {
        frame = static_cast<std::uint32_t>(frame % (std::uint64_t(count) * 2));
        if (frame >= count)
            frame = (count - 1) - (frame % count);
    }
    else
        frame %= count;
    out = frame;
    return true;
}

// Match dx10Texture.cpp fix_texture_name for sequence entries. The
// underlying DDS often has a .tga spelling in the sequence file.
inline void stripSequenceExtension(std::string& frame)
{
    if (frame.size() < 4)
        return;
    auto suffix = frame.substr(frame.size() - 4);
    for (char& ch : suffix)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    if (suffix == ".tga" || suffix == ".dds" || suffix == ".bmp" || suffix == ".ogm")
        frame.resize(frame.size() - 4);
}

// Stage the image index and its byte counter together. Existing immutable
// images are shared. A late decode or budget rejection leaves both intact.
template<class Cache, class Load>
bool cacheSequenceFrames(Cache& cache, Sequence& seq, Load load)
{
    if (!seq.msPerFrame || seq.frames.empty())
        return false;
    Cache staged = cache;
    for (auto& frame : seq.frames)
    {
        stripSequenceExtension(frame);
        if (frame.empty() || !load(staged, frame.c_str()))
            return false;
    }
    cache = std::move(staged);
    return true;
}

// A missing .seq keeps the logical DDS name. An existing, invalid
// sequence must fail the draw instead of falling back to that DDS.
// The returned pointer is borrowed from name or sequence.
inline const char* sequenceFrameName(const char* name, const Sequence* sequence, std::uint32_t timeMs)
{
    if (!sequence)
        return name;
    std::uint32_t index = 0;
    if (!sequenceFrameIndex(timeMs, sequence->msPerFrame, sequence->frames.size(), sequence->cycled, index))
        return nullptr;
    return sequence->frames[index].c_str();
}

// path is the resolved .seq file.
void readSequence(const char* path, Sequence& out);

struct MovieFrame
{
    std::uint32_t width{}, height{}; // allocated atlas, as CTexture reports it
    std::uint32_t frameWidth{}, frameHeight{};
    std::vector<std::uint8_t> vuya;
};
// Decodes the frame shown timeMs after a looped start, with no device. path is
// the resolved .ogm file.
bool decodeMovieFrame(const char* path, std::uint32_t timeMs, MovieFrame& out);
} // namespace texture_meta

#pragma once
// N8 M4 A1: bounded read of level.fog_vol for the "fog volumes not drawn" rows.
// Native does not build the volumes (their constructor needs a D3D11 device),
// so only the profile name and transform of each one are read, and every
// obstacle matrix is stepped over. Standard C++ only; tests/ covers it.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace level_fog_inventory
{
constexpr std::size_t kMatrixBytes = 16 * sizeof(float);

struct Volume
{
    std::string profile;
    float transform[16]{}; // row major, translation at 12..14
};

// data points at the volume count, directly after the u16 version. Returns false
// when the file ends early; out then holds the complete volumes before the cut.
inline bool parse(const void* data, std::size_t size, std::vector<Volume>& out)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::size_t pos = 0;
    const auto read = [&](void* to, std::size_t count) {
        if (size - pos < count)
            return false;
        std::memcpy(to, bytes + pos, count);
        pos += count;
        return true;
    };
    const auto term = [](std::uint8_t c) { return c == '\r' || c == '\n'; };

    out.clear();
    std::uint32_t volumes = 0;
    if (!read(&volumes, sizeof(volumes)))
        return false;
    for (std::uint32_t v = 0; v < volumes; ++v)
    {
        // Same stepping as IReader::r_string: the first byte always belongs to
        // the string, then all following CR/LF bytes are consumed.
        const std::size_t start = pos;
        std::size_t length = 0;
        while (pos < size)
        {
            ++pos;
            ++length;
            if (pos < size && term(bytes[pos]))
            {
                while (pos < size && term(bytes[pos]))
                    ++pos;
                break;
            }
        }
        Volume volume;
        volume.profile.assign(reinterpret_cast<const char*>(bytes) + start, length);
        std::uint32_t obstacles = 0;
        if (!read(volume.transform, kMatrixBytes) || !read(&obstacles, sizeof(obstacles)))
            return false;
        if (obstacles > (size - pos) / kMatrixBytes)
            return false;
        pos += obstacles * kMatrixBytes;
        out.push_back(std::move(volume));
    }
    return true;
}
} // namespace level_fog_inventory

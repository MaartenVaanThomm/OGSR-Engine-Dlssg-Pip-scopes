#pragma once

#include <dxgiformat.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace r5
{
inline bool isSdrOutputFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        format == DXGI_FORMAT_B8G8R8A8_UNORM;
}

// Keep captures in logical RGBA channel order for the existing CPU oracles.
inline void copySdrRowToRgba(std::uint8_t* dst, const std::uint8_t* src,
    std::size_t rowBytes, DXGI_FORMAT format)
{
    if (format != DXGI_FORMAT_B8G8R8A8_UNORM)
    {
        std::memcpy(dst, src, rowBytes);
        return;
    }

    for (std::size_t i = 0; i < rowBytes; i += 4)
    {
        dst[i] = src[i + 2];
        dst[i + 1] = src[i + 1];
        dst[i + 2] = src[i];
        dst[i + 3] = src[i + 3];
    }
}
} // namespace r5

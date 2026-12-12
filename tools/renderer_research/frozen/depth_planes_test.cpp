#include "depth_planes.h"
#include <array>
#include <stdexcept>

int main()
{
    constexpr size_t width = 3, height = 2, packedPitch = 16, depthPitch = 16, stencilPitch = 8;
    std::array<unsigned char, packedPitch * height> packed{};
    std::array<unsigned char, depthPitch * height> depth;
    std::array<unsigned char, stencilPitch * height> stencil;
    depth.fill  (0xa5);
    stencil.fill(0xa5);
    for (size_t y = 0; y < height; ++y)
        for (size_t x = 0; x < width; ++x)
            for (size_t k = 0; k < 4; ++k)
                packed[y * packedPitch + 4 * x + k] = static_cast<unsigned char>(1 + y * 40 + x * 4 + k);
    for (size_t y = 0; y < height; ++y)
    {
        frozen::splitDepthStencilRow(packed.data() + y * packedPitch, depth.data() + y * depthPitch, width, false);
        frozen::splitDepthStencilRow(packed.data() + y * packedPitch, stencil.data() + y * stencilPitch, width, true);
        for (size_t x = 0; x < width; ++x)
        {
            for (size_t k = 0; k < 4; ++k)
                if (frozen::depthStencilByte(depth.data() + y * depthPitch, stencil.data() + y * stencilPitch, x, k) != packed[y * packedPitch + 4 * x + k])
                    throw std::runtime_error("depth/stencil reconstruction failed");
            if (depth[y * depthPitch + 4 * x + 3] != 0xa5)
                throw std::runtime_error("depth padding overwritten");
        }
        for (size_t x = width; x < stencilPitch; ++x)
            if (stencil[y * stencilPitch + x] != 0xa5) throw std::runtime_error("stencil padding overwritten");
        for (size_t x = width * 4; x < depthPitch; ++x)
            if (depth[y * depthPitch + x] != 0xa5) throw std::runtime_error("depth row padding overwritten");
    }
}

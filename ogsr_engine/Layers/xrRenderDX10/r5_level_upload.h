#pragma once

#include <cstdint>

namespace r5
{
bool levelBegin();
bool levelBuffer(bool alternate, bool indices, std::uint32_t id,
    const void* src, std::uint32_t bytes, std::uint64_t& verifiedHash);
bool levelEnd();
bool levelUnload();
} // namespace r5

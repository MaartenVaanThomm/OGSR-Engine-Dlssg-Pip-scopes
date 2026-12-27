#pragma once

// Per-frame index of identical constant blocks already written to the upload
// arena, so one bone palette shared by many submeshes and passes is stored once.
// Std only (unit tested). Claude Sonnet 5.6 (Claude Code).

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace level_arena_share
{
template <class Slice>
class Index
{
public:
    static constexpr std::size_t kMaxEntries = 1024; // past it, blocks are just not shared

    void clear()
    {
        map_.clear();
        entries_ = 0;
    }

    const Slice* find(const void* data, std::size_t bytes) const
    {
        const auto range = map_.equal_range(hash(data, bytes));
        for (auto it = range.first; it != range.second; ++it)
            if (it->second.data.size() == bytes && std::memcmp(it->second.data.data(), data, bytes) == 0)
                return &it->second.slice;
        return nullptr;
    }

    void add(const void* data, std::size_t bytes, const Slice& slice)
    {
        if (entries_ >= kMaxEntries)
            return;
        const auto* first = static_cast<const std::uint8_t*>(data);
        map_.emplace(hash(data, bytes), Entry{std::vector<std::uint8_t>(first, first + bytes), slice});
        ++entries_;
    }

    std::size_t size() const { return entries_; }

private:
    struct Entry
    {
        std::vector<std::uint8_t> data;
        Slice slice;
    };

    static std::uint64_t hash(const void* data, std::size_t bytes)
    {
        const auto* p = static_cast<const std::uint8_t*>(data);
        std::uint64_t h = 14695981039346656037ull;
        std::size_t i = 0;
        for (; i + 8 <= bytes; i += 8)
        {
            std::uint64_t word;
            std::memcpy(&word, p + i, 8);
            h = (h ^ word) * 1099511628211ull;
        }
        for (; i < bytes; ++i)
            h = (h ^ p[i]) * 1099511628211ull;
        return h;
    }

    std::unordered_multimap<std::uint64_t, Entry> map_;
    std::size_t entries_ = 0;
};
} // namespace level_arena_share

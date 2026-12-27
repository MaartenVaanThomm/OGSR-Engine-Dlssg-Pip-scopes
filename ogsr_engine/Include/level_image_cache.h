#pragma once
// A bounded cache of shared immutable images that evicts the least recently used image nobody
// else holds (pre-freeze review R03: a weather cycle names more skies than the bounds). An
// image a view still holds is never evicted. Std only; tests/test_level_image_cache.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>

namespace level_image_cache
{
template <class Key, class Value, class Hash = std::hash<Key>> class Cache
{
public:
    Cache(std::size_t maxEntries, std::uint64_t maxBytes) : maxEntries_(maxEntries), maxBytes_(maxBytes) {}

    std::shared_ptr<const Value> find(const Key& key)
    {
        const auto it = map_.find(key);
        if (it == map_.end())
            return nullptr;
        it->second.used = ++clock_;
        return it->second.value;
    }

    // The cached image, or nullptr when the images in use leave no room for it; nothing is
    // evicted then. key must not be cached.
    std::shared_ptr<const Value> insert(const Key& key, Value&& value, std::uint64_t bytes)
    {
        std::size_t heldEntries = 0;
        std::uint64_t heldBytes = 0;
        for (const auto& [name, entry] : map_)
            if (entry.value.use_count() > 1)
                ++heldEntries, heldBytes += entry.bytes;
        if (heldEntries >= maxEntries_ || bytes > maxBytes_ || heldBytes > maxBytes_ - bytes)
            return nullptr;
        while (map_.size() >= maxEntries_ || bytes_ > maxBytes_ - bytes)
        {
            auto oldest = map_.end();
            for (auto it = map_.begin(); it != map_.end(); ++it)
                if (it->second.value.use_count() == 1 && (oldest == map_.end() || it->second.used < oldest->second.used))
                    oldest = it;
            bytes_ -= oldest->second.bytes;
            map_.erase(oldest);
        }
        auto shared = std::make_shared<const Value>(std::move(value));
        map_.emplace(key, Entry{shared, bytes, ++clock_});
        bytes_ += bytes;
        return shared;
    }

    std::size_t size() const { return map_.size(); }
    std::uint64_t bytes() const { return bytes_; }
    void clear()
    {
        map_.clear();
        bytes_ = 0;
    }

private:
    struct Entry
    {
        std::shared_ptr<const Value> value;
        std::uint64_t bytes, used;
    };
    std::unordered_map<Key, Entry, Hash> map_;
    std::size_t maxEntries_;
    std::uint64_t maxBytes_, bytes_ = 0, clock_ = 0;
};
} // namespace level_image_cache

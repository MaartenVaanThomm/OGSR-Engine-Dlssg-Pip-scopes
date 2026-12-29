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

    // Whether an image of this size could enter now, past the images in use.
    bool fits(std::uint64_t bytes) const
    {
        std::size_t heldEntries = 0;
        std::uint64_t heldBytes = 0;
        for (const auto& [name, entry] : map_)
            if (entry.value.use_count() > 1)
                ++heldEntries, heldBytes += entry.bytes;
        return heldEntries < maxEntries_ && bytes <= maxBytes_ && heldBytes <= maxBytes_ - bytes;
    }

    // The cached image, or load(value, bytes) inserted. A key refused for room is not loaded
    // again until the images in use leave room for its size (REVIEW-2A finding 4). Null with
    // full = no room; fresh = this call loaded and refused it. Null without full = load failed.
    template <class Load>
    std::shared_ptr<const Value> resolve(const Key& key, Load&& load, bool* full = nullptr, bool* fresh = nullptr)
    {
        if (auto cached = find(key))
            return cached;
        const auto refused = rejected_.find(key);
        if (refused != rejected_.end() && !fits(refused->second))
        {
            if (full)
                *full = true;
            return nullptr;
        }
        Value value{};
        std::uint64_t bytes = 0;
        if (!load(value, bytes))
            return nullptr;
        auto shared = insert(key, std::move(value), bytes);
        if (!shared)
        {
            if (full)
                *full = true;
            if (fresh)
                *fresh = true;
        }
        return shared;
    }

    // The cached image, or nullptr when the images in use leave no room for it; nothing is
    // evicted then. key must not be cached.
    std::shared_ptr<const Value> insert(const Key& key, Value&& value, std::uint64_t bytes)
    {
        if (!fits(bytes))
        {
            if (rejected_.size() >= maxEntries_ * 4)
                rejected_.clear();
            rejected_[key] = bytes;
            return nullptr;
        }
        rejected_.erase(key);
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
        rejected_.clear();
        bytes_ = 0;
    }

private:
    struct Entry
    {
        std::shared_ptr<const Value> value;
        std::uint64_t bytes, used;
    };
    std::unordered_map<Key, Entry, Hash> map_;
    std::unordered_map<Key, std::uint64_t, Hash> rejected_; // key -> size refused for room
    std::size_t maxEntries_;
    std::uint64_t maxBytes_, bytes_ = 0, clock_ = 0;
};
// Lead 390, by Claude Sonnet 5.6: when every image is held and a new one finds no room
// (full), the slot keeps the last image it showed. Null only if it never had one.
template <class Value>
std::shared_ptr<const Value> keepLast(std::shared_ptr<const Value>& last, std::shared_ptr<const Value> image, bool full)
{
    if (image)
        last = image;
    else if (full)
        image = last;
    return image;
}
// REVIEW-2A finding 3: an optional blend pair (clouds). get(i, full) resolves side i. A side
// with no room and no last image turns the pair off and releases both sides; it never fails.
// False only when a side is missing or invalid.
template <class Value, class Get>
bool optionalPair(std::shared_ptr<const Value> (&last)[2], std::shared_ptr<const Value> (&out)[2], Get&& get, bool& off)
{
    off = false;
    for (int i = 0; i < 2; ++i)
    {
        bool full = false;
        auto image = get(i, full); // sets full before keepLast reads it
        out[i] = keepLast(last[i], std::move(image), full);
        if (out[i])
            continue;
        if (!full)
            return false;
        off = true;
        for (int side = 0; side < 2; ++side)
        {
            out[side].reset();
            last[side].reset();
        }
        return true;
    }
    return true;
}
} // namespace level_image_cache

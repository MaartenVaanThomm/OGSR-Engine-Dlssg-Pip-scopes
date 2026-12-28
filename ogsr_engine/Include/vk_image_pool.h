#pragma once
// Uploaded images kept for the life of a level, so that a view that returns does
// not upload them again. Portable: std only; an entry is whatever a shared_ptr
// holds. An entry only the pool references is safe to drop; one that a slot's
// image set also holds is never dropped, even over the cap.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace vk_image_pool {

inline constexpr std::uint64_t capBytes = 768ULL << 20;

template <class Key> struct Pool {
    struct Item {
        Key key;
        std::uint64_t bytes;
        std::shared_ptr<void> entry;
    };
    std::vector<Item> items; // least recently used first
    std::uint64_t bytes = 0, peakBytes = 0;
    std::size_t peakImages = 0, dropped = 0;

    std::shared_ptr<void> find(const Key& key) const {
        for (const Item& item : items)
            if (item.key == key)
                return item.entry;
        return {};
    }

    // Adds the entry, or makes it the most recently used.
    void use(const Key& key, std::uint64_t size, const std::shared_ptr<void>& entry) {
        const auto at = std::find_if(items.begin(), items.end(),
            [&](const Item& item) { return item.entry == entry; });
        if (at == items.end()) {
            items.push_back({key, size, entry});
            bytes += size;
        } else
            std::rotate(at, at + 1, items.end());
    }

    // Drops unheld entries, oldest first, until the pool fits. True when the
    // pool now holds more than it ever did.
    bool trim(std::uint64_t cap) {
        for (auto at = items.begin(); bytes > cap && at != items.end();) {
            if (at->entry.use_count() != 1) {
                ++at;
                continue;
            }
            bytes -= at->bytes;
            at = items.erase(at);
            ++dropped;
        }
        if (bytes <= peakBytes)
            return false;
        peakBytes = bytes;
        peakImages = items.size();
        return true;
    }
};

} // namespace vk_image_pool

#pragma once
// Least-recently-used store with an entry cap and a byte cap, std only, shared
// by the UI image cache (CPU) and the UI texture cache (GPU) (M4 A7). It drops
// only entries the caller calls free: an image a pending draw still holds, or a
// texture the current frame binds, stays. Claude Sonnet 5.6 (W2).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace level_ui_cache
{

template <typename Key, typename Value>
class Cache
{
public:
    Cache(std::size_t maxEntries, std::uint64_t maxBytes) : maxEntries_(maxEntries), maxBytes_(maxBytes) {}

    // The value, marked as used now. Null when the key is not stored.
    Value* find(const Key& key)
    {
        const auto it = map_.find(key);
        if (it == map_.end())
            return nullptr;
        it->second.used = ++clock_;
        return &it->second.value;
    }

    // Makes room for `entries` more entries and `bytes` more bytes, dropping
    // free entries, the longest unused first. False: what is not free leaves
    // no room.
    template <typename Free>
    bool reserve(std::size_t entries, std::uint64_t bytes, Free&& free)
    {
        if (entries > maxEntries_ || bytes > maxBytes_)
            return false;
        while (map_.size() > maxEntries_ - entries || bytes_ > maxBytes_ - bytes)
            if (!dropOldest(free))
                return false;
        return true;
    }

    // Drops the longest unused free entry. False: there is none.
    template <typename Free>
    bool dropOldest(Free&& free, Key* dropped = nullptr)
    {
        auto oldest = map_.end();
        for (auto it = map_.begin(); it != map_.end(); ++it)
            if ((oldest == map_.end() || it->second.used < oldest->second.used) &&
                free(std::as_const(it->second.value)))
                oldest = it;
        if (oldest == map_.end())
            return false;
        if (dropped)
            *dropped = oldest->first;
        drop(oldest);
        return true;
    }

    // After reserve(1, bytes, ...). An older value under the key is replaced.
    void insert(const Key& key, Value value, std::uint64_t bytes)
    {
        erase(key);
        map_.emplace(key, Entry{std::move(value), bytes, ++clock_});
        bytes_ += bytes;
    }

    bool erase(const Key& key)
    {
        const auto it = map_.find(key);
        if (it == map_.end())
            return false;
        drop(it);
        return true;
    }

    template <typename Pred>
    void eraseIf(Pred&& pred)
    {
        for (auto it = map_.begin(); it != map_.end();)
        {
            if (pred(std::as_const(it->second.value)))
            {
                bytes_ -= it->second.bytes;
                it = map_.erase(it);
            }
            else
                ++it;
        }
    }

    void clear()
    {
        map_.clear();
        bytes_ = 0;
    }
    std::size_t size() const noexcept { return map_.size(); }
    std::uint64_t bytes() const noexcept { return bytes_; }

private:
    struct Entry
    {
        Value value;
        std::uint64_t bytes;
        std::uint64_t used;
    };
    using Map = std::unordered_map<Key, Entry>;

    void drop(typename Map::iterator it)
    {
        bytes_ -= it->second.bytes;
        map_.erase(it);
    }

    Map map_;
    std::size_t maxEntries_;
    std::uint64_t maxBytes_;
    std::uint64_t bytes_ = 0;
    std::uint64_t clock_ = 0;
};

// Static UI images and movie snapshots under one budget (M4 A7). Only an image
// no draw holds leaves: snapshots first, the longest unused one first, so a
// movie that stopped playing does not keep its frame. One that was dropped
// while its texture still exists is reported by wasDropped, and the caller
// decodes the current frame again.
template <typename Image>
class Store
{
public:
    using Ptr = std::shared_ptr<const Image>;

    Store(std::size_t maxEntries, std::uint64_t maxBytes) :
        maxEntries_(maxEntries), maxBytes_(maxBytes), statics_(maxEntries, maxBytes), movies_(maxEntries, maxBytes)
    {}

    Ptr image(const std::string& name)
    {
        const Ptr* found = statics_.find(name);
        return found ? *found : nullptr;
    }
    Ptr movie(const std::string& name)
    {
        const Ptr* found = movies_.find(name);
        return found ? *found : nullptr;
    }

    bool addImage(const std::string& name, Ptr image, std::uint64_t bytes)
    {
        if (!room(1, bytes))
            return false;
        statics_.insert(name, std::move(image), bytes);
        return true;
    }

    // Stores or replaces the movie's snapshot. A replacement takes no new entry
    // and only its growth in bytes.
    bool setMovie(const std::string& name, Ptr image, std::uint64_t bytes)
    {
        const Ptr old = movie(name); // held, so room() cannot drop it
        const std::uint64_t oldBytes = old ? oldBytesOf(*old) : 0;
        if (!room(old ? 0u : 1u, bytes > oldBytes ? bytes - oldBytes : 0))
            return false;
        movies_.insert(name, std::move(image), bytes);
        dropped_.erase(name);
        return true;
    }

    bool wasDropped(const std::string& name) const { return dropped_.count(name) != 0; }

    // The movie texture is gone. Draws still holding the snapshot keep it.
    void releaseMovie(const std::string& name)
    {
        movies_.erase(name);
        dropped_.erase(name);
    }
    void eraseImage(const std::string& name) { statics_.erase(name); }
    void clear()
    {
        statics_.clear();
        movies_.clear();
        dropped_.clear();
    }

    std::size_t size() const noexcept { return statics_.size() + movies_.size(); }
    std::uint64_t bytes() const noexcept { return statics_.bytes() + movies_.bytes(); }

private:
    static std::uint64_t oldBytesOf(const Image& image) { return image.rgba.size(); }

    bool room(std::size_t entries, std::uint64_t add)
    {
        if (entries > maxEntries_ || add > maxBytes_)
            return false;
        const auto unheld = [](const Ptr& image) { return image.use_count() == 1; };
        while (size() > maxEntries_ - entries || bytes() > maxBytes_ - add)
        {
            std::string name;
            if (movies_.dropOldest(unheld, &name))
                dropped_.insert(std::move(name));
            else if (!statics_.dropOldest(unheld))
                return false;
        }
        return true;
    }

    std::size_t maxEntries_;
    std::uint64_t maxBytes_;
    Cache<std::string, Ptr> statics_;
    Cache<std::string, Ptr> movies_;
    std::unordered_set<std::string> dropped_;
};

// The logical texture name of a file written under the saves folder: relative
// to the root, lowercase, without ".dds". Empty when it is not under it.
template <typename String>
String saveImageName(const String& path, const String& root)
{
    const auto lower = [](char c) {
        if (c == '/')
            return '\\';
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    if (root.empty() || path.size() <= root.size())
        return {};
    for (std::size_t i = 0; i < root.size(); ++i)
        if (lower(path[i]) != lower(root[i]))
            return {};
    String out;
    for (std::size_t i = root.size(); i < path.size(); ++i)
        out.push_back(lower(path[i]));
    while (!out.empty() && out.front() == '\\')
        out.erase(out.begin());
    if (out.size() >= 4 && out.compare(out.size() - 4, 4, ".dds") == 0)
        out.resize(out.size() - 4);
    return out;
}

} // namespace level_ui_cache

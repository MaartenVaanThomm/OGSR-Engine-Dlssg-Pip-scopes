#pragma once
// Reuse of whole-mesh checks for published, immutable meshes (LEAD-DECISIONS
// item 131). Results are bound to the mesh's lifetime through weak_ptr and
// std::owner_less, never to a bare address: an expired entry keeps its control
// block alive, so a new mesh at the same address can never match it.
// Standard library only.
// Author: Claude Sonnet 5.6

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <tuple>

namespace level_mesh_check {

// Test flag (-level_live_full_mesh_check): repeat every check on every call.
inline std::atomic<bool> forceFull{ false };

template <class Mesh, class Result>
class Cache {
public:
    // check(mesh) runs once per mesh object.
    template <class Fn>
    Result result(const std::shared_ptr<const Mesh>& mesh, Fn check) {
        // A shared_ptr without an owner has no lifetime to bind to: owner_less
        // treats all of them as one key, so they are never remembered.
        if (forceFull.load(std::memory_order_relaxed) || mesh.use_count() == 0)
            return check(*mesh);
        const std::lock_guard<std::mutex> lock(mutex_);
        Entry& e = entry(mesh);
        if (!e.checked) {
            e.result = check(*mesh);
            e.checked = true;
        }
        return e.result;
    }

    // True when every index in [first, first + count) is below vertices. The
    // caller has already checked that the window fits the index buffer. Scanned
    // once per (mesh, first, count, vertices); only success is remembered.
    bool indicesBelow(const std::shared_ptr<const Mesh>& mesh, uint32_t first, uint32_t count, uint32_t vertices) {
        const auto scan = [&] {
            for (uint32_t i = 0; i < count; ++i) {
                if (static_cast<uint32_t>(mesh->ib[static_cast<std::size_t>(first) + i]) >= vertices)
                    return false;
            }
            return true;
        };
        if (forceFull.load(std::memory_order_relaxed) || mesh.use_count() == 0)
            return scan();
        const std::lock_guard<std::mutex> lock(mutex_);
        Entry& e = entry(mesh);
        const auto window = std::make_tuple(first, count, vertices);
        if (e.windows.count(window) != 0)
            return true;
        if (!scan())
            return false;
        if (e.windows.size() >= kMaxWindows)
            e.windows.clear();
        e.windows.insert(window);
        return true;
    }

    // For tests: meshes remembered, expired ones not yet pruned included.
    std::size_t size() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return entries_.size();
    }

    static constexpr std::size_t kMaxWindows = 4096;

private:

    struct Entry {
        const Mesh* mesh = nullptr; // guards against aliasing owners
        bool checked = false;
        Result result{};
        std::set<std::tuple<uint32_t, uint32_t, uint32_t>> windows;
    };

    Entry& entry(const std::shared_ptr<const Mesh>& mesh) {
        auto it = entries_.find(mesh);
        if (it == entries_.end()) {
            if (entries_.size() >= pruneAt_) {
                for (auto old = entries_.begin(); old != entries_.end();)
                    old = old->first.expired() ? entries_.erase(old) : std::next(old);
                pruneAt_ = entries_.size() < 32 ? 64 : entries_.size() * 2;
            }
            it = entries_.emplace(mesh, Entry{}).first;
            it->second.mesh = mesh.get();
        } else if (it->second.mesh != mesh.get()) {
            it->second = Entry{};
            it->second.mesh = mesh.get();
        }
        return it->second;
    }

    std::mutex mutex_;
    std::map<std::weak_ptr<const Mesh>, Entry, std::owner_less<>> entries_;
    std::size_t pruneAt_ = 64;
};

} // namespace level_mesh_check

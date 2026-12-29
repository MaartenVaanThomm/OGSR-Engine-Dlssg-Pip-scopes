#pragma once
// Bytecode of the 3DSS reticle pixel shaders R4 compiled from the installed gamedata
// (mods included). Filled by r4.cpp in native-only runs, read by the DX12 reticle pass.

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace level_reticle_r4ps {

struct Blob {
    std::vector<std::uint8_t> bytes;
    std::uint64_t hash = 0;
};

struct Registry {
    std::mutex lock;
    std::map<std::string, std::shared_ptr<const Blob>> shaders;
    std::uint32_t revision = 0;
};

inline Registry& registry() {
    static Registry r;
    return r;
}

inline std::shared_ptr<Blob> makeBlob(const void* data, std::size_t size) {
    auto blob = std::make_shared<Blob>();
    const auto* p = static_cast<const std::uint8_t*>(data);
    blob->bytes.assign(p, p + size);
    std::uint64_t h = 1469598103934665603ULL;
    for (std::uint8_t b : blob->bytes)
        h = (h ^ b) * 1099511628211ULL;
    blob->hash = h;
    return blob;
}

// name is the shader file name, e.g. "3dss_reticle_pso.ps".
inline void store(const char* name, const void* data, std::size_t size) {
    if (!name || !data || size == 0)
        return;
    auto blob = makeBlob(data, size);
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    r.shaders[name] = std::move(blob);
    ++r.revision;
}

inline std::shared_ptr<const Blob> find(const std::string& name) {
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    const auto it = r.shaders.find(name);
    return it == r.shaders.end() ? nullptr : it->second;
}

inline std::uint32_t revision() {
    Registry& r = registry();
    std::lock_guard<std::mutex> guard(r.lock);
    return r.revision;
}

} // namespace level_reticle_r4ps

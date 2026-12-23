// Vulkan implementation of Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "vk_level_backend.h"

#include <vector>

#include "../../Include/level_backend.h"
#include "../../Include/level_catalog.h"
#include "../../Include/level_surface.h"
#include "../../Include/vk_game_api.h"
#include "../../Include/vk_surface_draws.h"

extern ENGINE_API bool g_level_collect;

namespace
{
class VkLevelBackend final : public level_backend::Backend
{
    struct Set
    {
        std::vector<std::vector<uint8_t>> vertexBytes, indexBytes;
        std::vector<vk_game::VertexSource> vertices;
        std::vector<vk_game::IndexSource> indices;
    };
    Set sets[2];
    vk_frame::LevelBuffers buffers{};
    uint32_t generation = 0, textureCount = 0, textureUploaded = 0;
    // False while the module declines uploadLevel (V3a: drawing is left out).
    // The engine then keeps counts and strides for the frame check and makes no
    // texture or surface call, which would fail a renderer with no world.
    bool moduleHasLevel = false;

    void clear()
    {
        for (auto& set : sets)
            set = {};
        buffers = {};
        textureCount = textureUploaded = 0;
        moduleHasLevel = false;
    }

public:
    vk_frame::Resident resident() const
    {
        return {buffers.worldGeneration, textureCount, Device.dwWidth, Device.dwHeight, buffers.bytes ? &buffers : nullptr};
    }

    bool collecting() const override { return g_level_collect; }
    bool catalogUploads() const override { return g_level_collect; }

    bool levelBegin() override
    {
        clear();
        ++generation;
        return true;
    }

    bool levelBuffer(bool alternate, bool index, uint32_t id, const void* data, uint32_t bytes, uint64_t& verifiedHash) override
    {
        Set& set = sets[alternate];
        auto& list = index ? set.indexBytes : set.vertexBytes;
        if (id != list.size() || (bytes && !data) || (index && bytes % 2u))
            return false;
        const auto* begin = static_cast<const uint8_t*>(data);
        list.emplace_back(begin, begin + bytes);
        verifiedHash = level_catalog::Fnv1a64::hashBytes(list.back().data(), bytes);
        return true;
    }

    bool levelEnd() override
    {
        const auto& cat = level_catalog::instance();
        for (uint32_t s = 0; s < 2; ++s)
        {
            Set& set = sets[s];
            const auto& metas = s ? cat.alternateVBs : cat.normalVBs;
            if (metas.size() != set.vertexBytes.size())
                return false;
            for (size_t i = 0; i < metas.size(); ++i)
                set.vertices.push_back({set.vertexBytes[i].data(), metas[i].layout.vertexCount, metas[i].layout.stride});
            for (const auto& bytes : set.indexBytes)
                set.indices.push_back({reinterpret_cast<const uint16_t*>(bytes.data()), static_cast<uint32_t>(bytes.size() / 2u)});
            buffers.sets[s] = {set.vertices.data(), set.indices.data(), static_cast<uint32_t>(set.vertices.size()),
                static_cast<uint32_t>(set.indices.size())};
        }
        buffers.bytes = sizeof(buffers);
        buffers.worldGeneration = generation;
        if (!vk_game::api || !vk_game::api->uploadLevel)
            return false;
        moduleHasLevel = vk_game::api->uploadLevel(&buffers);
        Msg("R5VK collect level generation=%u vb=%u+%u ib=%u+%u module=%u", generation, buffers.sets[0].vbCount,
            buffers.sets[1].vbCount, buffers.sets[0].ibCount, buffers.sets[1].ibCount, moduleHasLevel ? 1u : 0u);
        // The module copies on upload and the frame check reads no data.
        for (auto& set : sets)
        {
            for (auto& source : set.vertices)
                source.data = nullptr;
            for (auto& source : set.indices)
                source.data = nullptr;
            set.vertexBytes = {};
            set.indexBytes = {};
        }
        return true;
    }

    bool levelUnload() override
    {
        const bool ok = !moduleHasLevel || (vk_game::api && vk_game::api->unloadWorld(generation));
        clear();
        return ok;
    }

    bool textureBegin(uint32_t count, const level_texture::Sampler& sampler) override
    {
        textureCount = count;
        textureUploaded = 0;
        return !moduleHasLevel || vk_game::api->textureBegin(generation, count, sampler.anisotropy, sampler.mipBias);
    }

    // verifiedHash stays 0 when nothing was uploaded.
    bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash) override
    {
        verifiedHash = 0;
        if (image.id >= textureCount)
            return false;
        if (moduleHasLevel && !vk_game::api->textureUpload(generation, image.id, image.width, image.height,
                static_cast<uint32_t>(image.format), image.mips.data(), static_cast<uint32_t>(image.mips.size()), &verifiedHash))
            return false;
        ++textureUploaded;
        return true;
    }

    bool textureEnd() override
    {
        if (textureUploaded != textureCount)
            return false;
        if (!moduleHasLevel)
            return true;
        if (!vk_game::api->textureEnd(generation))
            return false;
        const auto& bindings = level_surface::instance().materials;
        if (bindings.empty())
            return true;
        std::vector<uint32_t> uvOffsets;
        for (const auto& meta : level_catalog::instance().normalVBs)
            uvOffsets.push_back(vk_surface::canonicalTreeLayout(meta.layout) ? vk_game::treeLayout : vk_surface::canonicalUvOffset(meta.layout));
        return vk_game::api->surfaceBegin(generation, bindings.data(), static_cast<uint32_t>(bindings.size()),
            uvOffsets.data(), static_cast<uint32_t>(uvOffsets.size()));
    }

    // Packing and submitFrame arrive with the next V3a commit; refusing keeps an
    // armed run from passing by accident.
    void rejectInfo(const char** guard, int* ordinal, long* hr) override
    {
        *guard = "not_implemented";
        *ordinal = -1;
        *hr = 0;
    }
};

VkLevelBackend backend;
} // namespace

void VkInstallLevelBackend() { level_backend::select(backend); }
vk_frame::Resident VkLevelResident() { return backend.resident(); }

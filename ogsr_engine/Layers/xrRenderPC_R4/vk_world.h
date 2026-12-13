// Native level lifetime and N3 diagnostic camera. GPT-6.3 Astra (Codex).
#pragma once
#include "../../Include/vk_static_draws.h"
#include "../../xr_3da/vk_startup.h"

class VkLevelWorld
{
    uint32_t lastGeneration = 0;
    uint32_t resident = 0;
    level_reader::Level level;

    static bool readGeometry(const char* name, std::vector<uint8_t>& bytes)
    {
        IReader* reader = FS.r_open(fsgame::level, name);
        if (!reader)
            return false;
        const auto* data = static_cast<const uint8_t*>(reader->begin());
        if (data && reader->length())
            bytes.assign(data, data + reader->length());
        FS.r_close(reader);
        return !bytes.empty();
    }

    bool decode(IReader& stream, std::string& error)
    {
        const auto* data = static_cast<const uint8_t*>(stream.begin());
        std::vector<uint8_t> geom, geomx;
        if (!data || !readGeometry("level.geom", geom) || !readGeometry("level.geomx", geomx))
        {
            error = "missing packed geometry";
            return false;
        }
        // The engine has already consumed the header. Borrow the complete level
        // without moving its cursor or closing the caller's reader.
        return level_reader::decode({data, data + stream.length()}, geom, geomx, level, error);
    }

public:
    bool load(IReader& stream, const char* name)
    {
        std::string error;
        vk_static::Selection selected;
        if (resident || lastGeneration == UINT32_MAX || !name || strcmp(name, "l01_escape") != 0)
        {
            Msg("! R5VK world invalid load or no diagnostic camera for level");
            return false;
        }
        if (!decode(stream, error) || !level_reader::verify_retained(level, error) ||
            !vk_static::select(level, selected, error))
        {
            Msg("! R5VK world decode or selection failed: %s", error.c_str());
            return false;
        }
        Msg("R5VK world source geometry=%016llx materials=%016llx graph=%016llx retained=%llu warnings=%u",
            level.geometryHash, level.materialsHash, level.graphHash, level.retainedBytes, level.warnings);
        Msg("R5VK world selection visuals=%zu draws=%zu terrain=%u default=%u structural=%u unsupported=%u",
            level.visuals.size(), selected.draws.size(), selected.terrain, selected.buildings, selected.structural, selected.unsupported);
        if (!selected.terrain || !selected.buildings || selected.draws.empty())
            return false;

        std::vector<vk_game::VertexSource> vertices;
        std::vector<vk_game::IndexSource> indices;
        for (const auto& vb : level.normalVbs)
            vertices.push_back({vb.bytes.data(), vb.vertexCount, vb.stride});
        for (const auto& ib : level.normalIbs)
            indices.push_back({ib.indices.data(), ib.indexCount});
        const vk_game::WorldBuffers buffers{++lastGeneration, vertices.data(), static_cast<uint32_t>(vertices.size()),
            indices.data(), static_cast<uint32_t>(indices.size())};
        if (!vk_game::api->uploadWorld(&buffers))
            return false;
        resident = lastGeneration;

        // N0 preview PM play 50, sector 15. float32(view * projection)
        // computed with double accumulation. No captured draw or geometry input.
        static constexpr float outdoor[16] = {
            -0.138439476f, -0.335105538f, -0.961035848f, -0.960635602f,
            3.44971021e-08f, 1.45753598f, -0.227095470f, -0.227000892f,
            0.830379307f, -0.0558683090f, -0.160222307f, -0.160155579f,
            100.527771f, -35.6042480f, -169.634079f, -169.363434f};
        return vk_game::api->worldFrame(resident, outdoor, selected.draws.data(), static_cast<uint32_t>(selected.draws.size()));
    }

    void unload()
    {
        if (resident && (!vk_game::api || !vk_game::api->unloadWorld(resident)))
            vk_game::failed = true;
        resident = 0;
        level = {};
    }
};

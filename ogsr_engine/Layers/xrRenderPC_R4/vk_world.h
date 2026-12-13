// Native level lifetime and N3 diagnostic camera. GPT-6.3 Astra (Codex).
#pragma once
#include "../../Include/vk_static_draws.h"
#include "../../xr_3da/vk_startup.h"
#include "../../Include/cordon_camera.h"

class VkLevelWorld
{
    uint32_t lastGeneration = 0;
    uint32_t resident = 0;
    level_reader::Level level;
    std::vector<level_view::Draw> liveDraws;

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
        if (vk_game::live)
        {
            liveDraws = std::move(selected.draws);
            return true;
        }

        const auto& camera = cordon_camera::poses[vk_startup::options.pose];
        Msg("R5VK world camera pose=%s play=%u", camera.name, camera.play);
        float vp[16];
        std::memcpy(vp, camera.vp, sizeof(vp));
        if (vk_startup::options.omitDraw)
        {
            // Fixed independently by projection from the N0 camera and N1 geometry.
            constexpr uint32_t omitted = 2700;
            auto& draws = selected.draws;
            const auto it = std::find_if(draws.begin(), draws.end(),
                [](const level_view::Draw& draw) { return draw.visual == omitted; });
            if (it == draws.end()) return false;
            Msg("R5VK world injected omit visual=%u ordinal=%u", it->visual, it->ordinal);
            draws.erase(it);
            for (uint32_t i = 0; i < draws.size(); ++i)
                draws[i].ordinal = i;
        }
        else if (vk_startup::options.shiftTransform)
        {
            // Add 1/8 W to clip X, preserving identity, draw order and depth math.
            for (size_t i = 0; i < 16; i += 4) vp[i] += vp[i + 3] * 0.125f;
            Msg("R5VK world injected shift clipX=0.125W");
        }
        return vk_game::api->worldFrame(resident, vp, selected.draws.data(), static_cast<uint32_t>(selected.draws.size()));
    }

    bool frame()
    {
        return resident && vk_game::api && vk_game::api->worldFrame(resident, &Device.mFullTransform._11,
            liveDraws.data(), static_cast<uint32_t>(liveDraws.size()));
    }

    void unload()
    {
        if (resident && (!vk_game::api || !vk_game::api->unloadWorld(resident)))
            vk_game::failed = true;
        resident = 0;
        level = {};
        liveDraws = {};
    }
};

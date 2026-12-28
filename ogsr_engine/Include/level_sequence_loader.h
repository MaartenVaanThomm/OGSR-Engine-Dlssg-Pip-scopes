#pragma once
// Live collector batch and model cache. Author: GPT-6.3 Astra (gpt-6.3-astra).
#include "level_model_assets.h"
#include "level_surface.h"
#include <unordered_map>
#include <unordered_set>

namespace level_texture_loader {
// Prepare and begin the actual upload batch after ordinary and gloss IDs are final.
// Stage decoded frames until upload so a skipped DDS never leaves a hole in the batch.
// A raw DDS can itself have a logical sequence, so give raw frames their own ID space.
template<class ImagePtr, class Sequence, class Decode, class Begin>
bool beginBatch(bool collect, level_texture::Catalog& cat, level_surface::Catalog& surf,
    std::unordered_map<uint32_t, ImagePtr>& staged, Sequence sequence, Decode decode, Begin begin)
{
    std::unordered_map<std::string, uint32_t> raw;
    const auto prefix = surf.materials.size();
    for (uint32_t m = 1; collect && m < prefix; ++m) {
        const auto base = surf.materials[m].images[0];
        if (base >= cat.names.size())
            continue;
        auto seq = sequence(cat.names[base]);
        if (seq.frames.empty())
            continue;
        std::vector<uint32_t> ids;
        for (const auto& line : seq.frames) {
            const auto key = vk_ui_seq::textureName(line);
            if (!level_model_surface::validName(key))
                continue;
            auto found = raw.find(key);
            if (found == raw.end()) {
                auto frame = decode(key);
                if (!frame)
                    continue;
                const auto id = static_cast<uint32_t>(cat.names.size());
                staged.emplace(id, std::move(frame));
                cat.names.push_back(key);
                found = raw.emplace(key, id).first;
            }
            seq.frames[ids.size()] = line;
            ids.push_back(found->second);
        }
        if (ids.empty()) {
            // No usable surface. Prefer the still DDS, then R4's missing texture.
            auto still = decode(cat.names[base]);
            if (!still)
                still = decode("ed\\ed_not_existing_texture");
            if (still)
                staged[base] = std::move(still);
            continue;
        }
        seq.frames.resize(ids.size());
        if (level_surface_anim::add(surf.materials, surf.animated, m, base, seq, ids))
            staged[base] = staged.at(ids.front()); // logical base needs no separate DDS
    }
    return begin(static_cast<uint32_t>(cat.names.size()));
}
}

namespace level_model_images {
using ImagePtr = std::shared_ptr<const level_model_surface::Image>;
struct State {
    std::unordered_map<std::string, ImagePtr> cache;
    std::unordered_map<std::string, ImagePtr> placeholders;
    std::unordered_set<std::string> fallback;
    std::uint64_t bytes = 0;
    std::size_t frames = 0;
    std::size_t count() const { return cache.size() + frames; }
};

// Raw lookups are private to this attempt, including placeholder results. Move the
// decoded pixels straight into the tagged image. Only the logical wrapper copies pixels.
template<class Decode, class Warn>
ImagePtr resolveSequence(State& s, const std::string& key, const vk_ui_seq::Sequence& seq, Decode decode, Warn warn)
{
    using namespace level_model_surface;
    const auto fallback = [&](const char* reason) -> ImagePtr {
        if (s.fallback.insert(key).second)
            warn(reason);
        return {};
    };
    auto anim = std::make_shared<Animation>();
    anim->sequence.msPerFrame = seq.msPerFrame;
    anim->sequence.cycled = seq.cycled;
    std::unordered_map<std::string, ImagePtr> raw;
    std::uint64_t bytes = 0;
    for (const auto& line : seq.frames) {
        const auto name = vk_ui_seq::textureName(line);
        if (name.size() + kSequenceMark.size() + key.size() > detail::kMaxNameBytes)
            return fallback("tag_length");
        if (!validName(name))
            continue;
        auto found = raw.find(name);
        if (found == raw.end()) {
            auto frame = std::make_shared<Image>();
            if (!decode(name, *frame))
                continue;
            frame->name = name + std::string(kSequenceMark) + key;
            bytes += frame->bytes.size();
            if (raw.empty())
                bytes += frame->bytes.size(); // wrapper
            if (s.count() + raw.size() + 2 > maxImages || s.bytes + bytes > maxTextureBytes)
                return fallback("cache_limit");
            found = raw.emplace(name, std::move(frame)).first;
        }
        anim->sequence.frames.push_back(line);
        anim->images.push_back(found->second);
    }
    if (anim->images.empty())
        return {};
    auto base = std::make_shared<Image>(*anim->images.front());
    base->name = key;
    base->animation = std::move(anim);
    s.cache.emplace(key, base);
    s.bytes += bytes;
    s.frames += raw.size();
    return base;
}

// Only logical requests consult either persistent map. A capacity or tagging
// refusal falls through to exactly the same still loader as a non-sequence.
template<class Read, class Decode, class Warn, class Still>
ImagePtr resolveLogical(State& s, const std::string& key, Read read, Decode decode, Warn warn, Still still)
{
    if (const auto cached = s.cache.find(key); cached != s.cache.end())
        return cached->second;
    if (const auto cached = s.placeholders.find(key); cached != s.placeholders.end())
        return cached->second;
    if (!s.fallback.count(key)) {
        const auto seq = read(key);
        if (!seq.frames.empty()) {
            if (auto result = resolveSequence(s, key, seq, decode, warn))
                return result;
        }
    }
    return still();
}
}

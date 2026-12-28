#pragma once
// R4 creates every model of [prefetch_visuals_<game type>] at game start without
// shader_option_hud_loading, so a HUD model on that list (weapon *_hud models,
// with the hand parts inside them) keeps the ordinary material when player_hud
// asks for it later. The Vulkan route skips the prefetch and applies the same
// rule when such a model is first loaded. Portable: std only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cctype>
#include <string_view>

namespace vk_prefetch_hud {

// The model pool's name form: lower case, no extension.
inline std::string_view stem(std::string_view name) {
    const std::size_t dot = name.find_last_of("./\\");
    return dot != std::string_view::npos && name[dot] == '.' ? name.substr(0, dot) : name;
}

inline bool sameModel(std::string_view a, std::string_view b) {
    a = stem(a);
    b = stem(b);
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// True when the load that is about to run must clear the HUD flag. keys is the
// prefetch section as the engine reads it (parents already merged); name(key)
// gives a key's model name.
template <class Keys, class Name>
bool loadWithoutHudFlag(bool vulkan, bool prefetch, bool hudLoading, const Keys& keys, Name name,
    std::string_view model) {
    if (!vulkan || !prefetch || !hudLoading)
        return false;
    for (const auto& key : keys)
        if (sameModel(name(key), model))
            return true;
    return false;
}

} // namespace vk_prefetch_hud

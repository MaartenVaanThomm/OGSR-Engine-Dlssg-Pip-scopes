#pragma once
// Author: GPT-6.3 Astra (gpt-6.3-astra).
#include "../../Include/level_sequence_loader.h"
#include "../../Include/level_texture_choice.h"

namespace level_sequence_files {
inline vk_ui_seq::Sequence read(const std::string& key)
{
    string_path path{};
    vk_ui_seq::Sequence seq;
    if (vk_ui_seq::usesSequence([&](const char* ext) {
            return !!FS.exist(path, "$game_textures$", key.c_str(), ext);
        })) {
        if (IReader* reader = FS.r_open(path)) {
            vk_ui_seq::parse({static_cast<const char*>(reader->pointer()), static_cast<size_t>(reader->length())}, seq);
            FS.r_close(reader);
        }
    }
    return seq;
}

inline level_texture_choice::Choice locate(const std::string& key, string_path& path, bool raw)
{
    using namespace level_texture_choice;
    return choose(key, [&](Root root, const char* ext) {
        const char* folder = root == Root::Level ? "$level$" : root == Root::Saves ? "$game_saves$" : "$game_textures$";
        return !!FS.exist(path, folder, key.c_str(), ext);
    }, raw);
}

inline bool framePath(const std::string& key, string_path& path)
{
    using namespace level_texture_choice;
    auto choice = locate(key, path, true);
    if (choice.source == Source::Placeholder)
        choice = locate(choice.placeholder, path, true);
    return choice.source == Source::File;
}
}

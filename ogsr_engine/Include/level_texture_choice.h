#pragma once
// Which file a model or frame texture name loads, as CRender::texture_load decides it
// (dx10Texture.cpp:25-39). Std only: level_model_images::resolve asks it, and
// tests/test_level_texture_choice.cpp tests it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <string>

namespace level_texture_choice
{
enum class Root { Level, Saves, Textures };
enum class Source
{
    File,              // the .dds found by the last successful exists()
    NotDds,            // a "$" name, or a video or sequence R4 plays instead
    Placeholder,       // load `placeholder` in its place
    PlaceholderMissing // the name is the placeholder itself and has no file
};
struct Choice
{
    Source source;
    const char* placeholder = nullptr;
};

// exists(root, extension) says whether the name has such a file. The call order is
// R4's and matters: the caller opens the path of the last successful call.
template <class Exists>
Choice choose(const std::string& key, Exists&& exists, bool rawFrame = false)
{
    // A "_bump" name absent from $game_textures$, wherever else it may be, takes the
    // dummy bump; any other name absent from all three roots the missing texture.
    const bool bump = key.find("_bump") != std::string::npos;
    const bool found = bump ? exists(Root::Textures, ".dds") : false;
    if (!(bump && !found) &&
        (exists(Root::Level, ".dds") || exists(Root::Saves, ".dds") || exists(Root::Textures, ".dds")))
        return {Source::File};
    if (!rawFrame && (key[0] == '$' || exists(Root::Textures, ".ogm") || exists(Root::Textures, ".avi") ||
        exists(Root::Textures, ".seq")))
        return {Source::NotDds};
    const char* placeholder = !bump ? "ed\\ed_not_existing_texture"
        : key.find("_bump#") != std::string::npos ? "ed\\ed_dummy_bump#" : "ed\\ed_dummy_bump";
    if (key == placeholder)
        return {Source::PlaceholderMissing};
    return {Source::Placeholder, placeholder};
}
} // namespace level_texture_choice

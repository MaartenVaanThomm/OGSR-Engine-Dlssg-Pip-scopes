#pragma once
// Animated UI textures (.seq) for the native Vulkan UI: file format and frame choice, as R4 reads
// and picks them (CTexture::Load and CTexture::apply_seq, dx10SH_Texture.cpp). Standard library
// only, covered by tests/test_vk_ui_seq.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace vk_ui_seq
{
struct Sequence
{
    bool cycled = false; // first line "cycled": play forward, then backward
    uint32_t msPerFrame = 0;
    std::vector<std::string> frames; // texture names as written, trimmed
};

// Optional "cycled" line, a frames-per-second line, then one texture name per line.
// False for no usable rate (R4 would divide by zero) or no frames.
inline bool parse(std::string_view text, Sequence& out)
{
    out = {};
    size_t pos = 0;
    const auto line = [&]() {
        const size_t begin = pos;
        while (pos < text.size() && text[pos] != '\r' && text[pos] != '\n')
            ++pos;
        const auto result = text.substr(begin, pos - begin);
        while (pos < text.size() && (text[pos] == '\r' || text[pos] == '\n'))
            ++pos;
        return std::string{result};
    };

    std::string value = line();
    if (value.size() == 6)
    {
        std::string lower = value;
        for (char& c : lower)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        if (lower == "cycled")
        {
            out.cycled = true;
            value = line();
        }
    }
    const int fps = std::atoi(value.c_str());
    if (fps <= 0 || fps > 1000)
        return false;
    out.msPerFrame = 1000u / static_cast<uint32_t>(fps);

    while (pos < text.size())
    {
        const std::string name = line();
        size_t first = 0;
        size_t last = name.size();
        while (first < last && static_cast<unsigned char>(name[first]) <= ' ')
            ++first;
        while (last > first && static_cast<unsigned char>(name[last - 1]) <= ' ')
            --last;
        if (first < last)
            out.frames.push_back(name.substr(first, last - first));
    }
    return !out.frames.empty();
}

// Whether CTexture::Load takes the .seq route: it tries .ogm, .avi, .seq and only then .dds, the
// first three in $game_textures$ only. exists(extension) answers for that folder.
template <class Exists>
bool usesSequence(Exists&& exists)
{
    return !exists(".ogm") && !exists(".avi") && exists(".seq");
}

// A frame line as a texture name: R4 drops the extension the line may carry (vanilla writes
// .tga) and file names are case-blind.
inline std::string textureName(std::string_view frame)
{
    std::string name{frame};
    for (char& c : name)
        c = c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    for (const char* extension : {".tga", ".dds", ".bmp", ".ogm"})
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, extension) == 0)
        {
            name.resize(name.size() - 4);
            break;
        }
    return name;
}

// The frame R4 binds at this Device.dwTimeContinual. Only for a successfully parsed sequence.
inline size_t frameIndex(const Sequence& sequence, uint32_t timeMs)
{
    const uint32_t frame = timeMs / sequence.msPerFrame;
    const uint32_t count = static_cast<uint32_t>(sequence.frames.size());
    if (!sequence.cycled)
        return frame % count;
    const uint32_t id = frame % (count * 2);
    return id >= count ? (count - 1) - (id % count) : id;
}
} // namespace vk_ui_seq

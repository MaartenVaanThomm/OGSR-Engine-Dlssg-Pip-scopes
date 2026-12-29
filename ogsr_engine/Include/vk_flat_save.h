#pragma once
// N6.4 console save thumbnail: portable state for the opt-in -vk_live + -level_ui path.
// Standard library only: no engine, Windows, DirectXTex or Vulkan types, so the rules
// below are covered by tests/test_vk_flat_save.cpp without a build of the engine.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
//
// A genuine console `save` ends in CMainMenu::OnFrame calling Render->Screenshot(
// SM_FOR_GAMESAVE, <absolute $game_saves$ path ending .dds>). The native Vulkan
// renderer cannot read its own swapchain from that call, so the bridge queues the
// name (Queue) and consumes it exactly once on the next game world frame, where the
// flat UI readback (the existing ABI 11 sample path, after the UI, before any test
// label) provides the pixels.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vk_flat_save
{
constexpr uint32_t kMaxExtent = 16384u; // same bound as level_ui::validate
constexpr size_t kMaxPath = 519;        // engine string_path is 520 bytes including the nul

// The UI cache owns one reference. Existing draws keep theirs until retirement.
// Only account for the immutable image stored under this normalized slot name.
template <typename Cache>
void forgetPreview(Cache& images, uint64_t& bytes, const std::string& slot)
{
    const auto it = images.find(slot);
    if (it == images.end())
        return;
    bytes -= it->second->rgba.size();
    images.erase(it);
}

// The requested file name from FS.update_path("$game_saves$", ...) + ".dds": a drive absolute
// or UNC path, printable, no wildcard or stream syntax and no parent-directory component.
// Anything else is rejected rather than normalised, because the bridge creates exactly this
// file and nothing else.
inline bool validPath(const std::string& path)
{
    if (path.empty() || path.size() > kMaxPath)
        return false;
    for (const char c : path)
    {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20u || u == 0x7Fu)
            return false;
        if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
            return false;
    }
    const auto separator = [](char c) { return c == '\\' || c == '/'; };
    const auto alpha = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    const bool drive = path.size() >= 4 && alpha(path[0]) && path[1] == ':' && separator(path[2]);
    const bool unc = path.size() >= 5 && path[0] == '\\' && path[1] == '\\' && path[2] != '\\' && path[2] != '?' &&
        path[2] != '.';
    if (!drive && !unc)
        return false;
    // The only colon allowed is the drive letter one (rejects alternate data streams).
    for (size_t i = 0; i < path.size(); ++i)
    {
        if (path[i] == ':' && !(drive && i == 1))
            return false;
    }
    // ".dds" extension on a non-empty base name.
    if (path.size() < 5 || separator(path[path.size() - 5]))
        return false;
    const char* ext = path.c_str() + path.size() - 4;
    if (ext[0] != '.' || (ext[1] != 'd' && ext[1] != 'D') || (ext[2] != 'd' && ext[2] != 'D') ||
        (ext[3] != 's' && ext[3] != 'S'))
        return false;
    // No ".." component.
    size_t start = 0;
    while (start <= path.size())
    {
        size_t end = start;
        while (end < path.size() && !separator(path[end]))
            ++end;
        if (end - start == 2 && path[start] == '.' && path[start + 1] == '.')
            return false;
        start = end + 1;
    }
    return true;
}

enum class Request
{
    Queued,
    Duplicate, // one request is already pending
    Invalid    // the name failed validPath
};

// One pending save at a time. take() hands the name out exactly once.
class Queue
{
public:
    Request request(const char* name)
    {
        if (has_)
            return Request::Duplicate;
        if (!name || !validPath(name))
            return Request::Invalid;
        name_ = name;
        has_ = true;
        ++requested_;
        return Request::Queued;
    }
    bool pending() const { return has_; }
    bool take(std::string& out)
    {
        if (!has_)
            return false;
        out = std::move(name_);
        name_.clear();
        has_ = false;
        ++consumed_;
        return true;
    }
    uint32_t requested() const { return requested_; }
    uint32_t consumed() const { return consumed_; }

private:
    std::string name_;
    bool has_ = false;
    uint32_t requested_ = 0;
    uint32_t consumed_ = 0;
};

// Full RGBA8 byte count of a validated original extent; false outside 1..16384 per axis.
inline bool sourceBytes(uint32_t width, uint32_t height, size_t& bytes)
{
    bytes = 0;
    if (width == 0u || width > kMaxExtent || height == 0u || height > kMaxExtent)
        return false;
    bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    return true;
}

// The thumbnail copy used for the DDS only: identical bytes except alpha forced to 0xFF
// (a game-save picture must never be see-through). The archived source stays untouched.
inline void opaqueCopy(const uint8_t* rgba, size_t bytes, std::vector<uint8_t>& out)
{
    out.assign(rgba, rgba + bytes);
    for (size_t i = 3; i < bytes; i += 4)
        out[i] = 0xFFu;
}

// File name of the private source archive under OGSR_VK_OUTPUT\thumbnail\.
inline std::string archiveFile(uint32_t deviceFrame)
{
    return "d" + std::to_string(deviceFrame) + ".rgba";
}
} // namespace vk_flat_save

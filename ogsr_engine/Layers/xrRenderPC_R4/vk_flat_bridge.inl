// N6.3 flat UI bridge definitions by Gemini 4 Hydrogen (Medium), December 2026.
// Included ONCE at the end of r4.cpp after stdafx.h, HW and Device are visible.

#include "vk_flat_bridge.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../Include/level_ui.h"
#include "../../Include/vk_game_api.h"
#include "../../xr_3da/vk_startup.h"
#include "level_ui_images.h"
#include "level_ui_tap.h"
#include "r4_ui.h"

namespace vk_flat_detail
{
constexpr uint32_t kDefaultSamples[] = {300u, 398u, 399u};
constexpr uint32_t kExitMenuSamples[] = {300u, 398u, 399u, 400u, 405u};
constexpr uint32_t kInventorySamples[] = {398u, 405u, 420u, 435u, 450u};
constexpr uint32_t kMaxSamples = 5u;

struct State
{
    std::atomic<bool> failed{false};
    std::atomic<bool> open{false};
    std::atomic<bool> shutDown{false};
    bool menuFrame = false;
    bool hasLastDev = false;
    bool rootReady = false;
    uint32_t openDev = 0;
    uint32_t openWidth = 0;
    uint32_t openHeight = 0;
    uint32_t lastOpenedDev = 0;
    uint32_t archivedCount = 0;
    bool archived[kMaxSamples]{};
    std::wstring worldRoot;
    std::wstring flatRoot;
    std::wstring imagesRoot;
    std::vector<level_ui::Draw> draws;
};

inline State& state()
{
    static State s;
    return s;
}

inline int selectedIndex(uint32_t dev)
{
    if (!vk_startup::options.flat)
        return -1;

    const uint32_t* list = kDefaultSamples;
    uint32_t count = static_cast<uint32_t>(std::size(kDefaultSamples));
    if (vk_startup::options.flatExitMenu)
    {
        list = kExitMenuSamples;
        count = static_cast<uint32_t>(std::size(kExitMenuSamples));
    }
    else if (vk_startup::options.flatInventory)
    {
        list = kInventorySamples;
        count = static_cast<uint32_t>(std::size(kInventorySamples));
    }

    for (uint32_t i = 0; i < count; ++i)
    {
        if (list[i] == dev)
            return static_cast<int>(i);
    }
    return -1;
}

inline uint32_t selectedCount()
{
    if (!vk_startup::options.flat)
        return 0u;
    if (vk_startup::options.flatExitMenu)
        return static_cast<uint32_t>(std::size(kExitMenuSamples));
    if (vk_startup::options.flatInventory)
        return static_cast<uint32_t>(std::size(kInventorySamples));
    return static_cast<uint32_t>(std::size(kDefaultSamples));
}

inline void fail(const char* token)
{
    if (!vk_startup::options.flat)
        return;

    State& s = state();
    if (s.failed.exchange(true, std::memory_order_acq_rel))
        return;

    s.open.store(false, std::memory_order_release);
    s.draws.clear();
    s.menuFrame = false;
    s.openDev = 0;
    s.openWidth = 0;
    s.openHeight = 0;

    Msg("LEVELUI error %s", token ? token : "unknown");
    if (vk_game::selected)
        vk_game::failed = true;
    if (Engine.Event.Peek("KERNEL:quit") == FALSE)
        Engine.Event.Defer("KERNEL:quit");
}

inline void beginCapture(bool menu)
{
    if (!vk_startup::options.flat)
        return;

    State& s = state();
    if (s.failed.load(std::memory_order_acquire))
        return;
    if (s.open.load(std::memory_order_acquire))
    {
        fail("nested_ui_begin");
        return;
    }

    const uint32_t dev = Device.dwFrame;
    const uint32_t w = Device.dwWidth;
    const uint32_t h = Device.dwHeight;
    if (dev == 0u)
    {
        fail("invalid_device_frame");
        return;
    }
    if (w == 0u || h == 0u)
    {
        fail("invalid_extent");
        return;
    }
    if (s.hasLastDev)
    {
        if (dev == s.lastOpenedDev)
        {
            fail("repeated_device_frame");
            return;
        }
        if (dev < s.lastOpenedDev)
        {
            fail("stale_device_frame");
            return;
        }
    }

    s.draws.clear();
    s.menuFrame = menu;
    s.openDev = dev;
    s.openWidth = w;
    s.openHeight = h;
    s.lastOpenedDev = dev;
    s.hasLastDev = true;
    s.open.store(true, std::memory_order_release);
}

inline bool ensureWorldRoot()
{
    State& s = state();
    if (!s.worldRoot.empty())
        return true;

    wchar_t buf[32768]{};
    const DWORD len = GetEnvironmentVariableW(L"OGSR_VK_OUTPUT", buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf))
    {
        fail("missing_output_dir");
        return false;
    }

    std::wstring root(buf, len);
    while (root.size() > 3 && (root.back() == L'\\' || root.back() == L'/'))
        root.pop_back();

    const DWORD attrs = GetFileAttributesW(root.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
    {
        fail("invalid_output_dir");
        return false;
    }

    s.worldRoot = std::move(root);
    return true;
}

inline bool ensureFlatRoot()
{
    State& s = state();
    if (s.rootReady)
        return true;
    if (!ensureWorldRoot())
        return false;

    const std::wstring flat = s.worldRoot + L"\\flat";
    if (!CreateDirectoryW(flat.c_str(), nullptr))
    {
        fail("flat_dir_create_failed");
        return false;
    }

    const std::wstring images = flat + L"\\images";
    if (!CreateDirectoryW(images.c_str(), nullptr))
    {
        fail("flat_images_create_failed");
        return false;
    }

    s.flatRoot = flat;
    s.imagesRoot = images;
    s.rootReady = true;
    return true;
}

inline bool writeFileExclusive(const std::wstring& path, const void* data, size_t size)
{
    HANDLE h = CreateFileW(
        path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;

    const uint8_t* ptr = static_cast<const uint8_t*>(data);
    size_t remaining = size;
    bool ok = true;
    while (remaining > 0)
    {
        const DWORD chunk = remaining > 0x40000000u ? 0x40000000u : static_cast<DWORD>(remaining);
        DWORD written = 0;
        if (!WriteFile(h, ptr, chunk, &written, nullptr) || written != chunk)
        {
            ok = false;
            break;
        }
        ptr += written;
        remaining -= written;
    }

    CloseHandle(h);
    return ok;
}

inline bool readExactFile(const std::wstring& path, size_t expectedBytes, std::vector<uint8_t>& out)
{
    HANDLE h = CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(h, &fileSize) || fileSize.QuadPart != static_cast<LONGLONG>(expectedBytes))
    {
        CloseHandle(h);
        return false;
    }

    out.resize(expectedBytes);
    uint8_t* ptr = out.data();
    size_t remaining = expectedBytes;
    bool ok = true;
    while (remaining > 0)
    {
        const DWORD chunk = remaining > 0x40000000u ? 0x40000000u : static_cast<DWORD>(remaining);
        DWORD got = 0;
        if (!ReadFile(h, ptr, chunk, &got, nullptr) || got != chunk)
        {
            ok = false;
            break;
        }
        ptr += got;
        remaining -= got;
    }

    CloseHandle(h);
    return ok;
}

inline std::wstring hashHex16(uint64_t hash)
{
    char buf[17]{};
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
    return std::wstring(buf, buf + 16);
}

inline bool recordImage(const std::wstring& path, const level_ui::Image& image)
{
    HANDLE h = CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER size{};
        bool same = GetFileSizeEx(h, &size) != 0 &&
            size.QuadPart == static_cast<LONGLONG>(image.rgba.size());
        if (same && !image.rgba.empty())
        {
            std::vector<uint8_t> disk(image.rgba.size());
            uint8_t* ptr = disk.data();
            size_t remaining = disk.size();
            while (remaining > 0)
            {
                const DWORD chunk = remaining > 0x40000000u ? 0x40000000u : static_cast<DWORD>(remaining);
                DWORD got = 0;
                if (!ReadFile(h, ptr, chunk, &got, nullptr) || got != chunk)
                {
                    same = false;
                    break;
                }
                ptr += got;
                remaining -= got;
            }
            if (same)
                same = std::memcmp(disk.data(), image.rgba.data(), disk.size()) == 0;
        }
        CloseHandle(h);
        if (!same)
        {
            fail("image_hash_collision");
            return false;
        }
        return true;
    }

    if (GetLastError() != ERROR_FILE_NOT_FOUND)
    {
        fail("image_open_failed");
        return false;
    }

    if (!writeFileExclusive(path, image.rgba.data(), image.rgba.size()))
    {
        fail("output_write_failed");
        return false;
    }
    return true;
}

inline bool archiveSample(
    const level_ui::Frame& frame,
    const std::vector<uint8_t>& before,
    const std::vector<uint8_t>& after)
{
    State& s = state();
    const int idx = selectedIndex(frame.deviceFrame);
    if (idx < 0)
    {
        fail("present_unselected_sample");
        return false;
    }
    if (s.archived[idx])
    {
        fail("duplicate_ui_sample");
        return false;
    }
    if (!ensureFlatRoot())
        return false;

    const std::wstring dir = s.flatRoot + L"\\d" + std::to_wstring(frame.deviceFrame);
    if (!CreateDirectoryW(dir.c_str(), nullptr))
    {
        fail("output_create_failed");
        return false;
    }

    const std::vector<uint32_t> receipt = level_ui::receipt(frame);
    if (!writeFileExclusive(dir + L"\\draws.bin", receipt.data(), receipt.size() * sizeof(uint32_t)))
    {
        fail("output_write_failed");
        return false;
    }
    if (!writeFileExclusive(dir + L"\\before.raw", before.data(), before.size()))
    {
        fail("output_write_failed");
        return false;
    }
    if (!writeFileExclusive(dir + L"\\after.raw", after.data(), after.size()))
    {
        fail("output_write_failed");
        return false;
    }

    for (const level_ui::Draw& d : frame.draws)
    {
        if (!d.image)
            continue;
        if (!recordImage(s.imagesRoot + L"\\" + hashHex16(d.image->hash) + L".rgba", *d.image))
            return false;
    }

    s.archived[idx] = true;
    ++s.archivedCount;
    return true;
}
} // namespace vk_flat_detail

namespace level_ui_tap
{
bool collecting()
{
    if (!vk_startup::options.flat)
        return false;
    const vk_flat_detail::State& s = vk_flat_detail::state();
    return !s.failed.load(std::memory_order_acquire) && s.open.load(std::memory_order_acquire);
}

void fail(const char* token)
{
    vk_flat_detail::fail(token);
}

void submit(level_ui::Draw&& draw)
{
    if (!vk_startup::options.flat)
        return;
    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.failed.load(std::memory_order_acquire))
        return;
    if (!s.open.load(std::memory_order_acquire))
    {
        vk_flat_detail::fail("stray_ui_submit");
        return;
    }
    if (Device.dwFrame != s.openDev)
    {
        vk_flat_detail::fail("device_frame_changed");
        return;
    }
    s.draws.push_back(std::move(draw));
}

void game()
{
    vk_flat_detail::beginCapture(false);
}

void menu()
{
    vk_flat_detail::beginCapture(true);
}

bool exitMenu()
{
    if (!vk_startup::options.flat || !vk_startup::options.flatExitMenu)
        return false;
    return !vk_flat_detail::state().failed.load(std::memory_order_acquire);
}
} // namespace level_ui_tap

namespace vk_flat
{
bool enabled()
{
    return vk_startup::options.flat;
}

bool menuOpen()
{
    if (!vk_startup::options.flat)
        return false;
    const vk_flat_detail::State& s = vk_flat_detail::state();
    return !s.failed.load(std::memory_order_acquire) &&
        s.open.load(std::memory_order_acquire) &&
        s.menuFrame;
}

bool selected(uint32_t dev)
{
    if (!vk_startup::options.flat)
        return false;
    if (vk_flat_detail::state().failed.load(std::memory_order_acquire))
        return false;
    return vk_flat_detail::selectedIndex(dev) >= 0;
}

bool submitNative(const vk_game::FlatScene* scene)
{
    if (!vk_startup::options.flat)
        return true;

    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.failed.load(std::memory_order_acquire))
    {
        s.open.store(false, std::memory_order_release);
        s.draws.clear();
        return false;
    }
    if (!s.open.load(std::memory_order_acquire))
    {
        vk_flat_detail::fail("missing_ui_begin");
        return false;
    }

    s.open.store(false, std::memory_order_release);
    std::vector<level_ui::Draw> draws = std::move(s.draws);
    s.draws.clear();

    if (s.menuFrame && scene != nullptr)
    {
        vk_flat_detail::fail("menu_unexpected_scene");
        return false;
    }
    if (!s.menuFrame && scene == nullptr)
    {
        vk_flat_detail::fail("game_missing_scene");
        return false;
    }
    if (Device.dwFrame != s.openDev || Device.dwWidth != s.openWidth || Device.dwHeight != s.openHeight)
    {
        vk_flat_detail::fail("device_frame_changed");
        return false;
    }

    level_ui::Frame frame{};
    frame.deviceFrame = s.openDev;
    frame.width = s.openWidth;
    frame.height = s.openHeight;
    frame.menu = s.menuFrame;
    frame.sample = selected(s.openDev);
    frame.draws = std::move(draws);

    if (!level_ui::validate(frame))
    {
        vk_flat_detail::fail("frame_validate_failed");
        return false;
    }
    const uint64_t expectedDigest = level_ui::digest(frame);

    if (!vk_game::api || !vk_game::api->flatFrame)
    {
        vk_flat_detail::fail("missing_flat_api");
        return false;
    }

    std::vector<vk_game::FlatImage> flatImages;
    flatImages.reserve(frame.draws.size());
    std::unordered_map<const level_ui::Image*, uint32_t> imageIndices;
    imageIndices.reserve(frame.draws.size());

    std::vector<vk_game::FlatDraw> flatDraws;
    flatDraws.reserve(frame.draws.size());

    for (const level_ui::Draw& d : frame.draws)
    {
        vk_game::FlatDraw fd{};
        fd.role = static_cast<uint32_t>(d.role);
        fd.shadow = d.shadow;
        fd.clip[0] = d.clip[0];
        fd.clip[1] = d.clip[1];
        fd.clip[2] = d.clip[2];
        fd.clip[3] = d.clip[3];
        fd.name = d.name.empty() ? nullptr : d.name.data();
        fd.nameBytes = static_cast<uint32_t>(d.name.size());
        if (d.image)
        {
            const auto it = imageIndices.find(d.image.get());
            uint32_t idx = 0;
            if (it != imageIndices.end())
            {
                idx = it->second;
            }
            else
            {
                vk_game::FlatImage fi{};
                fi.width = d.image->width;
                fi.height = d.image->height;
                fi.hash = d.image->hash;
                fi.rgba = d.image->rgba.data();
                fi.bytes = static_cast<uint32_t>(d.image->rgba.size());
                idx = static_cast<uint32_t>(flatImages.size());
                flatImages.push_back(fi);
                imageIndices.emplace(d.image.get(), idx);
            }
            fd.image = &flatImages[idx];
        }
        fd.vertices = d.vertices.empty() ? nullptr : d.vertices.data();
        fd.vertexCount = static_cast<uint32_t>(d.vertices.size());
        flatDraws.push_back(fd);
    }

    vk_game::FlatFrame flatFrame{};
    flatFrame.deviceFrame = frame.deviceFrame;
    flatFrame.width = frame.width;
    flatFrame.height = frame.height;
    flatFrame.menu = frame.menu;
    flatFrame.sample = frame.sample;
    flatFrame.draws = flatDraws.empty() ? nullptr : flatDraws.data();
    flatFrame.count = static_cast<uint32_t>(flatDraws.size());

    std::vector<uint8_t> before;
    std::vector<uint8_t> after;
    vk_game::FlatResult result{};
    if (frame.sample)
    {
        const size_t pixelBytes = static_cast<size_t>(frame.width) * frame.height * 4u;
        before.resize(pixelBytes);
        after.resize(pixelBytes);
        result.before = before.data();
        result.after = after.data();
        result.bytes = static_cast<uint32_t>(pixelBytes);
    }

    if (!vk_game::api->flatFrame(scene, &flatFrame, &result))
    {
        vk_flat_detail::fail("flat_frame_failed");
        return false;
    }

    if (result.issued != static_cast<uint32_t>(frame.draws.size()) || result.digest != expectedDigest)
    {
        vk_flat_detail::fail("result_mismatch");
        return false;
    }

    if (frame.sample && !vk_flat_detail::archiveSample(frame, before, after))
        return false;

    Msg("LEVELUI %u %s %u %u %u %016llx %u %016llx %u",
        frame.deviceFrame,
        frame.menu ? "menu" : "game",
        frame.width,
        frame.height,
        static_cast<uint32_t>(frame.draws.size()),
        static_cast<unsigned long long>(expectedDigest),
        result.issued,
        static_cast<unsigned long long>(result.digest),
        frame.sample ? 1u : 0u);
    return true;
}

bool finishReference()
{
    if (!vk_startup::options.flat)
        return true;

    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.failed.load(std::memory_order_acquire))
    {
        s.open.store(false, std::memory_order_release);
        s.draws.clear();
        return false;
    }
    if (!s.open.load(std::memory_order_acquire))
        return true;

    s.open.store(false, std::memory_order_release);
    std::vector<level_ui::Draw> draws = std::move(s.draws);
    s.draws.clear();

    if (Device.dwFrame != s.openDev || Device.dwWidth != s.openWidth || Device.dwHeight != s.openHeight)
    {
        vk_flat_detail::fail("device_frame_changed");
        return false;
    }

    level_ui::Frame frame{};
    frame.deviceFrame = s.openDev;
    frame.width = s.openWidth;
    frame.height = s.openHeight;
    frame.menu = s.menuFrame;
    frame.sample = selected(s.openDev);
    frame.draws = std::move(draws);

    if (!level_ui::validate(frame))
    {
        vk_flat_detail::fail("frame_validate_failed");
        return false;
    }
    const uint64_t expectedDigest = level_ui::digest(frame);

    if (frame.sample)
    {
        const size_t pixelBytes = static_cast<size_t>(frame.width) * frame.height * 4u;
        std::vector<uint8_t> before;
        if (frame.menu)
        {
            before.assign(pixelBytes, 0u);
            for (size_t i = 3; i < pixelBytes; i += 4)
                before[i] = 0xFFu;
        }
        else
        {
            if (!vk_flat_detail::ensureWorldRoot())
                return false;
            const std::wstring colorPath =
                vk_flat_detail::state().worldRoot + L"\\f" + std::to_wstring(frame.deviceFrame) + L"\\main.color.raw";
            if (!vk_flat_detail::readExactFile(colorPath, pixelBytes, before))
            {
                vk_flat_detail::fail("r4_before_read_failed");
                return false;
            }
        }

        level_ui::Result refResult{};
        if (!r4diag::ui::render(frame, before, refResult))
        {
            vk_flat_detail::fail("reference_failed");
            return false;
        }
        if (refResult.issued != static_cast<uint32_t>(frame.draws.size()) || refResult.digest != expectedDigest)
        {
            vk_flat_detail::fail("reference_mismatch");
            return false;
        }
        if (refResult.before.size() != pixelBytes || refResult.after.size() != pixelBytes)
        {
            vk_flat_detail::fail("sample_size_mismatch");
            return false;
        }
        if (!vk_flat_detail::archiveSample(frame, refResult.before, refResult.after))
            return false;

        Msg("LEVELUITAP %u %s %u %u %u %016llx %u",
            frame.deviceFrame,
            frame.menu ? "menu" : "game",
            frame.width,
            frame.height,
            static_cast<uint32_t>(frame.draws.size()),
            static_cast<unsigned long long>(expectedDigest),
            1u);
        Msg("LEVELUIREF %u %u %016llx",
            frame.deviceFrame,
            refResult.issued,
            static_cast<unsigned long long>(refResult.digest));
        return true;
    }

    Msg("LEVELUITAP %u %s %u %u %u %016llx %u",
        frame.deviceFrame,
        frame.menu ? "menu" : "game",
        frame.width,
        frame.height,
        static_cast<uint32_t>(frame.draws.size()),
        static_cast<unsigned long long>(expectedDigest),
        0u);
    return true;
}

void shutdown()
{
    if (!vk_startup::options.flat)
        return;

    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.shutDown.exchange(true, std::memory_order_acq_rel))
        return;

    s.open.store(false, std::memory_order_release);
    s.draws.clear();
    level_ui_images::clear();

    const uint32_t expected = vk_flat_detail::selectedCount();
    if (!s.failed.load(std::memory_order_acquire) && s.archivedCount != expected)
        Msg("LEVELUI error incomplete_selection %u of %u", s.archivedCount, expected);
}
} // namespace vk_flat

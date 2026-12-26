// N6.3 flat UI bridge definitions by Gemini 4 Hydrogen (Medium), December 2026.
// N6.4 console save thumbnail queue and consumption, and bounded reference UI diagnostics, by
// Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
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

#include <DirectXTex.h>

#include "../../Include/level_ui.h"
#include "../../Include/vk_flat_diag.h"
#include "../../Include/vk_flat_save.h"
#include "../../Include/vk_game_api.h"
#include "../../xr_3da/vk_startup.h"
#include "level_ui_images.h"
#include "level_ui_tap.h"
#include "r4_ui.h"
#include "level_interactive.h"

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
    bool archiveRequested = false; // a flat frame reached the bridge (render thread)
    bool archived[kMaxSamples]{};
    std::wstring worldRoot;
    std::wstring flatRoot;
    std::wstring imagesRoot;
    std::vector<level_ui::Draw> draws;
    // N6.4: one pending console save name (consumed once on a game world frame), the lazily
    // created private OGSR_VK_OUTPUT\thumbnail directory, and the reference UI diagnostic tracker.
    vk_flat_save::Queue save;
    bool thumbReady = false;
    std::wstring thumbRoot;
    vk_flat_diag::Tracker diag;
};

inline State& state()
{
    static State s;
    return s;
}

inline int selectedIndex(uint32_t dev)
{
    // Samples belong to the replay fixtures; interactive play archives nothing.
    if (!vk_startup::options.flat || vk_startup::options.interactive)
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
    if (!vk_startup::options.flat || vk_startup::options.interactive)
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

// N6.4: creates `path` (which must not exist) and leaves it only when every byte is written and
// flushed. CREATE_NEW never opens, truncates or replaces an existing file. On any failure the file
// this call created is marked for deletion through the same handle before it closes, so no partial
// file survives a failed write. (FILE_FLAG_DELETE_ON_CLOSE cannot be cancelled afterwards, so it is
// not used; only a hard process kill between create and close could leave a partial file.)
inline bool createNewFileComplete(const std::wstring& path, const void* data, size_t size)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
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
    if (ok)
        ok = FlushFileBuffers(h) != 0;
    if (!ok)
    {
        FILE_DISPOSITION_INFO remove{};
        remove.DeleteFile = TRUE;
        SetFileInformationByHandle(h, FileDispositionInfo, &remove, sizeof(remove));
    }
    CloseHandle(h);
    return ok;
}

// OGSR_VK_OUTPUT is optional for the save thumbnail: only the private source archive needs it.
inline bool outputConfigured()
{
    return GetEnvironmentVariableW(L"OGSR_VK_OUTPUT", nullptr, 0) != 0;
}

inline bool ensureThumbRoot()
{
    State& s = state();
    if (s.thumbReady)
        return true;
    if (!ensureWorldRoot())
        return false;
    const std::wstring dir = s.worldRoot + L"\\thumbnail";
    if (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        fail("thumbnail_dir_create_failed");
        return false;
    }
    s.thumbRoot = dir;
    s.thumbReady = true;
    return true;
}

// N6.4: turns one flat UI frame's synchronous `after` readback (full original extent RGBA8, taken
// after the UI draws and before any test label) into the game-save picture, exactly like
// CRender::ScreenshotImpl(SM_FOR_GAMESAVE) in r__screenshot.cpp: DirectXTex Resize to
// GAMESAVE_SIZE squared, Compress to BC3 (DXT5), SaveToDDSMemory, one mip. Only CPU DirectXTex
// calls: no device, no Direct3D. The requested path is created exclusively. When OGSR_VK_OUTPUT is
// set the exact source bytes are first archived (never read back) for private evidence.
inline bool writeSaveThumbnail(const level_ui::Frame& frame, const std::vector<uint8_t>& after, const std::string& name)
{
    State& s = state();
    size_t sourceBytes = 0;
    if (!vk_flat_save::sourceBytes(frame.width, frame.height, sourceBytes) || after.size() != sourceBytes)
    {
        fail("save_source_size");
        return false;
    }

    const int wideLength = MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, name.c_str(), -1, nullptr, 0);
    if (wideLength <= 1)
    {
        fail("save_path_encoding");
        return false;
    }
    std::wstring wpath(static_cast<size_t>(wideLength), L'\0');
    if (MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, name.c_str(), -1, wpath.data(), wideLength) != wideLength)
    {
        fail("save_path_encoding");
        return false;
    }
    wpath.resize(static_cast<size_t>(wideLength) - 1);

    const uint64_t sourceHash = level_ui::hashBytes(after.data(), after.size());

    if (outputConfigured())
    {
        if (!ensureThumbRoot())
            return false;
        const std::string file = vk_flat_save::archiveFile(frame.deviceFrame);
        const std::wstring archive = s.thumbRoot + L"\\" + std::wstring(file.begin(), file.end());
        if (!createNewFileComplete(archive, after.data(), after.size()))
        {
            fail("save_archive_failed");
            return false;
        }
    }

    std::vector<uint8_t> opaque;
    vk_flat_save::opaqueCopy(after.data(), after.size(), opaque);

    DirectX::Image source{};
    source.width = frame.width;
    source.height = frame.height;
    source.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    source.rowPitch = static_cast<size_t>(frame.width) * 4u;
    source.slicePitch = sourceBytes;
    source.pixels = opaque.data();

    constexpr size_t kSize = GAMESAVE_SIZE;
    DirectX::ScratchImage resized;
    HRESULT hr = DirectX::Resize(source, kSize, kSize, DirectX::TEX_FILTER_DEFAULT, resized);
    if (FAILED(hr) || !resized.GetImage(0, 0, 0))
    {
        Msg("! VKSAVE resize hr=0x%08lx", static_cast<unsigned long>(hr));
        fail("save_resize_failed");
        return false;
    }
    DirectX::ScratchImage packed;
    hr = DirectX::Compress(*resized.GetImage(0, 0, 0), DXGI_FORMAT_BC3_UNORM, DirectX::TEX_COMPRESS_DEFAULT,
        DirectX::TEX_THRESHOLD_DEFAULT, packed);
    if (FAILED(hr) || !packed.GetImage(0, 0, 0))
    {
        Msg("! VKSAVE compress hr=0x%08lx", static_cast<unsigned long>(hr));
        fail("save_compress_failed");
        return false;
    }
    DirectX::Blob blob;
    hr = DirectX::SaveToDDSMemory(*packed.GetImage(0, 0, 0), DirectX::DDS_FLAGS_NONE, blob);
    if (FAILED(hr) || blob.GetBufferSize() == 0)
    {
        fail("save_dds_encode_failed");
        return false;
    }

    // The encoded file must read back as exactly one 768x768 BC3 mip before it is published.
    DirectX::TexMetadata meta{};
    hr = DirectX::GetMetadataFromDDSMemory(
        static_cast<const uint8_t*>(blob.GetBufferPointer()), blob.GetBufferSize(), DirectX::DDS_FLAGS_NONE, meta);
    if (FAILED(hr) || meta.width != kSize || meta.height != kSize || meta.mipLevels != 1 || meta.arraySize != 1 ||
        meta.depth != 1 || meta.format != DXGI_FORMAT_BC3_UNORM)
    {
        fail("save_dds_metadata");
        return false;
    }

    const uint64_t ddsHash = level_ui::hashBytes(blob.GetBufferPointer(), blob.GetBufferSize());
    if (!createNewFileComplete(wpath, blob.GetBufferPointer(), blob.GetBufferSize()))
    {
        fail("save_write_failed");
        return false;
    }

    Msg("VKSAVE thumbnail dev=%u width=%u height=%u size=%u source=%016llx dds=%016llx bytes=%zu",
        frame.deviceFrame,
        frame.width,
        frame.height,
        static_cast<uint32_t>(kSize),
        static_cast<unsigned long long>(sourceHash),
        static_cast<unsigned long long>(ddsHash),
        static_cast<size_t>(blob.GetBufferSize()));
    return true;
}

// N6.4 reference diagnostics (both the R4 -level_ui path, from finishReference, and the Vulkan
// -level_ui path, from submitNative; each needs -immersion_reference): a bounded set of per-draw
// identities for the FIRST captured flat frame (the first game HUD, which may still have
// registered=1 with the loading screen, typically dev 29) and for the first three changes of
// load_screen_renderer.b_registered after it (typical save sequence [1,0,1,0]). Reads the already
// validated frame; nothing is mutated and no existing row, count or sample changes.
inline void logUiDiag(const level_ui::Frame& frame)
{
    State& s = state();
    const bool registered = load_screen_renderer.b_registered;
    if (!s.diag.observe(registered))
        return;

    std::vector<vk_flat_diag::Row> rows;
    uint32_t total = 0;
    if (!vk_flat_diag::rows(frame, vk_flat_diag::kMaxDraws, rows, total))
    {
        Msg("VKUIDIAG error dev=%u receipt_parse", frame.deviceFrame);
        return;
    }
    Msg("VKUIDIAG dev=%u registered=%u draws=%u logged=%u",
        frame.deviceFrame,
        registered ? 1u : 0u,
        total,
        static_cast<uint32_t>(rows.size()));
    for (const vk_flat_diag::Row& row : rows)
    {
        Msg("VKUIDRAW dev=%u ord=%u digest=%016llx name=%016llx image=%016llx",
            frame.deviceFrame,
            row.ord,
            static_cast<unsigned long long>(row.digest),
            static_cast<unsigned long long>(row.name),
            static_cast<unsigned long long>(row.image));
    }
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

// The borrowed ABI rows of one UI frame; they point into frame and images.
static void marshalFlat(const level_ui::Frame& frame, std::vector<vk_game::FlatImage>& flatImages,
    std::vector<vk_game::FlatDraw>& flatDraws)
{
    flatImages.clear();
    flatImages.reserve(frame.draws.size());
    std::unordered_map<const level_ui::Image*, uint32_t> imageIndices;
    imageIndices.reserve(frame.draws.size());

    flatDraws.clear();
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
    // N6.4: a console save is only satisfiable by a game world frame.
    if (s.save.pending() && (s.menuFrame || scene == nullptr))
    {
        vk_flat_detail::fail("save_menu_frame");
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
    s.archiveRequested = true;
    frame.draws = std::move(draws);

    if (!level_ui::validate(frame))
    {
        vk_flat_detail::fail("frame_validate_failed");
        return false;
    }
    const uint64_t expectedDigest = level_ui::digest(frame);

    // N6.4: same bounded read-only identity rows as finishReference, once per validated frame.
    vk_flat_detail::logUiDiag(frame);

    if (!vk_game::api || !vk_game::api->flatFrame)
    {
        vk_flat_detail::fail("missing_flat_api");
        return false;
    }

    std::vector<vk_game::FlatImage> flatImages;
    std::vector<vk_game::FlatDraw> flatDraws;
    marshalFlat(frame, flatImages, flatDraws);

    vk_game::FlatFrame flatFrame{};
    flatFrame.deviceFrame = frame.deviceFrame;
    flatFrame.width = frame.width;
    flatFrame.height = frame.height;
    flatFrame.menu = frame.menu;
    flatFrame.sample = frame.sample;
    flatFrame.draws = flatDraws.empty() ? nullptr : flatDraws.data();
    flatFrame.count = static_cast<uint32_t>(flatDraws.size());

    // N6.4: consume the pending console save exactly once, on this accepted game frame. The name
    // leaves the queue before the submit so no failure path can leave it pending. The save frame
    // uses the existing synchronous sample readback (after the UI, before any label); frame.sample
    // keeps meaning "archived N63 selection" for the log row and the archive.
    std::string saveName;
    s.save.take(saveName);
    const bool saveFrame = !saveName.empty();
    const bool readback = frame.sample || saveFrame;
    if (saveFrame)
        flatFrame.sample = true;

    std::vector<uint8_t> before;
    std::vector<uint8_t> after;
    vk_game::FlatResult result{};
    if (readback)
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

    // Interactive play: the module skips a menu frame of a minimised or resized window (nothing
    // issued, no digest); the next frame draws it. Comparison runs keep the strict check.
    if (vk_startup::options.interactive && result.issued == 0u && result.digest == 0u)
        return true;

    if (result.issued != static_cast<uint32_t>(frame.draws.size()) || result.digest != expectedDigest)
    {
        vk_flat_detail::fail("result_mismatch");
        return false;
    }

    if (frame.sample && !vk_flat_detail::archiveSample(frame, before, after))
        return false;
    if (saveFrame && !vk_flat_detail::writeSaveThumbnail(frame, after, saveName))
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

bool takeCollected(CollectedUi& out)
{
    if (!vk_startup::options.flat)
        return false;
    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.failed.load(std::memory_order_acquire) || !s.open.load(std::memory_order_acquire) || s.menuFrame)
        return false;
    s.open.store(false, std::memory_order_release);
    out.frame = {};
    out.frame.draws = std::move(s.draws);
    s.draws.clear();
    if (Device.dwFrame != s.openDev || Device.dwWidth != s.openWidth || Device.dwHeight != s.openHeight)
    {
        vk_flat_detail::fail("device_frame_changed");
        return false;
    }
    out.frame.deviceFrame = s.openDev;
    out.frame.width = s.openWidth;
    out.frame.height = s.openHeight;
    if (!level_ui::validate(out.frame))
    {
        vk_flat_detail::fail("frame_validate_failed");
        return false;
    }
    marshalFlat(out.frame, out.images, out.draws);
    out.flat = {};
    out.flat.deviceFrame = out.frame.deviceFrame;
    out.flat.width = out.frame.width;
    out.flat.height = out.frame.height;
    out.flat.draws = out.draws.empty() ? nullptr : out.draws.data();
    out.flat.count = static_cast<uint32_t>(out.draws.size());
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
    s.archiveRequested = true;
    frame.draws = std::move(draws);

    if (!level_ui::validate(frame))
    {
        vk_flat_detail::fail("frame_validate_failed");
        return false;
    }
    const uint64_t expectedDigest = level_ui::digest(frame);

    // N6.4: bounded read-only identity rows for the first captured frame and the first three
    // loading-screen registration changes; every row, count and sample below is unchanged.
    vk_flat_detail::logUiDiag(frame);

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

bool queueSave(const char* name)
{
    if (!vk_startup::options.flat)
        return false;

    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.failed.load(std::memory_order_acquire))
        return false;

    // The collect route has no readback for the save preview (N8), so interactive play saves
    // without one: the game shows its placeholder. Replay runs keep the strict path.
    if (level_interactive::enabled())
    {
        Msg("R5VK collect NOT DRAWN save_thumbnail");
        return true;
    }

    switch (s.save.request(name))
    {
    case vk_flat_save::Request::Queued:
        Msg("VKSAVE request dev=%u", Device.dwFrame);
        return true;
    case vk_flat_save::Request::Duplicate:
        vk_flat_detail::fail("save_duplicate_pending");
        return false;
    default:
        vk_flat_detail::fail("save_invalid_request");
        return false;
    }
}

void retire()
{
    if (!vk_startup::options.flat)
        return;

    // The queue is only ever drained by a game world frame, which cannot happen once the level is
    // being unloaded; a later level must not inherit this save's name.
    if (vk_flat_detail::state().save.pending())
        vk_flat_detail::fail("save_pending_at_unload");
}

void shutdown()
{
    if (!vk_startup::options.flat)
        return;

    vk_flat_detail::State& s = vk_flat_detail::state();
    if (s.shutDown.exchange(true, std::memory_order_acq_rel))
        return;

    // N6.4: a save still pending at shutdown never got its world frame. Sticky run failure; only
    // flags here because the engine is being destroyed (no quit event is useful any more).
    if (s.save.pending() && !s.failed.exchange(true, std::memory_order_acq_rel))
    {
        Msg("LEVELUI error save_pending_at_shutdown");
        vk_game::failed = true;
    }

    s.open.store(false, std::memory_order_release);
    s.draws.clear();
    level_ui_images::clear();

    const uint32_t expected = vk_flat_detail::selectedCount();
    if (vk_flat_diag::incompleteSelection(s.failed.load(std::memory_order_acquire), s.archiveRequested, s.archivedCount, expected))
        Msg("LEVELUI error incomplete_selection %u of %u", s.archivedCount, expected);
}
} // namespace vk_flat

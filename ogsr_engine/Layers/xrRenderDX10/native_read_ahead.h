#pragma once
// Leads 507 and 519. Native decodes a texture file on the main thread when a surface is first drawn.
// When the file isn't in memory, the game waits for the disk there. CTexture::Load runs for every
// texture an object names, while the level loads and later in play, so it hands the file in here and
// two background threads read it early. They keep no bytes; the decoder reads it again, from memory.
// The threads see only a copied path, offset and size: no image cache, renderer or engine container.
// Include after the PCH. Author: Claude Opus 5.6 (claude-opus-5-6).

#include "../../Include/level_texture.h"
#include "../../Include/r5_diag_gate.h"
#include "../../Include/r5_timing.h"
#include "../../Include/read_ahead.h"
#include "../../Include/texture_meta.h"

namespace native_read_ahead
{
constexpr std::uint64_t Limit = std::uint64_t{1} << 30; // bytes per level

struct State
{
    read_ahead::Queue<CLocatorAPI::DiskPlace> queue{2, Limit, [] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        // The pages stay in memory by the priority of the thread that read them. A process started from a
        // tool can have less than normal. Disk priority stays normal, or a busy disk would starve this.
        MEMORY_PRIORITY_INFORMATION memory{MEMORY_PRIORITY_NORMAL};
        SetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &memory, sizeof(memory));
        SetThreadDescription(GetCurrentThread(), L"R5 read ahead");
        auto reader = std::make_shared<CLocatorAPI::DiskReader>();
        return [reader](const CLocatorAPI::DiskPlace& place, std::stop_token stop, std::uint64_t& done) {
#if defined(OGSR_PRIVATE_FAULT)
            // Private fault build only: -r5_fault_read_ms=<n> before each file, so that a test can stop the reading halfway.
            static const DWORD wait = static_cast<DWORD>(atoi(r5_diag_gate::after("-r5_fault_read_ms=").c_str()));
            for (const ULONGLONG end = GetTickCount64() + wait; !stop.stop_requested() && GetTickCount64() < end;)
                Sleep(1);
#endif
            return reader->read(place, [&stop] { return stop.stop_requested(); }, done);
        };
    }};
    bool reported{}; // the line at the start of play
};

inline State& state()
{
    static State s;
    return s;
}

inline void logTotals(const read_ahead::Totals& t, const char* what, const char* detail, double waited)
{
    Msg("* R5READAHEAD %s=%s frame=%u files=%u mb=%.1f ms=%.0f skipped=%u left=%u left_mb=%.1f failed=%u over_limit=%u limit_mb=%llu wait_ms=%.1f", what, detail,
        Device.dwFrame, t.files, t.bytes / 1048576., t.ms, t.skipped, t.left, t.leftBytes / 1048576., t.failed, t.refused, Limit >> 20, waited);
}

inline void noThreads() { Msg("! R5READAHEAD off: Windows gave no thread, files are read when they are first drawn"); }

// A texture an object named, or one frame of its sequence. Native only; other renderers never call it.
inline void texture(const char* name)
{
    std::string key = name;
    for (char& c : key)
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c == '/' ? '\\' : c;
    if (key.ends_with(".dds"))
        key.resize(key.size() - 4);
    State& s = state();
    if (key.empty() || key[0] == '$' || s.queue.known(key))
        return;
    string_path path{};
    CLocatorAPI::DiskPlace place;
    if (!(FS.exist(path, "$level$", key.c_str(), ".dds") || FS.exist(path, "$game_saves$", key.c_str(), ".dds") ||
            FS.exist(path, "$game_textures$", key.c_str(), ".dds")) || !FS.disk_place(path, place))
        return;
    const read_ahead::Added added = s.queue.add(key, std::move(place));
    if (added == read_ahead::Added::NoThreads)
        noThreads();
    else if (added == read_ahead::Added::LimitReached)
        Msg("! R5READAHEAD limit of %llu MB reached at %s: this and later files are read when they are first drawn", Limit >> 20, key.c_str());
}

// Files the level has just read itself.
inline void loaded(const std::vector<std::string>& names)
{
    for (const std::string& name : names)
        state().queue.exclude(name);
}

// Every frame, from the renderer. One line per level, in the first frame after the loading screen.
inline void frame()
{
    State& s = state();
    if (s.reported || r5_timing::state().play == 0 || load_screen_renderer.IsActive())
        return;
    s.reported = true;
    const read_ahead::Totals t = s.queue.totals();
    logTotals(t, "play_start", t.left ? "reading" : "done", 0.);
}

// Ends the threads and waits for them; files not read yet stay in the queue until resume().
inline void stop(const char* reason)
{
    CTimer timer;
    timer.Start();
    if (state().queue.stop())
        logTotals(state().queue.totals(), "stopped", reason, timer.GetElapsed_sec() * 1000.);
}

inline void resume()
{
    if (!state().queue.resume())
        noThreads();
}

// The next level load hands in all its files again: CResourceManager::DeferredUpload calls CTexture::Load for each.
inline void levelUnload()
{
    stop("unload");
    state().queue.newLevel();
    state().reported = false;
}

inline void quit()
{
    stop("quit");
    state().queue.close();
}
} // namespace native_read_ahead

#pragma once
// N1 engine filesystem adapter for the portable level reader (Include/level_reader.h).
//
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5, Claude Code), 13 December 2026.
//
// Opt-in command line:  xrEngine.exe -vk_level_probe <level folder name> [-vk_level_probe_dump]
// Runs from WinMain right after Core and settings are initialised and BEFORE any device, window
// or renderer exists, then follows the yard teardown (settings, Core, presence mutex) and exits.
// It runs two complete, independent cycles. Each cycle opens fresh readers on `level`,
// `level.geom`, `level.geomx` and `level.cform` through the engine virtual filesystem (FS, so the
// archive in gamedata.sq_levels is used), copies every byte into owned memory, closes the
// readers, decodes with level_reader (no engine type), logs the LEVELCAT block and one VKGRAPH
// line, then destroys the decoded Level and only then logs "LEVELCAT unload". Only a compact
// PassSummary of cycle 1 (digests of all four sources, retained bytes, warnings, marker strings,
// graph line, geometry/materials/graph hashes, cform structure, type census) survives to be
// compared with cycle 2. Any difference is an error with exit code 3.
//
// Log grammar (plain Msg output; each LEVELCAT block is what
// tools/renderer_research/level_catalog/check_level_probe.py validates, twice):
//   LEVELPROBE begin level=<name> dump=<0|1>
//   LEVELPROBE levels count=<n> / level_folder <name> (one per folder) / candidate underground=<name>
//   per cycle <n> = 1, 2:
//     LEVELPROBE load=<n> source <file> length=<n> fs_size=<n> fnv=<hex16> sha256=<hex64>   (4 files)
//     LEVELPROBE load=<n> retained ok bytes=<n> warnings=<n> / warning <text> / cform ... / types ...
//     LEVELCAT begin native=0 / buffer ... / ready ...
//     VKGRAPH visuals=N children=N sectors=N portals=N graph=<hex16>
//     LEVELCAT unload
//   LEVELPROBE repeat equal=1
//   LEVELPROBE ok level=<name> ...        or      LEVELPROBE error ...
// x_ray.cpp then logs LEVELPROBE exit=<code>.
// Exit code: 0 ok, 2 bad command line or level, 3 read, decode or repeat failure, 4 diagnostic
// copy failure. Every failure is fail-closed: a non-zero exit and no "LEVELPROBE ok" line.
//
// -vk_level_probe_dump additionally writes the four raw source files of cycle 1 to
// $app_data_root$\vk_level_probe\<name>\ so an independent offline validator can read them.
// Intended for a disposable install only. Files are created with CREATE_NEW; an existing file
// is never overwritten (the probe fails with exit code 4 instead).
//
// Include after stdafx.h only (uses FS, Msg and the Win32 file API).

#include "../Include/level_reader.h"

#include <string>
#include <vector>

namespace vk_level_probe {

constexpr const char* kFiles[4] = {"level", "level.geom", "level.geomx", "level.cform"};

using level_reader::cli::argAfter;
using level_reader::cli::conflictingSwitch;
using level_reader::cli::hasFlag;
using level_reader::cli::validName;

struct Sources {
    std::vector<uint8_t> bytes[4];
    uint32_t fsSize[4] = {0, 0, 0, 0};
    void release() {
        for (auto& b : bytes) std::vector<uint8_t>().swap(b);
    }
};

// Copies one file through the engine FS into owned memory and closes the reader.
inline bool readFile(const char* name, std::vector<uint8_t>& out, uint32_t& fsSize, std::string& err) {
    string_path full;
    const auto* meta = FS.exist(full, fsgame::level, name);
    if (!meta) {
        err = std::string("not found through the engine filesystem: ") + name;
        return false;
    }
    fsSize = meta->size_real;
    IReader* r = FS.r_open(fsgame::level, name);
    if (!r) {
        err = std::string("cannot open: ") + name;
        return false;
    }
    const size_t n = r->length();
    const uint8_t* p = static_cast<const uint8_t*>(r->begin());
    bool ok = true;
    if (n == 0 || n != fsSize) {
        char buf[160];
        snprintf(buf, sizeof(buf), "length mismatch for %s: reader=%llu filesystem entry=%u", name, static_cast<unsigned long long>(n), fsSize);
        err = buf;
        ok = false;
    } else {
        out.assign(p, p + n);
    }
    FS.r_close(r);
    return ok;
}

inline bool loadSources(Sources& s, std::string& err) {
    for (int i = 0; i < 4; ++i)
        if (!readFile(kFiles[i], s.bytes[i], s.fsSize[i], err)) return false;
    return true;
}

// Finds the folder in the same list CApplication::Level_Scan uses, then binds $level$ to it.
inline bool selectLevel(const std::string& name, std::string& err) {
    const std::string want = name + "\\";
    xr_vector<LPSTR>* list = FS.file_list_open("$game_levels$", FS_ListFolders | FS_RootOnly);
    if (!list) {
        err = "cannot list $game_levels$";
        return false;
    }
    string_path folder;
    folder[0] = 0;
    for (const char* f : *list)
        if (0 == _stricmp(f, want.c_str())) {
            xr_strcpy(folder, f);
            break;
        }
    FS.file_list_close(list);
    if (!folder[0]) {
        err = "no such level folder";
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        string_path rel;
        strconcat(sizeof(rel), rel, folder, kFiles[i]);
        if (!FS.exist("$game_levels$", rel)) {
            err = std::string("level folder lacks ") + kFiles[i];
            return false;
        }
    }
    FS.get_path(fsgame::level)->_set(folder);
    return true;
}

// Raw copies for an independent validator. Never overwrites.
inline bool dumpCopies(const std::string& name, const Sources& s, std::string& err) {
    string_path root;
    FS.update_path(root, fsgame::app_data_root, "vk_level_probe\\");
    string_path dir;
    strconcat(sizeof(dir), dir, root, name.c_str(), "\\");
    if (!CreateDirectoryA(root, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        err = "cannot create the copy root";
        return false;
    }
    if (!CreateDirectoryA(dir, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        err = "cannot create the copy folder";
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        string_path path;
        strconcat(sizeof(path), path, dir, kFiles[i]);
        HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            err = std::string("refusing to overwrite or cannot create copy of ") + kFiles[i];
            return false;
        }
        const std::vector<uint8_t>& b = s.bytes[i];
        size_t done = 0;
        bool ok = true;
        while (done < b.size()) {
            const DWORD chunk = static_cast<DWORD>((std::min<size_t>)(b.size() - done, 1u << 24));
            DWORD wrote = 0;
            if (!WriteFile(h, b.data() + done, chunk, &wrote, nullptr) || wrote != chunk) {
                ok = false;
                break;
            }
            done += chunk;
        }
        ok = ok && FlushFileBuffers(h);
        ok = CloseHandle(h) && ok;
        if (!ok) {
            err = std::string("write failed for copy of ") + kFiles[i];
            return false;
        }
    }
    Msg("LEVELPROBE copy dir=%s files=4", dir);
    return true;
}

inline void logSource(int load, int i, const std::vector<uint8_t>& b, uint32_t fsSize, uint64_t fnv, const std::string& sha) {
    Msg("LEVELPROBE load=%d source %s length=%llu fs_size=%u fnv=%s sha256=%s", load, kFiles[i], static_cast<unsigned long long>(b.size()), fsSize,
        level_reader::hex16(fnv).c_str(), sha.c_str());
}

// One complete load pass in its own scope: fresh readers, owned copy, decode, readers gone,
// retained-bytes proof, then the LEVELCAT block and the VKGRAPH line. The decoded Level is
// destroyed when this function returns, so the caller's "LEVELCAT unload" is truthful. Only the
// compact PassSummary survives.
inline bool runCycle(int load, bool dump, const std::string& name, level_reader::PassSummary& summary, std::string& err, int& exitCode) {
    exitCode = 3;
    level_reader::Level level;
    level_reader::CformInfo cform;
    level_reader::SourceDigest digests[4];
    {
        Sources s;
        if (!loadSources(s, err)) return false;
        for (int i = 0; i < 4; ++i) {
            digests[i] = level_reader::detail::digest_source(s.bytes[i]);
            logSource(load, i, s.bytes[i], s.fsSize[i], digests[i].fnv, digests[i].sha256);
        }
        if (dump) {
            std::string derr;
            if (!dumpCopies(name, s, derr)) {
                err = derr;
                exitCode = 4;
                return false;
            }
        }
        std::string derr;
        if (!level_reader::decode(s.bytes[0], s.bytes[1], s.bytes[2], level, derr)) {
            err = "decode: " + derr;
            return false;
        }
        if (!level_reader::decode_cform(s.bytes[3], cform, derr)) {
            err = derr;
            return false;
        }
        // The decoded level must stand on its own: free every source buffer, then re-verify.
        s.release();
    }
    std::string derr;
    if (!level_reader::verify_retained(level, derr)) {
        err = "retained data: " + derr;
        return false;
    }
    Msg("LEVELPROBE load=%d retained ok bytes=%llu warnings=%u", load, static_cast<unsigned long long>(level.retainedBytes), level.warnings);
    for (const std::string& w : level.warningSamples) Msg("LEVELPROBE load=%d warning %s", load, w.c_str());
    Msg("LEVELPROBE load=%d cform version=%u vertices=%u faces=%u trailing=%u structure=%s", load, cform.version, cform.vertexCount, cform.faceCount,
        cform.trailingBytes, level_reader::hex16(cform.structureHash).c_str());
    Msg("LEVELPROBE load=%d types t0=%u t1=%u t2=%u t3=%u t4=%u t5=%u t6=%u t7=%u t8=%u t9=%u t10=%u t11=%u t12=%u unsupported=%u without_geometry=%u", load,
        level.typeCounts[0], level.typeCounts[1], level.typeCounts[2], level.typeCounts[3], level.typeCounts[4], level.typeCounts[5], level.typeCounts[6],
        level.typeCounts[7], level.typeCounts[8], level.typeCounts[9], level.typeCounts[10], level.typeCounts[11], level.typeCounts[12],
        level.unsupportedTypeVisuals, level.visualsWithoutGeometry);
    summary = level_reader::summarize(level, cform, digests);
    for (const std::string& r : summary.markers) Msg("%s", r.c_str());
    Msg("%s", summary.graphLine.c_str());
    if (dump) Msg("LEVELPROBE load=%d dump written", load);
    return true; // `level` is destroyed here
}

// Logs every level folder the engine scan list offers, so another map can be picked from a log.
inline void logLevelFolders() {
    xr_vector<LPSTR>* list = FS.file_list_open("$game_levels$", FS_ListFolders | FS_RootOnly);
    if (!list) {
        Msg("LEVELPROBE levels unavailable");
        return;
    }
    Msg("LEVELPROBE levels count=%u", static_cast<unsigned>(list->size()));
    std::string underground;
    for (const char* f : *list) {
        std::string n = f;
        while (!n.empty() && (n.back() == '\\' || n.back() == '/')) n.pop_back();
        Msg("LEVELPROBE level_folder %s", n.c_str());
        if (underground.empty()) {
            std::string low = n;
            for (char& c : low) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
            if (low.find("underground") != std::string::npos) underground = n;
        }
    }
    FS.file_list_close(list);
    if (!underground.empty()) Msg("LEVELPROBE candidate underground=%s", underground.c_str());
}

inline int fail(const char* what, const std::string& why, int code) {
    Msg("LEVELPROBE error %s: %s", what, why.c_str());
    return code;
}

// Entry point from WinMain. Returns the process exit code.
inline int Run(const char* cmd) {
    const bool probe = hasFlag(cmd, "-vk_level_probe");
    const bool dump = hasFlag(cmd, "-vk_level_probe_dump");
    if (!probe) return fail("usage", "-vk_level_probe_dump needs -vk_level_probe <level>", 2);
    const char* bad = nullptr;
    if (conflictingSwitch(cmd, &bad)) return fail("usage", std::string("cannot combine with ") + bad, 2);
    const std::string name = argAfter(cmd, "-vk_level_probe");
    if (!validName(name)) return fail("usage", "expected -vk_level_probe <level folder name> (letters, digits, _ and - only)", 2);

    Msg("LEVELPROBE begin level=%s dump=%u", name.c_str(), dump ? 1u : 0u);
    logLevelFolders();
    std::string err;
    if (!selectLevel(name, err)) return fail("level", err, 2);

    // Two complete, independent cycles. Each ends with its own unload, logged only after the
    // decoded Level has really been destroyed. The first pass is kept as a compact summary.
    level_reader::PassSummary first, second;
    int code = 0;
    if (!runCycle(1, dump, name, first, err, code)) return fail("load 1", err, code);
    Msg("%s", level_reader::levelcat_unload());
    if (!runCycle(2, false, name, second, err, code)) return fail("load 2", err, code);
    Msg("%s", level_reader::levelcat_unload());

    const std::string diff = level_reader::compare_summaries(first, second);
    if (!diff.empty()) return fail("repeat", diff, 3);
    Msg("LEVELPROBE repeat equal=1");
    Msg("LEVELPROBE ok level=%s retained_bytes=%llu warnings=%u %s", name.c_str(), static_cast<unsigned long long>(first.retainedBytes), first.warnings,
        first.graphLine.c_str() + 8 /* skip "VKGRAPH " */);
    return 0;
}

} // namespace vk_level_probe

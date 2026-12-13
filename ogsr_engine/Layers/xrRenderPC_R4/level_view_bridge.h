#pragma once
// Engine-side adapter for N2 M2/M3 per-view static draw submission.
// Included in engine PCH context (r4_R_render.cpp after stdafx.h / r4.h).

#include <cstring>
#include <cwchar>
#include <string>
#include <shellapi.h>

#include "../../Include/level_view.h"
#include "../../xrGame/ImmersionReplay.h"
#include "r4_draw_capture.h"
#include "../xrRenderDX10/r5_level_draw.h"
#include "r4_level_diagnostic.h"

extern ENGINE_API bool g_r5_native;

namespace level_view_bridge {

struct State {
    bool parsed = false;
    bool enabled = false;
    bool configError = false;
    bool dirCreated = false;
    bool pipSubmitted = false;
    bool mainSubmitted = false;
    bool failed = false;
    unsigned activeFrame = 0;
    std::wstring directory;
};

inline State& state() {
    static State s;
    return s;
}

inline void initOnce() {
    State& s = state();
    if (s.parsed) return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error command_line_parse_failed");
        return;
    }

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_draw_dir") == 0) {
            if (s.enabled || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                s.configError = true;
                break;
            }
            s.enabled = true;
            s.directory = argv[++i];
        }
    }
    LocalFree(argv);

    if (s.configError) {
        s.failed = true;
        Msg("LEVELDRAW error invalid_level_draw_dir");
    }
}

inline void onStaticGraphEnd(
    CRender& renderer,
    bool pip,
    uint32_t frame,
    uint32_t width,
    uint32_t height,
    const Fmatrix& fullTransform) {
    initOnce();
    State& s = state();
    if (!s.enabled || s.failed) return;
    if (s.pipSubmitted && s.mainSubmitted) return;

    if (!r4draw::selected(frame)) {
        if (s.pipSubmitted && !s.mainSubmitted && frame != s.activeFrame) {
            s.failed = true;
            Msg("LEVELDRAW error missing_main_view");
        }
        return;
    }

    if (pip) {
        if (s.pipSubmitted) {
            s.failed = true;
            Msg("LEVELDRAW error duplicate_pip_view");
            return;
        }
        s.activeFrame = frame;
    } else {
        if (!s.pipSubmitted || frame != s.activeFrame) {
            s.failed = true;
            Msg("LEVELDRAW error missing_pip_view");
            return;
        }
        if (s.mainSubmitted) {
            s.failed = true;
            Msg("LEVELDRAW error duplicate_main_view");
            return;
        }
    }

    const int playIdx = ImmersionReplay::PlayFrameIndex();
    if (playIdx < 0) {
        s.failed = true;
        Msg("LEVELDRAW error invalid_play_frame");
        return;
    }

    if (!s.dirCreated) {
        if (!CreateDirectoryW(s.directory.c_str(), nullptr)) {
            s.failed = true;
            Msg("LEVELDRAW error create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
            return;
        }
        s.dirCreated = true;
    }

    level_view::View view{};
    view.pip = pip;
    view.frame = frame;
    view.play = static_cast<uint32_t>(playIdx);
    view.width = width;
    view.height = height;
    static_assert(sizeof(view.viewProjection) == sizeof(Fmatrix), "Fmatrix size mismatch");
    std::memcpy(view.viewProjection, &fullTransform, sizeof(view.viewProjection));
    view.directory = s.directory;

    std::string error;
    if (!level_view::validateViewHeader(view, error)) {
        s.failed = true;
        Msg("LEVELDRAW error %s", error.c_str());
        return;
    }

    unsigned sourceStaticCount = 0;
    level_view::ExclusionCounts stats{};
    if (!r4draw::collectStaticLevelView(pip, view, sourceStaticCount, stats, error)) {
        s.failed = true;
        Msg("LEVELDRAW error %s", error.c_str());
        return;
    }

    const bool accepted = g_r5_native ? r5::enqueueLevelView(view) : r4diag::submit(view, renderer);
    if (!accepted) {
        s.failed = true;
        Msg("LEVELDRAW error backend_rejected_%s", pip ? "pip" : "main");
        return;
    }

    if (pip) s.pipSubmitted = true;
    else s.mainSubmitted = true;

    const char* tag = pip ? "pip" : "main";
    Msg("LEVELDRAW begin %s %u %u %u %u %u %u",
        tag, view.frame, view.play, view.width, view.height,
        sourceStaticCount, static_cast<unsigned>(view.draws.size()));
    Msg("LEVELDRAW_FILTER %s total=%u selected=%u reason=%u not_level=%u type=%u set=%u lod=%u pass=%u shader=%u",
        tag, stats.total, stats.selected, stats.captureReason, stats.notInLevel, stats.nonNormalType,
        stats.nonNormalSet, stats.progressiveLod, stats.nonZeroPass, stats.nonDefaultShader);

    uint32_t vpBits[16]{};
    std::memcpy(vpBits, view.viewProjection, sizeof(vpBits));
    Msg("LEVELDRAW vp %s %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x",
        tag,
        vpBits[0], vpBits[1], vpBits[2], vpBits[3],
        vpBits[4], vpBits[5], vpBits[6], vpBits[7],
        vpBits[8], vpBits[9], vpBits[10], vpBits[11],
        vpBits[12], vpBits[13], vpBits[14], vpBits[15]);

    for (const level_view::Draw& d : view.draws) {
        Msg("LEVELDRAW draw %s %u %u %u %u %u %u %u %u %u %u",
            tag, d.ordinal, d.visual, d.material, d.vb, d.ib,
            d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount);
    }
    Msg("LEVELDRAW end %s %u", tag, static_cast<unsigned>(view.draws.size()));
}

} // namespace level_view_bridge

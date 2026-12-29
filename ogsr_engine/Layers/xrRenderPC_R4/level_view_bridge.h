#pragma once
#include "../../Include/r5_diag_gate.h"
// Engine-side adapter for N2 M2/M3 per-view static draw submission.
// Included in engine PCH context (r4_R_render.cpp after stdafx.h / r4.h).

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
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
    bool hasFault = false;
    bool configError = false;
    bool dirCreated = false;
    bool pipSubmitted = false;
    bool mainSubmitted = false;
    bool hasPendingPip = false;
    bool failed = false;
    unsigned activeFrame = 0;
    std::wstring directory;
    r5::LevelDrawOptions options{};
    level_view::View pendingPipView{};
    unsigned pendingPipSourceStaticCount = 0;
    level_view::ExclusionCounts pendingPipStats{};
};

inline State& state() {
    static State s;
    return s;
}

inline bool parseCanonicalUint32(const wchar_t* text, uint32_t& out) {
    if (!text || !text[0]) return false;
    if (text[0] == L'0' && text[1] != L'\0') return false;
    uint32_t value = 0;
    for (const wchar_t* p = text; *p != L'\0'; ++p) {
        if (*p < L'0' || *p > L'9') return false;
        const uint32_t digit = static_cast<uint32_t>(*p - L'0');
        if (value > (UINT32_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    out = value;
    return true;
}

inline bool parseFaultArg(const wchar_t* value, r5::LevelDrawFault& out) {
    if (!value || !value[0]) return false;
    if (std::wcscmp(value, L"shift") == 0) {
        out.kind = r5::LevelDrawFaultKind::Shift;
        out.omitOrdinal = 0;
        return true;
    }
    if (std::wcsncmp(value, L"omit:", 5) == 0) {
        uint32_t ordinal = 0;
        if (!parseCanonicalUint32(value + 5, ordinal)) return false;
        out.kind = r5::LevelDrawFaultKind::Omit;
        out.omitOrdinal = ordinal;
        return true;
    }
    return false;
}

inline void initOnce() {
    State& s = state();
    if (s.parsed) return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error command_line_parse_failed");
        return;
    }

    bool dirError = false;
    bool faultError = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_draw_dir") == 0) {
            if (s.enabled || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                dirError = true;
                break;
            }
            s.enabled = true;
            s.directory = argv[++i];
        } else if (std::wcscmp(argv[i], L"-level_draw_fault") == 0) {
            if (s.hasFault || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                faultError = true;
                break;
            }
            r5::LevelDrawFault parsedFault{};
            if (!parseFaultArg(argv[++i], parsedFault)) {
                faultError = true;
                break;
            }
            s.hasFault = true;
            s.options.fault = parsedFault;
        }
    }
    LocalFree(argv);

    if (dirError) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error invalid_level_draw_dir");
    } else if (faultError) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error invalid_level_draw_fault");
    } else if (s.hasFault && !s.enabled) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error level_draw_fault_requires_dir");
    } else if (s.hasFault && !g_r5_native) {
        s.configError = true;
        s.failed = true;
        Msg("LEVELDRAW error level_draw_fault_requires_r5");
    }
}

inline void logView(
    const level_view::View& view,
    unsigned sourceStaticCount,
    const level_view::ExclusionCounts& stats) {
    const char* tag = view.pip ? "pip" : "main";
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
    if (view.reticle.active) {
        const level_reticle::Stream& r = view.reticle;
        Msg("LEVELRETICLE %s frame=%u draws=%u in=%u disc=%u pass=%u exp=%u verts=%u clamp=%d digest=%016llx",
            tag, r.frame, r.counts.draws,
            r.counts.inputTriangles, r.counts.discardedTriangles,
            r.counts.passedTriangles, r.counts.expandedTriangles,
            r.counts.emittedVertices, r.clampActive ? 1 : 0,
            static_cast<unsigned long long>(level_reticle::digestStream(r)));
    }
    Msg("LEVELDRAW end %s %u", tag, static_cast<unsigned>(view.draws.size()));
}

inline void clearPendingPip(State& s) {
    s.hasPendingPip = false;
    s.pendingPipView = level_view::View{};
    s.pendingPipSourceStaticCount = 0;
    s.pendingPipStats = level_view::ExclusionCounts{};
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
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error missing_main_view");
        }
        return;
    }

    if (pip) {
        if (s.pipSubmitted) {
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error duplicate_pip_view");
            return;
        }
        s.activeFrame = frame;
    } else {
        if (!s.pipSubmitted || frame != s.activeFrame) {
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error missing_pip_view");
            return;
        }
        if (s.mainSubmitted) {
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error duplicate_main_view");
            return;
        }
    }

    const int playIdx = ImmersionReplay::PlayFrameIndex();
    if (playIdx < 0) {
        clearPendingPip(s);
        s.failed = true;
        Msg("LEVELDRAW error invalid_play_frame");
        return;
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

    // N8 M1 1A: fill the per-view frame record from the same identity the
    // header already carries. Only viewProjection is available at this
    // producer; view/projection stay zero until 1C supplies them separately.
    view.frameRecord.viewId = level_frame::viewId(pip);
    view.frameRecord.frame = frame;
    view.frameRecord.play = view.play;
    view.frameRecord.generation = 1;
    view.frameRecord.exposureGeneration = 1;
    view.frameRecord.width = width;
    view.frameRecord.height = height;
    std::memcpy(view.frameRecord.viewProjection, view.viewProjection, sizeof(view.frameRecord.viewProjection));
    view.frameRecord.jitterPhase = frame % view.frameRecord.jitterPeriod;
    level_frame::jitterOffset(view.frameRecord.jitterPhase, view.frameRecord.jitterPeriod,
                              view.frameRecord.jitterX, view.frameRecord.jitterY);
    view.frameRecord.historySlot = frame % level_frame::kHistorySlotsPerView;
    view.frameRecord.historyValid = false;

    std::string error;
    if (!level_view::validateViewHeader(view, error)) {
        clearPendingPip(s);
        s.failed = true;
        Msg("LEVELDRAW error %s", error.c_str());
        return;
    }

    unsigned sourceStaticCount = 0;
    level_view::ExclusionCounts stats{};
    if (!r4draw::collectStaticLevelView(pip, view, sourceStaticCount, stats, error)) {
        clearPendingPip(s);
        s.failed = true;
        Msg("LEVELDRAW error %s", error.c_str());
        return;
    }

    if (g_r5_native) {
        if (pip) {
            s.pendingPipView = std::move(view);
            s.pendingPipSourceStaticCount = sourceStaticCount;
            s.pendingPipStats = stats;
            s.hasPendingPip = true;
            s.pipSubmitted = true;
            return;
        }

        if (!s.hasPendingPip) {
            s.failed = true;
            Msg("LEVELDRAW error missing_pip_view");
            return;
        }

        if (s.options.fault.kind == r5::LevelDrawFaultKind::Omit) {
            uint32_t matches = 0;
            for (const level_view::Draw& d : view.draws) {
                if (d.ordinal == s.options.fault.omitOrdinal) {
                    ++matches;
                }
            }
            if (matches == 0) {
                clearPendingPip(s);
                s.failed = true;
                Msg("LEVELDRAW error fault_omit_ordinal_absent_%u", s.options.fault.omitOrdinal);
                return;
            }
            if (matches > 1) {
                clearPendingPip(s);
                s.failed = true;
                Msg("LEVELDRAW error fault_omit_ordinal_not_unique_%u", s.options.fault.omitOrdinal);
                return;
            }
        }

        if (!s.dirCreated) {
            if (!CreateDirectoryW(s.directory.c_str(), nullptr)) {
                clearPendingPip(s);
                s.failed = true;
                Msg("LEVELDRAW error create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
                return;
            }
            s.dirCreated = true;
        }

        if (!r5::enqueueLevelView(s.pendingPipView, s.options)) {
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error backend_rejected_pip");
            return;
        }
        if (!r5::enqueueLevelView(view, s.options)) {
            clearPendingPip(s);
            s.failed = true;
            Msg("LEVELDRAW error backend_rejected_main");
            return;
        }

        s.mainSubmitted = true;
        logView(s.pendingPipView, s.pendingPipSourceStaticCount, s.pendingPipStats);
        clearPendingPip(s);
        logView(view, sourceStaticCount, stats);
        if (s.options.fault.kind == r5::LevelDrawFaultKind::Omit) {
            Msg("LEVELDRAW_FAULT main omit %u", s.options.fault.omitOrdinal);
        } else if (s.options.fault.kind == r5::LevelDrawFaultKind::Shift) {
            Msg("LEVELDRAW_FAULT main shift 0.125");
        }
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

    if (!r4diag::submit(view, renderer)) {
        s.failed = true;
        Msg("LEVELDRAW error backend_rejected_%s", pip ? "pip" : "main");
        return;
    }

    if (pip) s.pipSubmitted = true;
    else s.mainSubmitted = true;
    logView(view, sourceStaticCount, stats);
}

} // namespace level_view_bridge

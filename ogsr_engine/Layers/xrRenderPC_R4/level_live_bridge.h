#pragma once
// N3 live producer. Included from R4 translation units after stdafx.h / r4.h.
// Collects the already-sorted immediate G-buffer static list and publishes one
// level_view::View per main or PiP world view. M2 also records the pass-0
// progressive slide windows (all shaders) and emits one LEVELLOD line for
// every accepted view, sampled or not.
// N4 M2 surface mode: with the exact -level_surface switch together with M1
// -level_materials and a valid N3 live or R4 live_control mode, the selected
// list extends to type 0 all materials and interleaves the type 2 actual
// nonempty windows exactly per the existing traversal. The mode is
// level_surface::instance().ready; a valid surface request without a ready
// surface catalog fails the view loudly once (LEVELIVE error) instead of
// silently falling back to the N3 scope. The six-word LEVELLOD digest,
// including zero-triangle windows, is unchanged.
// Authors: Grok 4.7 (Cursor); surface additions by GLM 5.3 Flash (Z.ai)

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <shellapi.h>

#include "../../Include/level_live.h"
#include "../../Include/level_surface.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../xrRenderDX10/r5_level_draw.h"
#include "r4_level_diagnostic.h"

extern ENGINE_API bool g_r5_native;
extern ENGINE_API int g_current_renderer;

namespace level_live_bridge {

struct Binding {
    uint32_t visual = 0;
    uint32_t generation = 0;
    uint32_t type = 0;
    uint32_t shaderId = 0;
    level_geometry::GeometryRef normal{};
    level_geometry::GeometryRef alternate{};
};

struct State {
    bool parsed = false;
    bool enabled = false;
    bool native = false;
    bool failed = false;
    bool collecting = false;
    bool open = false;
    bool rootCreated = false;
    uint32_t generation = 0;
    uint32_t frames[level_live::kMaxSampleFrames]{};
    uint32_t frameCount = 0;
    uint32_t createdPlays[level_live::kMaxSampleFrames]{};
    uint32_t createdCount = 0;
    std::wstring root;
    std::vector<level_view::Draw> draws;
    level_catalog::Fnv1a64 progressive{};
    uint32_t progressiveCount = 0;
    bool surfaceRequested = false; // valid -level_surface pairing parsed
    bool surfaceActive = false;    // latched per view while collecting
    std::unordered_map<const void*, Binding> visuals;
};

inline State& state() {
    static State s;
    return s;
}

inline void fail(const char* token) {
    State& s = state();
    if (s.failed) return;
    s.failed = true;
    s.collecting = false;
    Msg("LEVELIVE error %s", token ? token : "unknown");
}

inline void initOnce() {
    State& s = state();
    if (s.parsed) return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        fail("command_line_parse_failed");
        return;
    }

    bool live = false;
    bool control = false;
    bool sawCatalog = false;
    bool sawDir = false;
    bool sawFrames = false;
    bool sawSurface = false;
    bool sawMaterials = false;
    bool dirError = false;
    bool framesError = false;
    bool modeError = false;
    bool surfaceError = false;
    std::wstring directory;
    std::wstring framesText;

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_live") == 0) {
            if (live || control) {
                modeError = true;
                break;
            }
            live = true;
        } else if (std::wcscmp(argv[i], L"-level_live_control") == 0) {
            if (live || control) {
                modeError = true;
                break;
            }
            control = true;
        } else if (std::wcscmp(argv[i], L"-level_catalog") == 0) {
            sawCatalog = true;
        } else if (std::wcscmp(argv[i], L"-level_surface") == 0) {
            if (sawSurface) {
                surfaceError = true;
                break;
            }
            sawSurface = true;
        } else if (std::wcscmp(argv[i], L"-level_materials") == 0) {
            sawMaterials = true;
        } else if (std::wcscmp(argv[i], L"-level_live_dir") == 0) {
            if (sawDir || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                dirError = true;
                break;
            }
            sawDir = true;
            directory = argv[++i];
        } else if (std::wcscmp(argv[i], L"-level_live_frames") == 0) {
            if (sawFrames || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                framesError = true;
                break;
            }
            sawFrames = true;
            framesText = argv[++i];
        }
    }
    LocalFree(argv);

    if (modeError) {
        fail("invalid_level_live_switch");
        return;
    }
    if (dirError) {
        fail("invalid_level_live_dir");
        return;
    }
    if (framesError) {
        fail("invalid_level_live_frames");
        return;
    }
    if (surfaceError) {
        fail("invalid_level_surface_switch");
        return;
    }
    if (sawSurface && !sawMaterials) {
        fail("level_surface_requires_level_materials");
        return;
    }
    if (sawSurface && !live && !control) {
        fail("level_surface_requires_mode");
        return;
    }
    if (!live && !control) {
        if (sawDir || sawFrames) fail("level_live_args_require_mode");
        return;
    }
    if (live && !g_r5_native) {
        fail("level_live_requires_r5");
        return;
    }
    if (control && (g_r5_native || g_current_renderer == 5)) {
        fail("level_live_control_requires_r4");
        return;
    }
    if (control && !sawCatalog) {
        fail("level_live_control_requires_level_catalog");
        return;
    }
    if (sawDir != sawFrames) {
        fail("level_live_sample_requires_dir_and_frames");
        return;
    }

    if (sawFrames) {
        std::string narrow;
        narrow.reserve(framesText.size());
        for (wchar_t ch : framesText) {
            if (ch > 127) {
                fail("invalid_level_live_frames");
                return;
            }
            narrow.push_back(static_cast<char>(ch));
        }
        std::string error;
        if (!level_live::parseSampleFrames(narrow.c_str(), s.frames, level_live::kMaxSampleFrames, s.frameCount, error)) {
            fail(error.c_str());
            return;
        }
        s.root = std::move(directory);
    }

    s.native = live;
    s.enabled = true;
    s.surfaceRequested = sawSurface;
}

inline bool enabled() {
    initOnce();
    const State& s = state();
    return s.enabled && !s.failed;
}

inline bool collecting() {
    return state().collecting;
}

inline void onLevelLoad() {
    initOnce();
    State& s = state();
    if (!s.enabled || s.failed) return;
    if (!level_catalog::instance().active) {
        fail("catalog_not_active");
        return;
    }
    if (!s.visuals.empty()) {
        fail("visual_map_not_cleared");
        return;
    }
    if (s.generation == UINT32_MAX) {
        fail("generation_exhausted");
        return;
    }
    ++s.generation;
}

inline void onLevelUnload() {
    State& s = state();
    s.visuals.clear();
}

inline void noteVisual(
    const void* key,
    uint32_t visual,
    uint32_t type,
    uint32_t shaderId,
    const level_geometry::GeometryRef& normal,
    const level_geometry::GeometryRef& alternate) {
    initOnce();
    State& s = state();
    if (!s.enabled || s.failed) return;
    if (!key) {
        fail("null_visual_key");
        return;
    }
    if (s.generation == 0) {
        fail("invalid_generation");
        return;
    }
    if (s.visuals.find(key) != s.visuals.end()) {
        fail("duplicate_visual_key");
        return;
    }
    Binding binding{};
    binding.visual = visual;
    binding.generation = s.generation;
    binding.type = type;
    binding.shaderId = shaderId;
    binding.normal = normal;
    binding.alternate = alternate;
    s.visuals.emplace(key, binding);
}

inline void rejectScope() {
    fail("unexpected_gbuffer_scope");
}

inline void consider(const level_live::Candidate& in) {
    State& s = state();
    if (!s.collecting || s.failed) return;

    level_live::Identity identity{};
    level_view::Draw draw{};
    std::string error;
    const level_live::Outcome outcome =
        level_live::classify(level_catalog::instance(), in, identity, draw, error, s.surfaceActive);
    if (outcome == level_live::Outcome::Error) {
        fail(error.empty() ? "classify_failed" : error.c_str());
        return;
    }
    if (outcome != level_live::Outcome::Selected) return;

    if (identity.world != level_live::World::StaticIdentity ||
        identity.submesh != 0 ||
        identity.pass != 0 ||
        identity.set != level_geometry::GeomSet::normal ||
        identity.object != draw.visual ||
        identity.generation != s.generation ||
        identity.generation == 0) {
        fail("identity_mismatch");
        return;
    }
    if (s.draws.size() >= static_cast<size_t>(UINT32_MAX)) {
        fail("ordinal_overflow");
        return;
    }
    draw.ordinal = static_cast<uint32_t>(s.draws.size());
    s.draws.push_back(draw);
}

inline void considerProgressive(const void* key, level_live::ProgressiveQuery query) {
    State& s = state();
    if (!s.collecting || s.failed) return;
    if (!key) {
        fail("null_visual");
        return;
    }

    const auto it = s.visuals.find(key);
    if (it != s.visuals.end()) {
        const Binding& binding = it->second;
        query.hasBinding = true;
        query.object = binding.visual;
        query.generation = binding.generation;
        query.boundType = binding.type;
        query.boundShader = binding.shaderId;
        query.boundNormal = binding.normal;
    }

    level_live::ProgressiveDraw chosen{};
    std::string error;
    if (!level_live::selectProgressive(level_catalog::instance(), query, chosen, error, s.surfaceActive)) {
        fail(error.empty() ? "progressive_select_failed" : error.c_str());
        return;
    }
    if (query.generation != s.generation || s.generation == 0) {
        fail("identity_mismatch");
        return;
    }
    if (s.progressiveCount == UINT32_MAX) {
        fail("progressive_overflow");
        return;
    }
    level_live::hashProgressiveDraw(s.progressive, chosen);
    ++s.progressiveCount;

    // Surface mode: the actual nonempty window joins the selected list right
    // here, so type 0 and type 2 rows interleave exactly per the existing
    // traversal. Zero-triangle decisions stay LEVELLOD-only.
    if (s.surfaceActive && chosen.indexCount != 0) {
        if (s.draws.size() >= static_cast<size_t>(UINT32_MAX)) {
            fail("ordinal_overflow");
            return;
        }
        level_view::Draw draw = level_live::progressiveSurfaceDraw(query, chosen);
        draw.ordinal = static_cast<uint32_t>(s.draws.size());
        s.draws.push_back(draw);
    }
}

inline void beginGBuffer() {
    initOnce();
    State& s = state();
    s.draws.clear();
    s.progressive.reset();
    s.progressiveCount = 0;
    s.collecting = false;
    s.open = false;
    s.surfaceActive = false;
    if (!s.enabled || s.failed) return;
    if (s.surfaceRequested && !level_surface::instance().ready) {
        fail("level_surface_not_ready");
        return;
    }
    s.surfaceActive = s.surfaceRequested;
    s.open = true;
    s.collecting = true;
}

inline bool ensureSampleDirectory(uint32_t play, std::wstring& full) {
    State& s = state();
    if (!s.rootCreated) {
        if (!CreateDirectoryW(s.root.c_str(), nullptr)) {
            char token[64];
            std::snprintf(token, sizeof(token), "create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
            fail(token);
            return false;
        }
        s.rootCreated = true;
    }

    for (uint32_t i = 0; i < s.createdCount; ++i) {
        if (s.createdPlays[i] == play) {
            full = s.root + L"\\f" + std::to_wstring(play);
            return true;
        }
    }

    full = s.root + L"\\f" + std::to_wstring(play);
    if (!CreateDirectoryW(full.c_str(), nullptr)) {
        char token[64];
        std::snprintf(token, sizeof(token), "create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
        fail(token);
        return false;
    }
    if (s.createdCount >= level_live::kMaxSampleFrames) {
        fail("sample_directory_overflow");
        return false;
    }
    s.createdPlays[s.createdCount++] = play;
    return true;
}

inline void commit(
    CRender& renderer,
    bool pip,
    uint32_t frame,
    uint32_t width,
    uint32_t height,
    const float viewProjection[16],
    int64_t sector) {
    initOnce();
    State& s = state();
    const bool wasOpen = s.open;
    s.open = false;
    s.collecting = false;
    if (!wasOpen || !s.enabled || s.failed) {
        s.draws.clear();
        return;
    }

    const int playIdx = ImmersionReplay::PlayFrameIndex();
    const uint32_t play = playIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(playIdx);
    if (!level_catalog::instance().active) {
        s.draws.clear();
        return;
    }
    if (!level_catalog::instance().ready) {
        s.draws.clear();
        fail("catalog_not_ready");
        return;
    }
    if (s.generation == 0) {
        s.draws.clear();
        fail("invalid_generation");
        return;
    }

    if (!viewProjection) {
        s.draws.clear();
        fail("missing_view_projection");
        return;
    }

    level_view::View view{};
    view.pip = pip;
    view.frame = frame;
    view.play = play;
    view.width = width;
    view.height = height;
    std::memcpy(view.viewProjection, viewProjection, sizeof(view.viewProjection));
    view.draws = std::move(s.draws);
    s.draws.clear();

    const bool sampled = level_live::containsFrame(s.frames, s.frameCount, play);
    if (sampled) {
        std::wstring directory;
        if (!ensureSampleDirectory(play, directory)) return;
        view.directory = std::move(directory);
    }

    std::string error;
    if (!level_live::validateLiveHeader(view, sampled, error)) {
        fail(error.c_str());
        return;
    }

    if (s.native) {
        if (!r5::enqueueLiveView(view)) {
            fail(pip ? "backend_rejected_pip" : "backend_rejected_main");
            return;
        }
    } else if (sampled) {
        if (!r4diag::submit(view, renderer)) {
            fail(pip ? "backend_rejected_pip" : "backend_rejected_main");
            return;
        }
    }

    const std::string line = level_live::formatViewLine(
        view.frame, view.play, view.pip, sector, s.generation, view.width, view.height,
        view.draws.data(), view.draws.size(), view.viewProjection);
    Msg("%s", line.c_str());
    const std::string lodLine = level_live::formatLodLine(
        view.frame, view.pip, s.progressiveCount, s.progressive.state);
    Msg("%s", lodLine.c_str());
}

inline void fillBinding(const void* key, level_live::Candidate& candidate) {
    const State& s = state();
    const auto it = s.visuals.find(key);
    if (it == s.visuals.end()) return;
    const Binding& binding = it->second;
    candidate.hasBinding = true;
    candidate.object = binding.visual;
    candidate.generation = binding.generation;
    candidate.boundType = binding.type;
    candidate.boundShader = binding.shaderId;
    candidate.boundNormal = binding.normal;
}

} // namespace level_live_bridge

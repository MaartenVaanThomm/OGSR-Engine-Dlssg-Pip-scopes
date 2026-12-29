#pragma once
#include "../../Include/r5_diag_gate.h"
// N3 live-mode gate: true only on a native renderer started with the exact
// case-sensitive -level_live token. The token parse is cached once; the
// g_r5_native check stays live so late renderer selection is honoured.
// Included from main-thread translation units after stdafx.h.

#include <cwchar>
#include <shellapi.h>

extern ENGINE_API bool g_r5_native;

namespace r5 {

// N8 M1 legacy N7 regression mode: exact -level_legacy_n7 token. Bypasses
// N8 jitter and the downstream N8 passes so the frozen pre-N8 checker pins
// run against the original reduced path. Never set for real N8 tests.
inline bool legacyN7Mode() {
    static const bool token = [] {
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv) return false;
        for (int i = 1; i < argc; ++i) {
            if (std::wcscmp(argv[i], L"-level_legacy_n7") == 0) {
                LocalFree(argv);
                return true;
            }
        }
        LocalFree(argv);
        return false;
    }();
    return token;
}

inline bool liveStaticMode() {
    static const bool levelLiveToken = [] {
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv) return false;
        for (int i = 1; i < argc; ++i) {
            if (std::wcscmp(argv[i], L"-level_live") == 0) {
                LocalFree(argv);
                return true;
            }
        }
        LocalFree(argv);
        return false;
    }();
    return g_r5_native && levelLiveToken;
}

} // namespace r5

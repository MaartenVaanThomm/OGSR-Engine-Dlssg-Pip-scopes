#include "r5_scene.h"
#include "../../Include/r5_diag_gate.h"
#include <shellapi.h>
#include <cwchar>

namespace r5 {
bool yardActive = false;
bool yardTest = false;
bool yardBench = false;
unsigned yardFrame = 0;
wchar_t samplePath[1024]{};

// Test and timed modes are exclusive. Neither captures the desktop. On an
// interactive launch Esc exits, and the camera loops every 600 frames.
void configureYard()
{
    int argc = 0;
    auto args = r5_diag_gate::argv(&argc);
    if (!args) return;
    for (int i = 1; i < argc; ++i) {
        if (!_wcsicmp(args[i],L"-r5_yard")) yardActive = true;
        if (!_wcsicmp(args[i],L"-r5_yard_test")) yardTest = true;
        if (!_wcsicmp(args[i],L"-r5_yard_bench")) yardBench = true;
    }
    LocalFree(args);
    yardActive |= yardTest || yardBench;
}

void prepareSample()
{
    samplePath[0] = 0;
    if (!yardTest || (yardFrame != 40 && yardFrame != 120 && yardFrame != 220)) return;
    wchar_t prefix[960]{};
    const DWORD n = r5_diag_gate::envW(L"OGSR_R5_PIXELS", prefix, 960);
    if (n && n < 960) swprintf_s(samplePath, L"%ls.%u.rgba", prefix, yardFrame);
}
}

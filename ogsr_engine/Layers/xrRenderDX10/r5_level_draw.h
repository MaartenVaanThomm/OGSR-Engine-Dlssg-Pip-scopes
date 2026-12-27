#pragma once

#include <cstdint>

#include "../../Include/level_view.h"

namespace r5
{

enum class LevelDrawFaultKind : std::uint8_t
{
    None = 0,
    Omit,
    Shift,
};

struct LevelDrawFault
{
    LevelDrawFaultKind kind = LevelDrawFaultKind::None;
    std::uint32_t omitOrdinal = 0;
};

struct LevelDrawOptions
{
    LevelDrawFault fault{};
};

bool enqueueLevelView(const level_view::View& view, const LevelDrawOptions& options = {});

// N3 live producer. Returns true only after the complete view is copied into
// bounded backend-owned storage. An accepted sampled view has a non-empty
// directory; an empty directory records no image evidence.
void discardOrphanLiveViews();
// Highest per-frame upload arena use and its page count since start.
void levelArenaPeak(unsigned long long& bytes, unsigned& pages);
unsigned long long levelArenaLast(); // use of the last recorded frame
bool enqueueLiveView(const level_view::View& view);

// N8 M1 GA crash diagnostic: after a failed enqueueLiveView, the first
// rejecting guard name, its draw ordinal (-1 when none), and the sticky
// HRESULT the backend poisoned with.
void liveRejectInfo(const char** guard, int* ordinal, long* hr);

struct LevelLivePresent
{
    std::uint32_t deviceFrame = 0;
    std::uint32_t playFrame = 0;
    std::uint32_t mainDraws = 0;
    std::uint64_t mainDigest = 0;
    bool hasPip = false;
    std::uint32_t pipDraws = 0;
    std::uint64_t pipDigest = 0;
    // N8 M1 fix F2: latest folded per-frame exposure (LEVELGRADE).
    bool exposureValid = false;
    std::uint32_t exposureFrame = 0;
    std::uint32_t exposureGeneration = 0;
    float exposureMeasured = 0.f;
    float exposureAdapted = 0.f;
    float exposureScale = 1.f;
};

// Consumes the receipt of the latest successful live Present. Returns false
// when the preceding present used the legacy compose/import path.
bool takeLivePresent(LevelLivePresent& out);

} // namespace r5

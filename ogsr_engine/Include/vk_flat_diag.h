#pragma once
// N6.4 bounded flat UI reference diagnostics: portable selection and per-draw rows.
// Standard library plus level_ui.h only, covered by tests/test_vk_flat_save.cpp.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026; baseline
// corrected (first captured frame, not first unregistered) by the same model, same day.
//
// Log grammar (deliberately not the LEVELUI prefix, so strict older parsers ignore it):
//   VKUIDIAG dev=%u registered=%u draws=%u logged=%u
//   VKUIDRAW dev=%u ord=%u digest=%016llx name=%016llx image=%016llx
// One VKUIDIAG header per logged frame, then `logged` VKUIDRAW rows in issue order.
// digest is FNV-1a 64 over the draw's own level_ui::receipt words (its 14-word header, with
// the frame ordinal, plus 5 words per vertex); name and image are the receipt's FNV-1a 64
// values (name bytes, image rgba bytes; both zero for a Reticle). Nothing is mutated.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "level_ui.h"

namespace vk_flat_diag
{
constexpr uint32_t kMaxDraws = 128u;      // VKUIDRAW rows per frame
constexpr uint32_t kMaxTransitions = 3u;  // load_screen_renderer.b_registered changes per process

// Decides which captured frames log. The FIRST captured flat frame always logs, whatever its
// `registered` value: it is the first flat game HUD, which can still have the loading screen
// registered (registered=1, typically dev 29). After it, a frame logs when `registered` differs
// from the previous captured frame, for the first three transitions only. At most 1 + 3 logged
// frames per process; the typical save sequence [1,0,1,0] logs all four.
class Tracker
{
public:
    bool observe(bool registered)
    {
        bool log = false;
        if (!seen_)
        {
            log = true;
        }
        else if (registered != last_ && transitions_ < kMaxTransitions)
        {
            ++transitions_;
            log = true;
        }
        seen_ = true;
        last_ = registered;
        if (log)
            ++logged_;
        return log;
    }
    uint32_t transitions() const { return transitions_; }
    uint32_t logged() const { return logged_; }

private:
    bool seen_ = false;
    bool last_ = false;
    uint32_t transitions_ = 0;
    uint32_t logged_ = 0;
};

struct Row
{
    uint32_t ord;
    uint64_t digest;
    uint64_t name;
    uint64_t image;
};

// Splits level_ui::receipt(frame) into per-draw rows (at most `limit`). Returns the total draw
// count through `total` and false only when the receipt does not parse (never for a frame the
// collector produced).
inline bool rows(const level_ui::Frame& frame, uint32_t limit, std::vector<Row>& out, uint32_t& total)
{
    out.clear();
    total = 0;
    const std::vector<uint32_t> words = level_ui::receipt(frame);
    size_t pos = 0;
    constexpr size_t kHeader = 14u;
    constexpr size_t kVertexWords = 5u;
    while (pos < words.size())
    {
        if (words.size() - pos < kHeader)
            return false;
        const size_t vertices = words[pos + 13];
        const size_t length = kHeader + vertices * kVertexWords;
        if (vertices > words.size() || words.size() - pos < length)
            return false;
        if (out.size() < limit)
        {
            uint64_t state = level_ui::detail::kFnvOffsetBasis;
            for (size_t i = 0; i < length; ++i)
                level_ui::detail::fnvU32(state, words[pos + i]);
            Row row{};
            row.ord = words[pos];
            row.digest = state;
            row.name = static_cast<uint64_t>(words[pos + 7]) | (static_cast<uint64_t>(words[pos + 8]) << 32);
            row.image = static_cast<uint64_t>(words[pos + 11]) | (static_cast<uint64_t>(words[pos + 12]) << 32);
            out.push_back(row);
        }
        ++total;
        pos += length;
    }
    return true;
}
// Shutdown check of the selected-frame archive (Claude Sonnet 5.6). It was
// requested only if a flat frame reached the bridge: a run that submitted none
// (module not loaded, a route without flat frames) is not an incomplete archive.
inline bool incompleteSelection(bool failed, bool requested, uint32_t archived, uint32_t expected) noexcept
{
    return !failed && requested && archived != expected;
}
} // namespace vk_flat_diag

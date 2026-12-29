#include "mini_test.h"

#include "../ogsr_engine/Include/level_ui.h"
#include "../ogsr_engine/Include/vk_flat_diag.h"
#include "../ogsr_engine/Include/vk_flat_save.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// CPU-only tests for the N6.4 console-save thumbnail queue and the bounded flat UI reference
// diagnostics (ogsr_engine/Include/vk_flat_save.h, vk_flat_diag.h). No engine, Vulkan,
// DirectXTex or file system.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.

namespace
{
const char* kSave = "C:\\Users\\x\\AppData\\Roaming\\appdata\\savedgames\\slot_fresh.dds";

level_ui::Draw artwork(const std::string& name, uint8_t fill, size_t triangles = 2)
{
    level_ui::Draw d;
    d.role = level_ui::Role::Artwork;
    d.name = name;
    auto image = std::make_shared<level_ui::Image>();
    image->width = 2;
    image->height = 2;
    image->rgba.assign(16, fill);
    image->hash = level_ui::hashBytes(image->rgba.data(), image->rgba.size());
    d.image = image;
    d.clip[2] = 64;
    d.clip[3] = 64;
    for (size_t i = 0; i < triangles * 3; ++i)
    {
        level_ui::Vertex v;
        v.x = static_cast<float>(i);
        v.y = static_cast<float>(i) * 2.0f;
        v.color = 0xFF000000u | static_cast<uint32_t>(i);
        v.u = 0.25f;
        v.v = 0.75f;
        d.vertices.push_back(v);
    }
    return d;
}

level_ui::Draw reticle()
{
    level_ui::Draw d;
    d.role = level_ui::Role::Reticle;
    d.clip[2] = 64;
    d.clip[3] = 64;
    d.vertices.resize(2);
    d.vertices[1].x = 3.0f;
    return d;
}

level_ui::Frame frameOf(std::vector<level_ui::Draw> draws)
{
    level_ui::Frame f;
    f.deviceFrame = 7;
    f.width = 64;
    f.height = 64;
    f.draws = std::move(draws);
    return f;
}
} // namespace

TEST(VkFlatSave, ForgetOnlyOverwrittenPreviewWhileDrawRetainsImage)
{
    auto preview = std::make_shared<level_ui::Image>();
    preview->rgba.resize(16);
    auto other = std::make_shared<level_ui::Image>();
    other->rgba.resize(8);
    std::unordered_map<std::string, std::shared_ptr<const level_ui::Image>> cache{
        {"stalker - quicksave", preview}, {"other", other}};
    uint64_t bytes = 24;
    const auto draw = cache.at("stalker - quicksave");
    preview.reset();
    vk_flat_save::forgetPreview(cache, bytes, "stalker - quicksave");
    CHECK(cache.size() == 1 && cache.at("other") == other);
    CHECK(bytes == 8);
    CHECK(draw->rgba.size() == 16 && draw.use_count() == 1);
    vk_flat_save::forgetPreview(cache, bytes, "stalker - quicksave");
    CHECK(bytes == 8);
}

TEST(VkFlatSave, AcceptsRealisticSavePaths)
{
    CHECK(vk_flat_save::validPath(kSave));
    CHECK(vk_flat_save::validPath("D:/saves/a.DDS"));
    CHECK(vk_flat_save::validPath("\\\\server\\share\\saves\\a.dds"));
}

TEST(VkFlatSave, RejectsUnsafePaths)
{
    CHECK(!vk_flat_save::validPath(""));
    CHECK(!vk_flat_save::validPath("slot.dds"));                  // relative
    CHECK(!vk_flat_save::validPath("saves\\slot.dds"));           // relative
    CHECK(!vk_flat_save::validPath("C:slot.dds"));                // drive relative
    CHECK(!vk_flat_save::validPath("C:\\saves\\slot.sav"));       // wrong extension
    CHECK(!vk_flat_save::validPath("C:\\saves\\.dds"));           // empty base name
    CHECK(!vk_flat_save::validPath("C:\\saves\\..\\slot.dds"));   // parent component
    CHECK(!vk_flat_save::validPath("C:\\saves\\slot.dds:evil"));  // stream
    CHECK(!vk_flat_save::validPath("C:\\saves\\sl*t.dds"));       // wildcard
    CHECK(!vk_flat_save::validPath("C:\\saves\\sl\x01" "ot.dds"));  // control char
    CHECK(!vk_flat_save::validPath("\\\\?\\C:\\saves\\slot.dds")); // device namespace
    CHECK(!vk_flat_save::validPath("C:\\" + std::string(600, 'a') + ".dds"));
}

TEST(VkFlatSave, QueueIsOneShotAndRejectsDuplicates)
{
    vk_flat_save::Queue q;
    std::string out;
    CHECK(!q.pending());
    CHECK(!q.take(out));
    CHECK(q.request(kSave) == vk_flat_save::Request::Queued);
    CHECK(q.pending());
    CHECK(q.request("C:\\other\\b.dds") == vk_flat_save::Request::Duplicate);
    CHECK(q.take(out));
    CHECK(out == kSave);
    CHECK(!q.pending());
    CHECK(!q.take(out)); // consumed once
    CHECK(q.requested() == 1u);
    CHECK(q.consumed() == 1u);
    CHECK(q.request("C:\\other\\b.dds") == vk_flat_save::Request::Queued); // a later save is allowed
    CHECK(q.pending());
}

TEST(VkFlatSave, InvalidRequestDoesNotQueue)
{
    vk_flat_save::Queue q;
    CHECK(q.request(nullptr) == vk_flat_save::Request::Invalid);
    CHECK(q.request("relative.dds") == vk_flat_save::Request::Invalid);
    CHECK(!q.pending());
    CHECK(q.requested() == 0u);
}

TEST(VkFlatSave, SourceExtentAndOpaqueCopy)
{
    size_t bytes = 99;
    CHECK(!vk_flat_save::sourceBytes(0, 10, bytes));
    CHECK(bytes == 0u);
    CHECK(!vk_flat_save::sourceBytes(10, 16385, bytes));
    CHECK(vk_flat_save::sourceBytes(1920, 1080, bytes));
    CHECK(bytes == static_cast<size_t>(1920) * 1080 * 4);

    const std::vector<uint8_t> src = {1, 2, 3, 0, 4, 5, 6, 7};
    std::vector<uint8_t> out;
    vk_flat_save::opaqueCopy(src.data(), src.size(), out);
    const std::vector<uint8_t> expected = {1, 2, 3, 0xFF, 4, 5, 6, 0xFF};
    CHECK(out == expected);
    CHECK(src[3] == 0u); // the source is not touched
    CHECK(vk_flat_save::archiveFile(398) == "d398.rgba");
}

TEST(VkFlatDiag, LogsFirstCapturedFrameEvenWhenRegistered)
{
    vk_flat_diag::Tracker t;
    CHECK(t.observe(true));   // first captured frame (loading screen still registered): logs
    CHECK(!t.observe(true));
    CHECK(t.observe(false));  // transition 1
    CHECK(!t.observe(false));
    CHECK(t.observe(true));   // transition 2
    CHECK(t.observe(false));  // transition 3
    CHECK(!t.observe(true));  // transition 4: over the cap
    CHECK(!t.observe(false));
    CHECK(t.transitions() == 3u);
    CHECK(t.logged() == 4u);
}

TEST(VkFlatDiag, TypicalSaveSequenceLogsAllFour)
{
    vk_flat_diag::Tracker t;
    CHECK(t.observe(true));
    CHECK(t.observe(false));
    CHECK(t.observe(true));
    CHECK(t.observe(false));
    CHECK(!t.observe(false));
    CHECK(t.logged() == 4u);
}

TEST(VkFlatDiag, WarmBaselineLogsOnceAndIsBounded)
{
    vk_flat_diag::Tracker t;
    CHECK(t.observe(false)); // first captured frame is already unregistered
    CHECK(!t.observe(false));
    uint32_t extra = 0;
    for (int i = 0; i < 20; ++i)
        extra += t.observe(i % 2 == 0) ? 1u : 0u;
    CHECK(extra == 3u);
    CHECK(t.logged() == 4u); // upper bound: 1 first frame + 3 transitions
}

TEST(VkFlatDiag, RowsMatchReceiptAndStayBounded)
{
    const level_ui::Frame one = frameOf({artwork("ui\\a", 7)});
    std::vector<vk_flat_diag::Row> rows;
    uint32_t total = 0;
    CHECK(vk_flat_diag::rows(one, 128, rows, total));
    CHECK(total == 1u && rows.size() == 1u);
    CHECK(rows[0].ord == 0u);
    CHECK(rows[0].digest == level_ui::digest(one)); // a single draw's digest is the frame digest
    CHECK(rows[0].name == level_ui::hashBytes("ui\\a", 4));
    CHECK(rows[0].image == one.draws[0].image->hash);

    // Mixed frame: reticle has zero name and image identities and its own digest.
    const level_ui::Frame mixed = frameOf({artwork("ui\\a", 7), reticle(), artwork("ui\\b", 9, 4)});
    CHECK(vk_flat_diag::rows(mixed, 128, rows, total));
    CHECK(total == 3u && rows.size() == 3u);
    CHECK(rows[1].ord == 1u && rows[1].name == 0u && rows[1].image == 0u);
    CHECK(rows[2].ord == 2u && rows[2].name == level_ui::hashBytes("ui\\b", 4));
    CHECK(rows[0].digest != rows[2].digest);

    // Repeating the same frame gives identical rows (validators compare repeats).
    std::vector<vk_flat_diag::Row> again;
    uint32_t againTotal = 0;
    CHECK(vk_flat_diag::rows(mixed, 128, again, againTotal));
    CHECK(againTotal == total && again.size() == rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
        CHECK(again[i].digest == rows[i].digest && again[i].name == rows[i].name && again[i].image == rows[i].image);

    // Cap: 130 draws -> 128 rows, total still 130, ordinals 0..127 in order.
    std::vector<level_ui::Draw> many;
    for (int i = 0; i < 130; ++i)
        many.push_back(artwork("ui\\n" + std::to_string(i), static_cast<uint8_t>(i)));
    CHECK(vk_flat_diag::rows(frameOf(many), vk_flat_diag::kMaxDraws, rows, total));
    CHECK(total == 130u && rows.size() == 128u);
    CHECK(rows.front().ord == 0u && rows.back().ord == 127u);

    // Empty frame: valid, zero rows.
    CHECK(vk_flat_diag::rows(frameOf({}), 128, rows, total));
    CHECK(total == 0u && rows.empty());
}

TEST(VkFlatDiag, IncompleteSelectionNeedsARequestedArchive)
{
    using vk_flat_diag::incompleteSelection;
    CHECK(incompleteSelection(false, true, 0, 3));
    CHECK(incompleteSelection(false, true, 2, 3));
    CHECK(!incompleteSelection(false, true, 3, 3));
    CHECK(!incompleteSelection(false, false, 0, 3)); // no flat frame reached the bridge
    CHECK(!incompleteSelection(true, true, 0, 3));   // already reported as a failure
    CHECK(!incompleteSelection(false, true, 0, 0));  // interactive: nothing selected
}

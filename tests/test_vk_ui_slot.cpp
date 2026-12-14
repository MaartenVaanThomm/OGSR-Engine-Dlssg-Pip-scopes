#include "mini_test.h"
#include "../ogsr_engine/Include/vk_ui_slot.h"

#include <cstdint>
#include <limits>
#include <optional>

// N5.2 UI slot claim predicate tests by Gemini 4 Hydrogen (Medium), December 2026.

namespace
{
constexpr uint64_t kMaxSerial = std::numeric_limits<uint64_t>::max();
}

TEST(VkUiSlot, RejectsZeroSlotCountAndHandlesZeroSerial)
{
    CHECK(!vk_ui_slot::canClaimSlot(std::nullopt, 0, 0));
    CHECK(!vk_ui_slot::canClaimSlot(0, 2, 0));
    CHECK(vk_ui_slot::canClaimSlot(std::nullopt, 0, 2));
    CHECK(!vk_ui_slot::canClaimSlot(0, 0, 2));
    CHECK(vk_ui_slot::canClaimSlot(0, 2, 2));
}

TEST(VkUiSlot, RejectsDuplicateAndRegressionAndWrap)
{
    // Duplicate serials (including active-slot premature reuse control)
    CHECK(!vk_ui_slot::canClaimSlot(26, 26, 2));
    CHECK(!vk_ui_slot::canClaimSlot(214, 214, 2));
    CHECK(!vk_ui_slot::canClaimSlot(kMaxSerial, kMaxSerial, 2));

    // Regressions / stale serials (even when delta mod slotCount would be 0)
    CHECK(!vk_ui_slot::canClaimSlot(26, 24, 2));
    CHECK(!vk_ui_slot::canClaimSlot(26, 25, 2));
    CHECK(!vk_ui_slot::canClaimSlot(26, 0, 2));

    // Unsigned 64-bit wraparound must be rejected as non-increasing
    CHECK(!vk_ui_slot::canClaimSlot(kMaxSerial, 0, 2));
    CHECK(!vk_ui_slot::canClaimSlot(kMaxSerial, 1, 2));
    CHECK(!vk_ui_slot::canClaimSlot(kMaxSerial - 1, 0, 2));
}

TEST(VkUiSlot, AcceptsMultiplesAndRejectsWrongParityForSkippedSlots)
{
    // 2-slot rotation
    CHECK(vk_ui_slot::canClaimSlot(2, 4, 2));
    CHECK(vk_ui_slot::canClaimSlot(2, 6, 2));
    CHECK(vk_ui_slot::canClaimSlot(2, 200, 2));
    CHECK(!vk_ui_slot::canClaimSlot(2, 3, 2));
    CHECK(!vk_ui_slot::canClaimSlot(2, 5, 2));

    // 3-slot rotation
    CHECK(vk_ui_slot::canClaimSlot(std::nullopt, 1, 3));
    CHECK(vk_ui_slot::canClaimSlot(1, 4, 3));
    CHECK(vk_ui_slot::canClaimSlot(1, 7, 3));
    CHECK(!vk_ui_slot::canClaimSlot(1, 5, 3));
    CHECK(!vk_ui_slot::canClaimSlot(1, 6, 3));

    // 1-slot rotation
    CHECK(vk_ui_slot::canClaimSlot(5, 6, 1));
    CHECK(vk_ui_slot::canClaimSlot(5, 100, 1));
    CHECK(!vk_ui_slot::canClaimSlot(5, 5, 1));
}

TEST(VkUiSlot, HandlesHugeSerialValuesWithoutOverflow)
{
    CHECK(vk_ui_slot::canClaimSlot(std::nullopt, kMaxSerial, 2));
    CHECK(vk_ui_slot::canClaimSlot(0, kMaxSerial - 1, 2));
    CHECK(!vk_ui_slot::canClaimSlot(0, kMaxSerial, 2));
    CHECK(vk_ui_slot::canClaimSlot(kMaxSerial - 4, kMaxSerial, 2));
    CHECK(!vk_ui_slot::canClaimSlot(kMaxSerial - 3, kMaxSerial, 2));
}

TEST(VkUiSlot, ReloadPilotUiWorldUiTransition)
{
    constexpr uint32_t kSlotCount = 2;
    std::optional<uint64_t> slots[kSlotCount];

    // First UI pass: serials 0..27
    for (uint64_t serial = 0; serial <= 27; ++serial)
    {
        const uint32_t slot = static_cast<uint32_t>(serial % kSlotCount);
        CHECK(vk_ui_slot::canClaimSlot(slots[slot], serial, kSlotCount));
        slots[slot] = serial;
    }
    CHECK_EQ(*slots[0], 26ULL);
    CHECK_EQ(*slots[1], 27ULL);

    // World pass consumes presenter serials 28..213, then disconnects cleanly.
    // Next UI frame arrives at serial 214 on slot 0 (delta = 188, multiple of 2).
    CHECK(vk_ui_slot::canClaimSlot(slots[0], 214, kSlotCount));
    slots[0] = 214;

    // Premature reuse / duplicate on active slot 214 must still be rejected.
    CHECK(!vk_ui_slot::canClaimSlot(slots[0], 214, kSlotCount));

    // Wrong-slot parity on slot 0 must be rejected.
    CHECK(!vk_ui_slot::canClaimSlot(slots[0], 215, kSlotCount));

    // Next UI frame arrives at serial 215 on slot 1 (delta = 188, multiple of 2).
    CHECK(vk_ui_slot::canClaimSlot(slots[1], 215, kSlotCount));
    slots[1] = 215;
}

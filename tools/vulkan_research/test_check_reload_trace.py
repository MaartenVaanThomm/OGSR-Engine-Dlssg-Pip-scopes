"""Synthetic positive and negative tests for check_reload_trace.py.

Gemini 4 Hydrogen Medium, December 2026. CPU only.
"""

from __future__ import annotations

import re
import tempfile
import unittest
from pathlib import Path

from check_reload_trace import (
    EXPECTED_ALLOC_BATCHES,
    EXPECTED_SURFACE_MAX_SETS,
    EXPECTED_SURFACE_SIZES,
    TraceEvent,
    format_report,
    main,
    parse_trace_events,
    validate_events,
)


def _h(idx: int) -> bytes:
    return f"{idx:016X}".encode("ascii")


def _build_compact_events(
    generations: int = 3,
    *,
    level_uploads_per_gen: int = 4,
    referenced_per_gen: int = 2,
) -> list[TraceEvent]:
    """Build a valid compact TraceEvent sequence for N generations."""
    events: list[TraceEvent] = []
    seq = 0

    def add(func: str, **kwargs) -> None:
        nonlocal seq
        seq += 1
        events.append(TraceEvent(seq=seq, func=func, **kwargs))

    add("vkCreateDevice", result="VK_SUCCESS")
    swap_img = _h(0x1000)
    swap_view = _h(0x1100)
    add("vkGetSwapchainImagesKHR", result="VK_SUCCESS", sets=(swap_img,))
    add("vkCreateImageView", result="VK_SUCCESS", image=swap_img, image_view=swap_view)

    # Per-frame pool (not a surface pool)
    frame_pool = _h(0x2000)
    add(
        "vkCreateDescriptorPool",
        result="VK_SUCCESS",
        pool=frame_pool,
        max_sets=64,
        pool_sizes={"VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER": 64},
    )

    handle_base = 0x10000
    for g in range(generations):
        base = handle_base + g * 0x10000
        imgs = [_h(base + i) for i in range(level_uploads_per_gen)]
        views = [_h(base + 0x1000 + i) for i in range(referenced_per_gen)]

        for i, img in enumerate(imgs):
            add("vkCreateImage", result="VK_SUCCESS", image=img)
            add("vkCmdCopyBufferToImage", image=img)
            if i < referenced_per_gen:
                add("vkCreateImageView", result="VK_SUCCESS", image=img, image_view=views[i])

        pool = _h(base + 0x2000)
        add(
            "vkCreateDescriptorPool",
            result="VK_SUCCESS",
            pool=pool,
            max_sets=EXPECTED_SURFACE_MAX_SETS,
            pool_sizes=dict(EXPECTED_SURFACE_SIZES),
        )
        sets_a = tuple(_h(base + 0x3000 + i) for i in range(EXPECTED_ALLOC_BATCHES[0]))
        sets_b = tuple(_h(base + 0x4000 + i) for i in range(EXPECTED_ALLOC_BATCHES[1]))
        add("vkAllocateDescriptorSets", result="VK_SUCCESS", pool=pool, sets=sets_a)
        add("vkAllocateDescriptorSets", result="VK_SUCCESS", pool=pool, sets=sets_b)

        writes = tuple((sets_a[i], (views[i],)) for i in range(referenced_per_gen))
        add("vkUpdateDescriptorSets", writes=writes)
        add("vkCmdBindDescriptorSets", sets=(sets_a[0], sets_b[0]))
        add("vkDeviceWaitIdle", result="VK_SUCCESS")
        add("vkDestroyDescriptorPool", pool=pool)

        for v in views:
            add("vkDestroyImageView", image_view=v)
        for img in imgs:
            add("vkDestroyImage", image=img)

    add("vkDeviceWaitIdle", result="VK_SUCCESS")
    add("vkDestroyDescriptorPool", pool=frame_pool)
    add("vkDestroyImageView", image_view=swap_view)
    add("vkDestroyDevice")
    return events


def _render_synthetic_api_dump(events: list[TraceEvent]) -> str:
    """Render compact TraceEvents into VK_LAYER_LUNARG_api_dump text format."""
    lines: list[str] = []
    for i, ev in enumerate(events):
        lines.append(f"Thread 0, Frame {i}:")
        fn = ev.func
        if fn == "vkCreateDevice":
            lines.append("vkCreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice) returns VkResult VK_SUCCESS (0):")
        elif fn == "vkDestroyDevice":
            lines.append("vkDestroyDevice(device, pAllocator) returns void:")
        elif fn == "vkGetSwapchainImagesKHR":
            lines.append("vkGetSwapchainImagesKHR(device, swapchain, pSwapchainImageCount, pSwapchainImages) returns VkResult VK_SUCCESS (0):")
            for j, s in enumerate(ev.sets):
                lines.append(f"        pSwapchainImages[{j}]:             VkImage = {s.decode('ascii')}")
        elif fn == "vkCreateDescriptorPool":
            lines.append(f"vkCreateDescriptorPool(device, pCreateInfo, pAllocator, pDescriptorPool) returns VkResult {ev.result} (0):")
            lines.append(f"        maxSets:                        uint32_t = {ev.max_sets}")
            lines.append(f"        poolSizeCount:                  uint32_t = {len(ev.pool_sizes)}")
            for j, (t, c) in enumerate(ev.pool_sizes.items()):
                lines.append(f"            pPoolSizes[{j}]:                  const VkDescriptorPoolSize = 0000000000000000:")
                lines.append(f"                type:                           VkDescriptorType = {t} (1)")
                lines.append(f"                descriptorCount:                uint32_t = {c}")
            lines.append(f"    pDescriptorPool:                VkDescriptorPool* = {ev.pool.decode('ascii')}")
        elif fn == "vkDestroyDescriptorPool":
            lines.append("vkDestroyDescriptorPool(device, descriptorPool, pAllocator) returns void:")
            lines.append(f"    descriptorPool:                 VkDescriptorPool = {ev.pool.decode('ascii')}")
        elif fn == "vkAllocateDescriptorSets":
            lines.append(f"vkAllocateDescriptorSets(device, pAllocateInfo, pDescriptorSets) returns VkResult {ev.result} (0):")
            lines.append(f"        descriptorPool:                 VkDescriptorPool = {ev.pool.decode('ascii')}")
            lines.append(f"        descriptorSetCount:             uint32_t = {len(ev.sets)}")
            for j, s in enumerate(ev.sets):
                lines.append(f"        pDescriptorSets[{j}]:             VkDescriptorSet = {s.decode('ascii')}")
        elif fn == "vkUpdateDescriptorSets":
            lines.append("vkUpdateDescriptorSets(device, descriptorWriteCount, pDescriptorWrites, descriptorCopyCount, pDescriptorCopies) returns void:")
            for j, (ds, ivs) in enumerate(ev.writes):
                lines.append(f"        pDescriptorWrites[{j}]:           const VkWriteDescriptorSet = 0000000000000000:")
                lines.append(f"            dstSet:                         VkDescriptorSet = {ds.decode('ascii')}")
                for k, iv in enumerate(ivs):
                    lines.append(f"                pImageInfo[{k}]:                  const VkDescriptorImageInfo = 0000000000000000:")
                    lines.append(f"                    imageView:                      VkImageView = {iv.decode('ascii')}")
        elif fn == "vkCmdBindDescriptorSets":
            lines.append("vkCmdBindDescriptorSets(commandBuffer, pipelineBindPoint, layout, firstSet, descriptorSetCount, pDescriptorSets, dynamicOffsetCount, pDynamicOffsets) returns void:")
            for j, s in enumerate(ev.sets):
                lines.append(f"        pDescriptorSets[{j}]:             const VkDescriptorSet = {s.decode('ascii')}")
        elif fn == "vkDeviceWaitIdle":
            lines.append(f"vkDeviceWaitIdle(device) returns VkResult {ev.result} (0):")
        elif fn == "vkCreateImage":
            lines.append(f"vkCreateImage(device, pCreateInfo, pAllocator, pImage) returns VkResult {ev.result} (0):")
            lines.append(f"    pImage:                         VkImage* = {ev.image.decode('ascii')}")
        elif fn == "vkDestroyImage":
            lines.append("vkDestroyImage(device, image, pAllocator) returns void:")
            lines.append(f"    image:                          VkImage = {ev.image.decode('ascii')}")
        elif fn == "vkCreateImageView":
            lines.append(f"vkCreateImageView(device, pCreateInfo, pAllocator, pView) returns VkResult {ev.result} (0):")
            lines.append(f"        image:                          VkImage = {ev.image.decode('ascii')}")
            lines.append(f"    pView:                          VkImageView* = {ev.image_view.decode('ascii')}")
        elif fn == "vkDestroyImageView":
            lines.append("vkDestroyImageView(device, imageView, pAllocator) returns void:")
            lines.append(f"    imageView:                      VkImageView = {ev.image_view.decode('ascii')}")
        elif fn == "vkCmdCopyBufferToImage":
            lines.append("vkCmdCopyBufferToImage(commandBuffer, srcBuffer, dstImage, dstImageLayout, regionCount, pRegions) returns void:")
            lines.append(f"    dstImage:                       VkImage = {ev.image.decode('ascii')}")
    return "\r\n".join(lines) + "\r\n"


class CheckReloadTraceTests(unittest.TestCase):
    def test_positive_mmap_parse_and_sanitized_report(self) -> None:
        events = _build_compact_events(generations=3, level_uploads_per_gen=4, referenced_per_gen=2)
        text = _render_synthetic_api_dump(events)
        with tempfile.TemporaryDirectory() as tmp:
            trace_path = Path(tmp) / "synthetic-trace.txt"
            trace_path.write_bytes(text.encode("utf-8"))
            parsed = parse_trace_events(trace_path)
            report = validate_events(parsed, expected_level_uploads=4)
            self.assertTrue(report.ok, report.errors)
            self.assertEqual(len(report.generations), 3)
            for gen in report.generations:
                self.assertEqual(gen.retired_referenced_images, 2)
                self.assertEqual(gen.retired_unused_level_images, 2)
                self.assertEqual(gen.retired_total_level_images, 4)

            rendered = format_report(report)
            self.assertIn("status=PASS", rendered)
            self.assertNotRegex(rendered, re.compile(r"\b[0-9A-Fa-f]{8,}\b"))
            self.assertNotIn("Frame ", rendered)
            self.assertNotIn("Memory", rendered)

    def test_negative_missing_third_generation(self) -> None:
        events = _build_compact_events(generations=2)
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("expected 3 surface descriptor pools" in e for e in report.errors))

    def test_negative_wrong_pool_max_sets(self) -> None:
        events = _build_compact_events()
        for i, ev in enumerate(events):
            if ev.func == "vkCreateDescriptorPool" and ev.max_sets == 550:
                events[i] = TraceEvent(
                    seq=ev.seq,
                    func=ev.func,
                    result=ev.result,
                    pool=ev.pool,
                    max_sets=549,
                    pool_sizes=ev.pool_sizes,
                )
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("maxSets=550" in e for e in report.errors))

    def test_negative_wrong_pool_sizes(self) -> None:
        events = _build_compact_events()
        for i, ev in enumerate(events):
            if ev.func == "vkCreateDescriptorPool" and ev.max_sets == 550:
                bad_sizes = dict(ev.pool_sizes)
                bad_sizes["VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER"] = 3287
                events[i] = TraceEvent(
                    seq=ev.seq,
                    func=ev.func,
                    result=ev.result,
                    pool=ev.pool,
                    max_sets=ev.max_sets,
                    pool_sizes=bad_sizes,
                )
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("unexpected pool sizes" in e for e in report.errors))

    def test_negative_wrong_alloc_batches(self) -> None:
        events = _build_compact_events()
        for i, ev in enumerate(events):
            if ev.func == "vkAllocateDescriptorSets" and len(ev.sets) == 2:
                events[i] = TraceEvent(
                    seq=ev.seq,
                    func=ev.func,
                    result=ev.result,
                    pool=ev.pool,
                    sets=ev.sets[:1],
                )
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("expected set allocations [548, 2]" in e for e in report.errors))

    def test_negative_unused_surface_pool_no_binds(self) -> None:
        events = [
            ev for ev in _build_compact_events()
            if not (ev.func == "vkCmdBindDescriptorSets" and ev.seq < 50)
        ]
        # Drop only the first generation's bind
        events = _build_compact_events()
        for i, ev in enumerate(events):
            if ev.func == "vkCmdBindDescriptorSets":
                del events[i]
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("never bound" in e for e in report.errors))

    def test_negative_missing_device_wait_idle_before_destroy(self) -> None:
        events = _build_compact_events()
        for i, ev in enumerate(events):
            if ev.func == "vkDeviceWaitIdle":
                del events[i]
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("missing successful vkDeviceWaitIdle" in e for e in report.errors))

    def test_negative_stale_bind_after_pool_destroy(self) -> None:
        events = _build_compact_events()
        bind_idx = next(i for i, ev in enumerate(events) if ev.func == "vkCmdBindDescriptorSets")
        destroy_idx = next(
            i for i, ev in enumerate(events)
            if ev.func == "vkDestroyDescriptorPool" and i > bind_idx
        )
        stale_bind = TraceEvent(seq=events[destroy_idx].seq + 1, func="vkCmdBindDescriptorSets", sets=events[bind_idx].sets)
        events.insert(destroy_idx + 1, stale_bind)
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("non-live or destroyed descriptor set" in e for e in report.errors))

    def test_negative_stale_bind_after_image_destroy(self) -> None:
        events = _build_compact_events()
        bind_idx = next(i for i, ev in enumerate(events) if ev.func == "vkCmdBindDescriptorSets")
        destroy_img_idx = next(
            i for i, ev in enumerate(events)
            if ev.func == "vkDestroyImage" and i > bind_idx
        )
        stale_bind = TraceEvent(seq=99999, func="vkCmdBindDescriptorSets", sets=events[bind_idx].sets)
        events.insert(destroy_img_idx + 1, stale_bind)
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("destroyed" in e for e in report.errors))

    def test_negative_leaked_image_on_shutdown(self) -> None:
        events = _build_compact_events()
        for i in range(len(events) - 1, -1, -1):
            if events[i].func == "vkDestroyImage":
                del events[i]
                break
        report = validate_events(events, expected_level_uploads=4)
        self.assertFalse(report.ok)
        self.assertTrue(any("leaked images on shutdown: 1" in e for e in report.errors))

    def test_negative_wrong_uploaded_level_image_count(self) -> None:
        events = _build_compact_events(level_uploads_per_gen=4, referenced_per_gen=2)
        report = validate_events(events, expected_level_uploads=403)
        self.assertFalse(report.ok)
        self.assertTrue(any("expected 403 retired uploaded level images" in e for e in report.errors))

    def test_cli_missing_and_failing_trace(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            missing = Path(tmp) / "missing.txt"
            self.assertEqual(main([str(missing)]), 2)

            bad_trace = Path(tmp) / "bad.txt"
            bad_trace.write_bytes(
                _render_synthetic_api_dump(_build_compact_events(generations=1)).encode("utf-8")
            )
            self.assertEqual(main([str(bad_trace)]), 1)


if __name__ == "__main__":
    unittest.main()

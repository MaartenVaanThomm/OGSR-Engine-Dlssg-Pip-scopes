"""Validate N5.2 Vulkan reload API-dump traces for surface descriptor pool and level image lifetimes.

Gemini 4 Hydrogen Medium, December 2026. CPU only.

Parses selected call records from a VK_LAYER_LUNARG_api_dump text trace using
mmap and byte regular expressions without copying the trace. Validates:
- Three non-overlapping surface descriptor pool lifetimes (maxSets=550,
  3288 combined image samplers + 2 uniform buffers).
- Successful descriptor set allocations of 548 and 2 per surface pool.
- Real GPU usage of each surface pool via vkCmdBindDescriptorSets.
- Successful vkDeviceWaitIdle after last bind, prior to vkDestroyDescriptorPool,
  and before the next generation's pool creation.
- 1:1 handle matching across creates/destroys with zero leaked pools,
  image views, or images on shutdown.
- No stale descriptor set, image view, or image accesses.
- Retirement of referenced material images (followed via descriptor update
  imageView -> VkImageView -> VkImage) and unused uploaded level images
  (403 uploaded level images per generation) between pool destruction and the
  next generation.

Usage:
    py -3.11 -B check_reload_trace.py TRACE_TXT
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import mmap
from pathlib import Path
import re
import sys
from typing import Iterable


TARGET_FUNCS = (
    b"vkCreateDevice",
    b"vkDestroyDevice",
    b"vkGetSwapchainImagesKHR",
    b"vkCreateDescriptorPool",
    b"vkDestroyDescriptorPool",
    b"vkResetDescriptorPool",
    b"vkAllocateDescriptorSets",
    b"vkFreeDescriptorSets",
    b"vkUpdateDescriptorSets",
    b"vkCmdBindDescriptorSets",
    b"vkDeviceWaitIdle",
    b"vkCreateImage",
    b"vkDestroyImage",
    b"vkCreateImageView",
    b"vkDestroyImageView",
    b"vkCmdCopyBufferToImage",
)

_CALL_HEAD_RE = re.compile(
    rb"^Thread \d+, Frame \d+:\r?\n(" + b"|".join(TARGET_FUNCS) + rb")\(",
    re.MULTILINE,
)
_CALL_END_RE = re.compile(rb"\r?\n(?=Thread \d+, Frame \d+:|\Z)")

_RET_RESULT_RE = re.compile(rb"returns VkResult (VK_[A-Z0-9_]+)")
_POOL_MAXSETS_RE = re.compile(rb"maxSets:\s+uint32_t = (\d+)")
_POOL_SIZE_RE = re.compile(
    rb"type:\s+VkDescriptorType = ([A-Z0-9_]+) \(\d+\)\r?\n\s+descriptorCount:\s+uint32_t = (\d+)"
)
_OUT_POOL_RE = re.compile(rb"pDescriptorPool:\s+VkDescriptorPool\* = ([0-9A-Fa-f]+)")
_IN_POOL_RE = re.compile(rb"descriptorPool:\s+VkDescriptorPool = ([0-9A-Fa-f]+)")
_ALLOC_SET_RE = re.compile(rb"pDescriptorSets\[\d+\]:\s+(?:const\s+)?VkDescriptorSet = ([0-9A-Fa-f]+)")
_FREE_SET_RE = re.compile(rb"pDescriptorSets\[\d+\]:\s+(?:const\s+)?VkDescriptorSet = ([0-9A-Fa-f]+)")
_BIND_SET_RE = re.compile(rb"pDescriptorSets\[\d+\]:\s+(?:const\s+)?VkDescriptorSet = ([0-9A-Fa-f]+)")
_WRITE_DST_SET_RE = re.compile(rb"dstSet:\s+VkDescriptorSet = ([0-9A-Fa-f]+)")
_WRITE_IMG_VIEW_RE = re.compile(rb"imageView:\s+VkImageView = ([0-9A-Fa-f]+)")
_CREATE_IMG_OUT_RE = re.compile(rb"pImage:\s+VkImage\* = ([0-9A-Fa-f]+)")
_DESTROY_IMG_IN_RE = re.compile(rb"image:\s+VkImage = ([0-9A-Fa-f]+)")
_CREATE_IV_IMG_RE = re.compile(rb"image:\s+VkImage = ([0-9A-Fa-f]+)")
_CREATE_IV_OUT_RE = re.compile(rb"pView:\s+VkImageView\* = ([0-9A-Fa-f]+)")
_DESTROY_IV_IN_RE = re.compile(rb"imageView:\s+VkImageView = ([0-9A-Fa-f]+)")
_COPY_DST_IMG_RE = re.compile(rb"dstImage:\s+VkImage = ([0-9A-Fa-f]+)")
_SWAPCHAIN_IMG_RE = re.compile(rb"pSwapchainImages\[\d+\]:\s+VkImage = ([0-9A-Fa-f]+)")

EXPECTED_SURFACE_MAX_SETS = 550
EXPECTED_SURFACE_SIZES = {
    "VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER": 3288,
    "VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER": 2,
}
EXPECTED_ALLOC_BATCHES = (548, 2)
EXPECTED_LEVEL_UPLOADS = 403


@dataclass(frozen=True)
class TraceEvent:
    """Compact filtered Vulkan API call record without addresses/frames in reports."""

    seq: int
    func: str
    result: str | None = None
    pool: bytes | None = None
    max_sets: int | None = None
    pool_sizes: dict[str, int] = field(default_factory=dict)
    sets: tuple[bytes, ...] = ()
    writes: tuple[tuple[bytes, tuple[bytes, ...]], ...] = ()
    image: bytes | None = None
    image_view: bytes | None = None


@dataclass(frozen=True)
class GenerationSummary:
    """Validated per-generation summary for one surface descriptor pool."""

    generation: int
    max_sets: int
    pool_sizes: dict[str, int]
    alloc_batches: tuple[int, ...]
    bound_sets: int
    bind_calls: int
    referenced_views: int
    referenced_images: int
    retired_referenced_images: int
    retired_unused_level_images: int
    retired_total_level_images: int


@dataclass(frozen=True)
class ValidationReport:
    """Overall validation result across all generations and shutdown."""

    generations: tuple[GenerationSummary, ...]
    total_pools_created: int
    total_pools_destroyed: int
    total_images_created: int
    total_images_destroyed: int
    total_views_created: int
    total_views_destroyed: int
    leaked_pools: int
    leaked_images: int
    leaked_views: int
    device_wait_idle_count: int
    errors: tuple[str, ...]

    @property
    def ok(self) -> bool:
        return not self.errors


def _extract_result(rec: bytes) -> str | None:
    m = _RET_RESULT_RE.search(rec)
    return m.group(1).decode("ascii") if m else None


def parse_trace_events(trace_path: Path) -> list[TraceEvent]:
    """Scan a VK_LAYER_LUNARG_api_dump text file via mmap and return compact events."""
    events: list[TraceEvent] = []
    seq = 0
    with open(trace_path, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        try:
            for m in _CALL_HEAD_RE.finditer(mm):
                seq += 1
                fn_bytes = m.group(1)
                fn = fn_bytes.decode("ascii")
                em = _CALL_END_RE.search(mm, m.start())
                end_pos = em.start() if em else len(mm)
                rec = mm[m.start():end_pos]

                if fn_bytes == b"vkCreateDescriptorPool":
                    ms_m = _POOL_MAXSETS_RE.search(rec)
                    out_m = _OUT_POOL_RE.search(rec)
                    sizes = {
                        t.decode("ascii"): int(c)
                        for t, c in _POOL_SIZE_RE.findall(rec)
                    }
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            pool=out_m.group(1) if out_m else None,
                            max_sets=int(ms_m.group(1)) if ms_m else None,
                            pool_sizes=sizes,
                        )
                    )
                elif fn_bytes in (b"vkDestroyDescriptorPool", b"vkResetDescriptorPool"):
                    in_m = _IN_POOL_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            pool=in_m.group(1) if in_m else None,
                        )
                    )
                elif fn_bytes == b"vkAllocateDescriptorSets":
                    in_m = _IN_POOL_RE.search(rec)
                    sets = tuple(_ALLOC_SET_RE.findall(rec))
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            pool=in_m.group(1) if in_m else None,
                            sets=sets,
                        )
                    )
                elif fn_bytes == b"vkFreeDescriptorSets":
                    in_m = _IN_POOL_RE.search(rec)
                    sets = tuple(_FREE_SET_RE.findall(rec))
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            pool=in_m.group(1) if in_m else None,
                            sets=sets,
                        )
                    )
                elif fn_bytes == b"vkUpdateDescriptorSets":
                    writes: list[tuple[bytes, tuple[bytes, ...]]] = []
                    for part in rec.split(b"pDescriptorWrites[")[1:]:
                        ds_m = _WRITE_DST_SET_RE.search(part)
                        if ds_m:
                            ivs = tuple(
                                iv for iv in _WRITE_IMG_VIEW_RE.findall(part)
                                if iv != b"NULL" and iv != b"0000000000000000"
                            )
                            writes.append((ds_m.group(1), ivs))
                    events.append(TraceEvent(seq=seq, func=fn, writes=tuple(writes)))
                elif fn_bytes == b"vkCmdBindDescriptorSets":
                    sets = tuple(_BIND_SET_RE.findall(rec))
                    events.append(TraceEvent(seq=seq, func=fn, sets=sets))
                elif fn_bytes == b"vkDeviceWaitIdle":
                    events.append(TraceEvent(seq=seq, func=fn, result=_extract_result(rec)))
                elif fn_bytes == b"vkCreateImage":
                    out_m = _CREATE_IMG_OUT_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            image=out_m.group(1) if out_m else None,
                        )
                    )
                elif fn_bytes == b"vkDestroyImage":
                    in_m = _DESTROY_IMG_IN_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            image=in_m.group(1) if in_m else None,
                        )
                    )
                elif fn_bytes == b"vkCreateImageView":
                    img_m = _CREATE_IV_IMG_RE.search(rec)
                    out_m = _CREATE_IV_OUT_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            image=img_m.group(1) if img_m else None,
                            image_view=out_m.group(1) if out_m else None,
                        )
                    )
                elif fn_bytes == b"vkDestroyImageView":
                    in_m = _DESTROY_IV_IN_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            image_view=in_m.group(1) if in_m else None,
                        )
                    )
                elif fn_bytes == b"vkCmdCopyBufferToImage":
                    dst_m = _COPY_DST_IMG_RE.search(rec)
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            image=dst_m.group(1) if dst_m else None,
                        )
                    )
                elif fn_bytes == b"vkGetSwapchainImagesKHR":
                    imgs = tuple(_SWAPCHAIN_IMG_RE.findall(rec))
                    events.append(
                        TraceEvent(
                            seq=seq,
                            func=fn,
                            result=_extract_result(rec),
                            sets=imgs,
                        )
                    )
                elif fn_bytes in (b"vkCreateDevice", b"vkDestroyDevice"):
                    events.append(TraceEvent(seq=seq, func=fn, result=_extract_result(rec)))
        finally:
            mm.close()
    return events


def _is_surface_pool_candidate(ev: TraceEvent) -> bool:
    """Identify surface descriptor pools (including slightly mutated negative cases)."""
    if ev.max_sets == EXPECTED_SURFACE_MAX_SETS:
        return True
    if (
        "VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER" in ev.pool_sizes
        and "VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER" in ev.pool_sizes
    ):
        return True
    if ev.max_sets is not None and ev.max_sets > 64:
        return True
    return False


def validate_events(
    events: Iterable[TraceEvent],
    *,
    expected_generations: int = 3,
    expected_level_uploads: int | None = EXPECTED_LEVEL_UPLOADS,
) -> ValidationReport:
    """Validate surface descriptor pool lifetimes, binds, waits, and image retirement."""
    errors: list[str] = []

    live_pools: dict[bytes, int] = {}
    pool_create_seq: dict[bytes, int] = {}
    pool_destroy_seq: dict[bytes, int] = {}
    pool_meta: dict[bytes, TraceEvent] = {}
    surface_pools: list[bytes] = []

    live_images: set[bytes] = set()
    swapchain_images: set[bytes] = set()
    img_create_seq: dict[bytes, int] = {}
    img_destroy_seq: dict[bytes, int] = {}
    img_first_upload_seq: dict[bytes, int] = {}

    live_views: set[bytes] = set()
    view_to_img: dict[bytes, bytes] = {}
    view_destroy_seq: dict[bytes, int] = {}

    set_to_pool: dict[bytes, bytes] = {}
    live_sets: set[bytes] = set()
    pool_alloc_batches: dict[bytes, list[int]] = {}
    set_views: dict[bytes, set[bytes]] = {}
    pool_views: dict[bytes, set[bytes]] = {}
    pool_bound_sets: dict[bytes, set[bytes]] = {}
    pool_bind_calls: dict[bytes, int] = {}
    pool_last_bind_seq: dict[bytes, int] = {}

    wait_idle_seqs: list[int] = []
    total_pools_created = 0
    total_pools_destroyed = 0
    total_images_created = 0
    total_images_destroyed = 0
    total_views_created = 0
    total_views_destroyed = 0
    device_destroyed_seq: int | None = None

    for ev in events:
        fn = ev.func
        if fn == "vkCreateDescriptorPool":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkCreateDescriptorPool failed ({ev.result})")
                continue
            if ev.pool is None:
                errors.append("vkCreateDescriptorPool missing pool handle")
                continue
            total_pools_created += 1
            if ev.pool in live_pools:
                errors.append("duplicate live descriptor pool handle created")
            live_pools[ev.pool] = ev.seq
            pool_create_seq[ev.pool] = ev.seq
            pool_meta[ev.pool] = ev
            if _is_surface_pool_candidate(ev):
                surface_pools.append(ev.pool)
                pool_alloc_batches[ev.pool] = []
                pool_views[ev.pool] = set()
                pool_bound_sets[ev.pool] = set()
                pool_bind_calls[ev.pool] = 0

        elif fn == "vkDestroyDescriptorPool":
            if ev.pool is None or ev.pool not in live_pools:
                errors.append("vkDestroyDescriptorPool called on unknown or already-destroyed pool")
                continue
            total_pools_destroyed += 1
            del live_pools[ev.pool]
            pool_destroy_seq[ev.pool] = ev.seq
            for s, p in list(set_to_pool.items()):
                if p == ev.pool:
                    live_sets.discard(s)

        elif fn == "vkResetDescriptorPool":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkResetDescriptorPool failed ({ev.result})")
            if ev.pool is None or ev.pool not in live_pools:
                errors.append("vkResetDescriptorPool called on non-live pool")
            elif ev.pool in pool_alloc_batches:
                errors.append("unexpected vkResetDescriptorPool on surface descriptor pool")
            else:
                for s, p in list(set_to_pool.items()):
                    if p == ev.pool:
                        live_sets.discard(s)

        elif fn == "vkAllocateDescriptorSets":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkAllocateDescriptorSets failed ({ev.result})")
                continue
            if ev.pool is None or ev.pool not in live_pools:
                errors.append("vkAllocateDescriptorSets called on non-live pool")
                continue
            for s in ev.sets:
                set_to_pool[s] = ev.pool
                live_sets.add(s)
                set_views.setdefault(s, set())
            if ev.pool in pool_alloc_batches:
                pool_alloc_batches[ev.pool].append(len(ev.sets))

        elif fn == "vkFreeDescriptorSets":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkFreeDescriptorSets failed ({ev.result})")
            if ev.pool is None or ev.pool not in live_pools:
                errors.append("vkFreeDescriptorSets called on non-live pool")
            elif ev.pool in pool_alloc_batches:
                errors.append("unexpected vkFreeDescriptorSets on surface descriptor pool")
            for s in ev.sets:
                live_sets.discard(s)

        elif fn == "vkUpdateDescriptorSets":
            for dst_set, ivs in ev.writes:
                if dst_set not in live_sets:
                    errors.append("vkUpdateDescriptorSets targets non-live descriptor set")
                    continue
                pool = set_to_pool.get(dst_set)
                for iv in ivs:
                    if iv not in live_views:
                        errors.append("vkUpdateDescriptorSets references non-live image view")
                        continue
                    img = view_to_img.get(iv)
                    if img is None or img not in live_images:
                        errors.append("vkUpdateDescriptorSets references image view with non-live image")
                        continue
                    set_views.setdefault(dst_set, set()).add(iv)
                    if pool is not None and pool in pool_views:
                        pool_views[pool].add(iv)

        elif fn == "vkCmdBindDescriptorSets":
            for s in ev.sets:
                if s not in live_sets:
                    errors.append("vkCmdBindDescriptorSets binds non-live or destroyed descriptor set")
                    continue
                pool = set_to_pool.get(s)
                if pool is not None and pool not in live_pools:
                    errors.append("vkCmdBindDescriptorSets binds set from destroyed pool")
                    continue
                for iv in set_views.get(s, ()):
                    if iv not in live_views:
                        errors.append("vkCmdBindDescriptorSets uses descriptor set with destroyed image view")
                        break
                    img = view_to_img.get(iv)
                    if img is None or img not in live_images:
                        errors.append("vkCmdBindDescriptorSets uses descriptor set with destroyed image")
                        break
                if pool is not None and pool in pool_bound_sets:
                    pool_bound_sets[pool].add(s)
                    pool_bind_calls[pool] += 1
                    pool_last_bind_seq[pool] = ev.seq

        elif fn == "vkDeviceWaitIdle":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkDeviceWaitIdle failed ({ev.result})")
            else:
                wait_idle_seqs.append(ev.seq)

        elif fn == "vkCreateImage":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkCreateImage failed ({ev.result})")
                continue
            if ev.image is None:
                errors.append("vkCreateImage missing image handle")
                continue
            total_images_created += 1
            if ev.image in live_images:
                errors.append("duplicate live image handle created")
            live_images.add(ev.image)
            img_create_seq[ev.image] = ev.seq

        elif fn == "vkDestroyImage":
            if ev.image is None or ev.image not in live_images:
                errors.append("vkDestroyImage called on unknown or already-destroyed image")
                continue
            total_images_destroyed += 1
            live_images.discard(ev.image)
            img_destroy_seq[ev.image] = ev.seq

        elif fn == "vkCreateImageView":
            if ev.result != "VK_SUCCESS":
                errors.append(f"vkCreateImageView failed ({ev.result})")
                continue
            if ev.image is None or (ev.image not in live_images and ev.image not in swapchain_images):
                errors.append("vkCreateImageView references non-live image")
            if ev.image_view is None:
                errors.append("vkCreateImageView missing view handle")
                continue
            total_views_created += 1
            if ev.image_view in live_views:
                errors.append("duplicate live image view handle created")
            live_views.add(ev.image_view)
            if ev.image is not None:
                view_to_img[ev.image_view] = ev.image

        elif fn == "vkDestroyImageView":
            if ev.image_view is None or ev.image_view not in live_views:
                errors.append("vkDestroyImageView called on unknown or already-destroyed image view")
                continue
            total_views_destroyed += 1
            live_views.discard(ev.image_view)
            view_destroy_seq[ev.image_view] = ev.seq

        elif fn == "vkCmdCopyBufferToImage":
            if ev.image is None or ev.image not in live_images:
                errors.append("vkCmdCopyBufferToImage targets non-live image")
            elif ev.image not in img_first_upload_seq:
                img_first_upload_seq[ev.image] = ev.seq

        elif fn == "vkGetSwapchainImagesKHR":
            if ev.result == "VK_SUCCESS":
                swapchain_images.update(ev.sets)

        elif fn == "vkDestroyDevice":
            device_destroyed_seq = ev.seq

    if live_pools:
        errors.append(f"leaked descriptor pools on shutdown: {len(live_pools)}")
    if live_images:
        errors.append(f"leaked images on shutdown: {len(live_images)}")
    if live_views:
        errors.append(f"leaked image views on shutdown: {len(live_views)}")

    if len(surface_pools) != expected_generations:
        errors.append(
            f"expected {expected_generations} surface descriptor pools, found {len(surface_pools)}"
        )

    generations: list[GenerationSummary] = []
    shutdown_bound = device_destroyed_seq if device_destroyed_seq is not None else 10**18

    for idx, pool in enumerate(surface_pools):
        gen_num = idx + 1
        meta = pool_meta[pool]
        c_seq = pool_create_seq[pool]
        d_seq = pool_destroy_seq.get(pool)
        prev_d_seq = pool_destroy_seq.get(surface_pools[idx - 1], 0) if idx > 0 else 0
        if idx + 1 < len(surface_pools):
            next_c_seq = pool_create_seq[surface_pools[idx + 1]]
        else:
            post_waits = [w for w in wait_idle_seqs if d_seq is not None and w > d_seq]
            next_c_seq = post_waits[0] if post_waits else shutdown_bound

        if meta.max_sets != EXPECTED_SURFACE_MAX_SETS:
            errors.append(
                f"gen {gen_num}: expected maxSets={EXPECTED_SURFACE_MAX_SETS}, got {meta.max_sets}"
            )
        if meta.pool_sizes != EXPECTED_SURFACE_SIZES:
            errors.append(
                f"gen {gen_num}: unexpected pool sizes {meta.pool_sizes}"
            )

        batches = tuple(pool_alloc_batches[pool])
        if batches != EXPECTED_ALLOC_BATCHES:
            errors.append(
                f"gen {gen_num}: expected set allocations {list(EXPECTED_ALLOC_BATCHES)}, got {list(batches)}"
            )

        bound_sets = len(pool_bound_sets[pool])
        bind_calls = pool_bind_calls[pool]
        last_bind = pool_last_bind_seq.get(pool)
        if bound_sets == 0 or bind_calls == 0 or last_bind is None:
            errors.append(f"gen {gen_num}: surface descriptor sets were never bound via vkCmdBindDescriptorSets")

        if d_seq is None:
            errors.append(f"gen {gen_num}: surface descriptor pool was not destroyed")
            d_seq = shutdown_bound
        else:
            if idx + 1 < len(surface_pools) and not (d_seq < next_c_seq):
                errors.append(f"gen {gen_num}: surface pool destroyed after next generation pool created")
            if last_bind is not None:
                waits_between = [w for w in wait_idle_seqs if last_bind < w < d_seq]
                if not waits_between:
                    errors.append(
                        f"gen {gen_num}: missing successful vkDeviceWaitIdle between last bind and vkDestroyDescriptorPool"
                    )
            if idx + 1 < len(surface_pools):
                waits_before_next = [w for w in wait_idle_seqs if d_seq > w and w < next_c_seq]
                if last_bind is not None and not any(last_bind < w < next_c_seq for w in wait_idle_seqs):
                    errors.append(
                        f"gen {gen_num}: missing successful vkDeviceWaitIdle before next generation"
                    )

        views = pool_views[pool]
        ref_imgs = {view_to_img[v] for v in views if v in view_to_img}
        retired_views = [
            v for v in views
            if d_seq < view_destroy_seq.get(v, -1) < next_c_seq
        ]
        if len(retired_views) != len(views):
            errors.append(
                f"gen {gen_num}: {len(views) - len(retired_views)} referenced image views not retired between pool destroy and next generation"
            )

        retired_ref_imgs = [
            img for img in ref_imgs
            if d_seq < img_destroy_seq.get(img, -1) < next_c_seq
        ]
        if len(retired_ref_imgs) != len(ref_imgs):
            errors.append(
                f"gen {gen_num}: {len(ref_imgs) - len(retired_ref_imgs)} referenced material images not retired between pool destroy and next generation"
            )

        # Uploaded level images for this generation: uploaded after previous pool
        # destroy and before this pool create, and retired after this pool destroy
        # and before next pool create (or shutdown).
        gen_uploaded_retired = [
            img for img, u_seq in img_first_upload_seq.items()
            if prev_d_seq < u_seq < c_seq and d_seq < img_destroy_seq.get(img, -1) < next_c_seq
        ]
        retired_unused = [img for img in gen_uploaded_retired if img not in ref_imgs]

        if expected_level_uploads is not None and len(gen_uploaded_retired) != expected_level_uploads:
            errors.append(
                f"gen {gen_num}: expected {expected_level_uploads} retired uploaded level images, found {len(gen_uploaded_retired)}"
            )

        generations.append(
            GenerationSummary(
                generation=gen_num,
                max_sets=meta.max_sets or 0,
                pool_sizes=dict(meta.pool_sizes),
                alloc_batches=batches,
                bound_sets=bound_sets,
                bind_calls=bind_calls,
                referenced_views=len(views),
                referenced_images=len(ref_imgs),
                retired_referenced_images=len(retired_ref_imgs),
                retired_unused_level_images=len(retired_unused),
                retired_total_level_images=len(gen_uploaded_retired),
            )
        )

    return ValidationReport(
        generations=tuple(generations),
        total_pools_created=total_pools_created,
        total_pools_destroyed=total_pools_destroyed,
        total_images_created=total_images_created,
        total_images_destroyed=total_images_destroyed,
        total_views_created=total_views_created,
        total_views_destroyed=total_views_destroyed,
        leaked_pools=len(live_pools),
        leaked_images=len(live_images),
        leaked_views=len(live_views),
        device_wait_idle_count=len(wait_idle_seqs),
        errors=tuple(errors),
    )


def format_report(report: ValidationReport) -> str:
    """Format a sanitized report with no frame numbers, bound memory, or addresses."""
    lines = [
        f"status={'PASS' if report.ok else 'FAIL'}",
        (
            f"handles: pools={report.total_pools_created}/{report.total_pools_destroyed} "
            f"(leaked={report.leaked_pools}), "
            f"image_views={report.total_views_created}/{report.total_views_destroyed} "
            f"(leaked={report.leaked_views}), "
            f"images={report.total_images_created}/{report.total_images_destroyed} "
            f"(leaked={report.leaked_images}), "
            f"device_wait_idle={report.device_wait_idle_count}"
        ),
    ]
    for g in report.generations:
        lines.append(
            f"gen {g.generation}: maxSets={g.max_sets}, "
            f"combined_image_samplers={g.pool_sizes.get('VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER', 0)}, "
            f"ubos={g.pool_sizes.get('VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER', 0)}, "
            f"alloc_batches={list(g.alloc_batches)}, "
            f"bound_sets={g.bound_sets}, bind_calls={g.bind_calls}, "
            f"referenced_views={g.referenced_views}, "
            f"referenced_images_retired={g.retired_referenced_images}/{g.referenced_images}, "
            f"unused_level_images_retired={g.retired_unused_level_images}, "
            f"total_level_images_retired={g.retired_total_level_images}"
        )
    if report.errors:
        lines.append("errors:")
        for err in report.errors:
            lines.append(f"  - {err}")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Validate Vulkan reload API-dump trace for surface descriptor pool and image lifetimes."
    )
    parser.add_argument("trace", type=Path, help="Path to VK_LAYER_LUNARG_api_dump text trace")
    args = parser.parse_args(argv)
    if not args.trace.is_file():
        print(f"status=FAIL\nerrors:\n  - trace file not found", file=sys.stderr)
        return 2
    events = parse_trace_events(args.trace)
    report = validate_events(events)
    print(format_report(report))
    return 0 if report.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())

// Vulkan entry points for the Phase 4.2 GPU visibility test.
//
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
//
// CSMain comes unchanged from ../../visibility/cull.hlsl (D3D11 frustum test and
// fixed 64-leaf bins, written by the DX12 branch). This file only adds
// CompactMain. Compile with: dxc -spirv -fvk-use-dx-layout -fvk-b-shift 0 0
// -fvk-t-shift 1 0 -fvk-u-shift 2 0, so b0 -> binding 0, t0 -> 1, u0..u6 -> 2..8
// (all set 0).
#include "cull.hlsl"

// Each command is five words, the layout of VkDrawIndexedIndirectCommand:
// indexCount, instanceCount, firstIndex, vertexOffset, firstInstance.
// A leaf's box is 8 vertices, so leaf i draws with vertexOffset = 8 * i.
RWStructuredBuffer<uint> gDirectPip : register(u2);   // N commands, input order, instanceCount 0 or 1
RWStructuredBuffer<uint> gDirectMain : register(u3);
RWStructuredBuffer<uint> gCountedPip : register(u4);  // visible commands only, input order
RWStructuredBuffer<uint> gCountedMain : register(u5);
RWStructuredBuffer<uint> gCounts : register(u6);      // [0] PiP draw count, [1] main draw count

struct PushData
{
    uint view;        // Used by the raster vertex shader only.
    uint swapViews;   // Fault injection: PiP output uses the main flag and vice versa.
};
[[vk::push_constant]] PushData gPush;

static const uint kBoxIndexCount = 36;

void Emit(RWStructuredBuffer<uint> list, uint slot, uint leaf, uint visible)
{
    uint b = slot * 5;
    list[b + 0] = kBoxIndexCount;
    list[b + 1] = visible;
    list[b + 2] = 0;
    list[b + 3] = leaf * 8;
    list[b + 4] = 0;
}

// One thread per leaf. The destination slot in a counted list is the sum of the
// earlier groups' bin counts plus the number of visible leaves before this one
// in its own group. That is deterministic and needs no atomics, so the counted
// list keeps input order exactly like the bins do.
[numthreads(64, 1, 1)]
void CompactMain(uint3 dispatchId : SV_DispatchThreadID)
{
    uint i = dispatchId.x;
    if (i >= gCount)
        return;
    uint group = i / 64;
    uint first = group * 64;
    uint2 flags = uint2(gMasks[i].pip, gMasks[i].main);
    if (gPush.swapViews != 0)
        flags = flags.yx;

    Emit(gDirectPip, i, i, flags.x);
    Emit(gDirectMain, i, i, flags.y);

    uint2 rank = 0;
    for (uint j = first; j < i; ++j)
    {
        uint2 other = uint2(gMasks[j].pip, gMasks[j].main);
        if (gPush.swapViews != 0)
            other = other.yx;
        rank += other;
    }
    uint2 offset = 0;
    uint2 total = 0;
    uint groups = (gCount + 63) / 64;
    for (uint g = 0; g < groups; ++g)
    {
        uint2 c = uint2(bins[g * 130], bins[g * 130 + 65]);
        if (gPush.swapViews != 0)
            c = c.yx;
        if (g < group)
            offset += c;
        total += c;
    }
    if (flags.x)
        Emit(gCountedPip, offset.x + rank.x, i, 1);
    if (flags.y)
        Emit(gCountedMain, offset.y + rank.y, i, 1);
    if (i == 0)
    {
        gCounts[0] = total.x;
        gCounts[1] = total.y;
    }
}

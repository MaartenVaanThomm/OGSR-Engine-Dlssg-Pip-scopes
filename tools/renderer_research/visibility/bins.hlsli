// One fixed-capacity bin per (64 contiguous leaves, view). Ordered ranks
// avoid the unspecified order of atomic appends. Even padded lanes must
// participate in every barrier. Slot zero is the count, then packed IDs.
RWStructuredBuffer<uint> bins : register(u1);
groupshared uint2 ranks[64];

void writeBins(uint group, uint lane, uint leafID, uint2 flags)
{
    ranks[lane] = flags;
    GroupMemoryBarrierWithGroupSync();
    [unroll]
    for (uint stepSize = 1; stepSize < 64; stepSize *= 2)
    {
        uint2 earlier = 0;
        if (lane >= stepSize)
            earlier = ranks[lane - stepSize];
        GroupMemoryBarrierWithGroupSync();
        ranks[lane] += earlier;
        GroupMemoryBarrierWithGroupSync();
    }

    uint base = group * 130;
    if (lane == 63)
    {
        bins[base] = ranks[lane].x;
        bins[base + 65] = ranks[lane].y;
    }
    if (flags.x)
        bins[base + ranks[lane].x] = leafID;
    if (flags.y)
        bins[base + 65 + ranks[lane].y] = leafID;
}

// GPU bin-to-arguments compute shader (Shader Model 5.0) for Phase 4
// D3D12 visibility research (tools/renderer_research/visibility).
//
// Input contract: gBins holds numBins consecutive 65-word bins in the same
// layout the cull pass (cull.hlsl + bins.hlsli) writes: word 0 is the visible
// count (0..64), words 1..64 are the ordered visible leaf IDs for active
// ranks and zero for inactive slots. Bin order is flat: bin = group * 2 +
// view (0 = PiP, 1 = main), so group g owns words [g*130, g*130+130).
//
// Output contract: gArgs holds numBins * 64 D3D12_DRAW_INDEXED_ARGUMENTS
// entries (20 bytes each) and gCounts holds one uint per bin. Slot s of bin
// b is active when s < count: {IndexCount=3, InstanceCount=1,
// StartIndexLocation=0, BaseVertexLocation=0, StartInstanceLocation=s} so the
// graphics VS sees SV_InstanceID == rank and draws one indexed triangle.
// Inactive slots are fully inert ({0,0,0,0,0}). Lane 0 of each group writes
// the raw bin count word to gCounts, even when it exceeds 64, so the host
// can fail loudly instead of clamping. Every thread writes exactly one arg;
// every group writes exactly one count. No atomics, no reordering.
cbuffer IndirectConstants : register(b0)
{
    uint gNumBins; // Flat bin count (groups * 2).
    uint3 gPad;    // Keeps the constant buffer a multiple of 16 bytes.
};

StructuredBuffer<uint> gBins : register(t0);

struct DrawIndexedArgs
{
    uint IndexCount;      // Triangles per instance (3 when active).
    uint InstanceCount;   // Instances (1 when active).
    uint StartIndex;      // First index (always 0; shared 3-index buffer).
    int BaseVertex;       // Vertex bias (always 0; procedural VS).
    uint StartInstance;   // Rank (0-based) so SV_InstanceID selects the pixel.
};

RWStructuredBuffer<DrawIndexedArgs> gArgs : register(u0);
RWStructuredBuffer<uint> gCounts : register(u1);

[numthreads(64, 1, 1)]
void CSMain(uint3 groupId : SV_GroupID, uint lane : SV_GroupIndex)
{
    uint bin = groupId.x;
    if (bin >= gNumBins)
        return;
    uint base = bin * 65;
    uint count = gBins[base];
    // Read the ID only for in-range active lanes; out-of-range counts keep
    // a zero ID so the arg below stays inert and the host fails on the
    // count instead of reading out of bounds.
    uint id = 0;
    if (count <= 64 && lane < count)
        id = gBins[base + 1 + lane];

    DrawIndexedArgs arg;
    if (count <= 64 && lane < count && id != 0)
    {
        arg.IndexCount = 3;
        arg.InstanceCount = 1;
        arg.StartIndex = 0;
        arg.BaseVertex = 0;
        arg.StartInstance = lane;
    }
    else
    {
        arg.IndexCount = 0;
        arg.InstanceCount = 0;
        arg.StartIndex = 0;
        arg.BaseVertex = 0;
        arg.StartInstance = 0;
    }
    gArgs[bin * 64 + lane] = arg;
    if (lane == 0)
        gCounts[bin] = count;
}

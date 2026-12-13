#pragma once
// Local D3D-specific adapter for the R4LAYOUT inventory (Muse Spark 1.3).
// Included only from dx10R_Backend_Runtime.h under the R_R4 guard, so all
// DXGI_FORMAT / D3D_INPUT_ELEMENT_DESC / SDeclaration handling stays here and
// r4_layout_inventory.h remains API-neutral. Every entry point is a no-op unless
// the r4pass frame window is active, keeping the off cost at one relaxed load.
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
#include <cstring>
#include "r4_layout_inventory.h"
#include "r4_pass_inventory.h"

// DXGI formats are what decl->dx10_dcl_code stores (see dx10BufferUtils
// VertexFormatList). Two DX9 types share R8G8B8A8_UNORM (D3DCOLOR and UBYTE4N);
// both are reported as c4u8 and the aliasing is documented, not guessed.
inline uint8_t r4layout_map_format(DXGI_FORMAT f, bool& ok)
{
    using namespace level_geometry;
    ok = true;
    switch (f)
    {
    case DXGI_FORMAT_R32_FLOAT: return Float1;
    case DXGI_FORMAT_R32G32_FLOAT: return Float2;
    case DXGI_FORMAT_R32G32B32_FLOAT: return Float3;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return Float4;
    case DXGI_FORMAT_R8G8B8A8_UNORM: return Color4x8; // D3DCOLOR or UBYTE4N
    case DXGI_FORMAT_R8G8B8A8_UINT: return UByte4; // UINT sibling of the UNORM alias above
    case DXGI_FORMAT_R16G16_SINT: return Short2;
    case DXGI_FORMAT_R16G16B16A16_SINT: return Short4;
    case DXGI_FORMAT_R16G16_SNORM: return Short2N;
    case DXGI_FORMAT_R16G16B16A16_SNORM: return Short4N;
    case DXGI_FORMAT_R16G16_UNORM: return UShort2N;
    case DXGI_FORMAT_R16G16B16A16_UNORM: return UShort4N;
    case DXGI_FORMAT_R16G16_FLOAT: return Float16x2;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return Float16x4;
    default: break;
    }
    ok = false;
    return TypeUnknown;
}

inline uint8_t r4layout_map_semantic(const char* s, bool& ok)
{
    using namespace level_geometry;
    ok = true;
    if (s == nullptr)
    {
        ok = false;
        return UsageUnknown;
    }
    // Names match dx10BufferUtils VertexSemanticList exactly.
    if (!std::strcmp(s, "POSITION"))
        return Position;
    if (!std::strcmp(s, "BLENDWEIGHT"))
        return BlendWeight;
    if (!std::strcmp(s, "BLENDINDICES"))
        return BlendIndices;
    if (!std::strcmp(s, "NORMAL"))
        return Normal;
    if (!std::strcmp(s, "PSIZE"))
        return PointSize;
    if (!std::strcmp(s, "TEXCOORD"))
        return TexCoord;
    if (!std::strcmp(s, "TANGENT"))
        return Tangent;
    if (!std::strcmp(s, "BINORMAL"))
        return Binormal;
    if (!std::strcmp(s, "TESSFACTOR"))
        return TessFactor;
    if (!std::strcmp(s, "POSITIONT"))
        return PositionT;
    if (!std::strcmp(s, "COLOR"))
        return Color;
    if (!std::strcmp(s, "FOG"))
        return Fog;
    if (!std::strcmp(s, "DEPTH"))
        return Depth;
    if (!std::strcmp(s, "SAMPLE"))
        return Sample;
    ok = false;
    return UsageUnknown;
}

// Mirrors a set_Vertices_Forced multi-stream binding for the calling context.
inline void r4layout_note_bound(uint32_t ctx, uint32_t count, const uint32_t* strides)
{
    if (!r4pass::active())
        return;
    r4layout::noteBound(ctx, count, strides);
}

// Records one indexed/non-indexed Render draw. Reads decl->dx10_dcl_code
// excluding the trailing sentinel (ApplyVertexLayout uses size() - 1 for the
// same reason) and reports effective per-stream strides: the live single
// vb_stride, or the forced snapshot when the last bind was Forced.
inline void r4layout_note_draw(SDeclaration* decl, uint32_t vb_stride, bool forced, uint32_t ctx)
{
    if (!r4pass::active())
        return;
    const unsigned view = r4pass::st().view.load(std::memory_order_relaxed);
    if (decl == nullptr || decl->dx10_dcl_code.size() <= 1)
    {
        r4layout::noteUnknown(view, ctx);
        return;
    }
    r4layout::Elem elems[r4layout::kMaxElems];
    unsigned n = 0;
    uint32_t bad = 0;
    const size_t count = decl->dx10_dcl_code.size() - 1; // skip sentinel
    for (size_t i = 0; i < count; ++i)
    {
        if (n >= r4layout::kMaxElems)
        {
            ++bad; // truncated elements stay countable, never silent
            continue;
        }
        const D3D_INPUT_ELEMENT_DESC& d = decl->dx10_dcl_code[i];
        bool okF = true, okS = true;
        const uint8_t t = r4layout_map_format(d.Format, okF);
        const uint8_t u = r4layout_map_semantic(d.SemanticName, okS);
        uint8_t cls = 0;
        if (d.InputSlotClass == D3D11_INPUT_PER_VERTEX_DATA)
            cls = 0;
        else if (d.InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA)
            cls = 1;
        else
            okF = false;
        if (d.InputSlot >= r4layout::kMaxStreams)
        {
            ++bad;
            continue;
        }
        r4layout::Elem e;
        e.stream = static_cast<uint8_t>(d.InputSlot);
        e.type = t;
        e.usage = u;
        e.usageIndex = d.SemanticIndex > 255 ? 255 : static_cast<uint8_t>(d.SemanticIndex);
        e.slotClass = cls;
        e.step = d.InstanceDataStepRate > 255 ? 255 : static_cast<uint8_t>(d.InstanceDataStepRate);
        if (d.AlignedByteOffset == D3D11_APPEND_ALIGNED_ELEMENT)
        {
            e.offset = 0xFFFF;
            okF = false; // unresolved append offset, never guessed
        }
        else
            e.offset = d.AlignedByteOffset > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(d.AlignedByteOffset);
        if (!okF || !okS)
            ++bad;
        elems[n++] = e;
    }
    r4layout::note(view, ctx, elems, n, vb_stride, forced, bad);
}

// Records the UI Vcount path, which binds no input layout by design.
inline void r4layout_note_unknown(uint32_t ctx)
{
    if (!r4pass::active())
        return;
    r4layout::noteUnknown(r4pass::st().view.load(std::memory_order_relaxed), ctx);
}
#endif

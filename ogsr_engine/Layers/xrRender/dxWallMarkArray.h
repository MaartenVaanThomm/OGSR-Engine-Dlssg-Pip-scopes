#pragma once

#include <bit>

#include "../../Include/xrRender/WallMarkArray.h"

// Seed for one mark's random choices in a reference replay: marks are added on
// a worker thread and ::Random is per thread.
inline u32 wallmarkSeed(const Fvector& at)
{
    u32 seed = 0;
    for (const float v : {at.x, at.y, at.z})
        seed = seed * 16777619u ^ std::bit_cast<u32>(v);
    return seed;
}

class dxWallMarkArray : public IWallMarkArray
{
public:
    virtual ~dxWallMarkArray();
    virtual void Copy(IWallMarkArray& _in);

    virtual void AppendMark(LPCSTR s_textures);
    virtual void clear();
    virtual bool empty();
    virtual wm_shader GenerateWallmark();

    // at: the mark point; a reference replay picks the texture from it.
    ref_shader* dxGenerateWallmark(const Fvector& at);

private:
    DEFINE_VECTOR(ref_shader, ShaderVec, ShaderIt);

    ShaderVec m_CollideMarks;
};

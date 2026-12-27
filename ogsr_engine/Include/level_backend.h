// Backend seam for the CPU scene collection shared with DX12 (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
//
// The imported level_* producers and loaders call these instead of r5::. Calls
// go to the selected backend; with none selected (R4 and the old Vulkan route)
// every query is false and nothing else here is reached.
#pragma once

#include <cstdint>

#include "level_texture.h"
#include "level_view.h"

class CRenderTarget;

namespace level_backend
{
class Backend
{
public:
    virtual ~Backend() = default;

    // Two separate conditions: scene traversal, and catalog plus uploads.
    virtual bool collecting() const { return false; }
    virtual bool catalogUploads() const { return false; }
    // DX12's frozen N7 regression mode.
    virtual bool legacyN7Mode() const { return false; }

    // N8 post-processing inputs, read only when wantsPost() is true.
    virtual bool wantsPost() const { return false; }
    virtual level_post_dof::Inputs postDof(const CRenderTarget*, bool /*pip*/, int /*pnvMode*/) { return {}; }
    virtual level_post_pp::Settings postPp(CRenderTarget*) { return {}; }
    virtual void logPostDof(const level_post_dof::Inputs&, bool /*pip*/, uint32_t /*frame*/, int /*play*/, bool /*sampled*/) {}

    // Level geometry. levelBuffer keeps its own copy of the bytes and returns their
    // hash; both the normal and the alternate set are kept until levelEnd.
    virtual bool levelBegin() { return false; }
    virtual bool levelBuffer(bool /*alternate*/, bool /*index*/, uint32_t /*id*/, const void*, uint32_t /*bytes*/, uint64_t& /*verifiedHash*/)
    {
        return false;
    }
    virtual bool levelEnd() { return false; }
    virtual bool levelUnload() { return false; }

    virtual bool textureBegin(uint32_t /*count*/, const level_texture::Sampler&) { return false; }
    virtual bool textureUpload(const level_texture::Image&, uint64_t& /*verifiedHash*/) { return false; }
    virtual bool textureEnd() { return false; }

    // One completed view. False rejects the frame; rejectInfo then names the guard.
    virtual bool submit(const level_view::View&) { return false; }
    // The last submit() accepted a view that will not be presented.
    virtual bool dropped() const { return false; }
    // A view submit() took was not presented after all; true once.
    virtual bool takeLateDrop() { return false; }
    virtual void rejectInfo(const char** guard, int* ordinal, long* hr)
    {
        *guard = "no_backend";
        *ordinal = -1;
        *hr = 0;
    }
};

void select(Backend& backend);
Backend& active();

inline bool collecting() { return active().collecting(); }
inline bool catalogUploads() { return active().catalogUploads(); }
inline bool legacyN7Mode() { return active().legacyN7Mode(); }
inline bool wantsPost() { return active().wantsPost(); }
inline level_post_dof::Inputs postDof(const CRenderTarget* target, bool pip, int pnvMode) { return active().postDof(target, pip, pnvMode); }
inline level_post_pp::Settings postPp(CRenderTarget* target) { return active().postPp(target); }
inline void logPostDof(const level_post_dof::Inputs& inputs, bool pip, uint32_t frame, int play, bool sampled)
{
    active().logPostDof(inputs, pip, frame, play, sampled);
}
inline bool levelBegin() { return active().levelBegin(); }
inline bool levelBuffer(bool alternate, bool index, uint32_t id, const void* data, uint32_t bytes, uint64_t& verifiedHash)
{
    return active().levelBuffer(alternate, index, id, data, bytes, verifiedHash);
}
inline bool levelEnd() { return active().levelEnd(); }
inline bool levelUnload() { return active().levelUnload(); }
inline bool textureBegin(uint32_t count, const level_texture::Sampler& sampler) { return active().textureBegin(count, sampler); }
inline bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash) { return active().textureUpload(image, verifiedHash); }
inline bool textureEnd() { return active().textureEnd(); }
inline bool submit(const level_view::View& view) { return active().submit(view); }
inline bool dropped() { return active().dropped(); }
inline bool takeLateDrop() { return active().takeLateDrop(); }
inline void rejectInfo(const char** guard, int* ordinal, long* hr) { active().rejectInfo(guard, ordinal, hr); }
} // namespace level_backend

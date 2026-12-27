#pragma once

#include "../../Include/level_texture.h"
#include "../../Include/level_texture_anim.h"

namespace r5
{
bool textureBegin(uint32_t count, const level_texture::Sampler& sampler);
bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash);
bool textureEnd();
// Animated textures: register after textureBegin; textureTime picks the frames every later lookup returns.
bool textureSequence(const level_texture::Animation& animation);
void textureTime(uint32_t timeMs);
} // namespace r5

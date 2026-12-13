#pragma once

#include "../../Include/level_texture.h"

namespace r5
{
bool textureBegin(uint32_t count, const level_texture::Sampler& sampler);
bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash);
bool textureEnd();
} // namespace r5

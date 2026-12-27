#pragma once
// The r__tf_mipbias each pass gave its filtering samplers, one module log line per pass and value.
// The offscreen host leaves the log unset. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <map>
#include <string>

#include "vk_game_api.h"

namespace gamevk
{
inline vk_game::Log biasLog = nullptr;

inline void logBias(const char* pass, float mipBias)
{
    static std::map<std::string, float> logged; // render thread only
    const auto found = logged.find(pass);
    if (!biasLog || (found != logged.end() && found->second == mipBias))
        return;
    logged[pass] = mipBias;
    biasLog("R5VK sampler bias pass=%s bias=%.3f", pass, static_cast<double>(mipBias));
}
}

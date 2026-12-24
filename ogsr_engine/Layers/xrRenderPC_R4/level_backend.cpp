// Dispatch for Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "../../Include/level_backend.h"

namespace level_backend
{
namespace
{
Backend none;
Backend* selected = &none;
} // namespace

void select(Backend& backend) { selected = &backend; }
Backend& active() { return *selected; }
} // namespace level_backend

#pragma once
#include "bound.h"

// Opt-in R4 opaque capture. Implementation lives in the non-PCH freeze bridge.
namespace vkproof
{
void source(const char* path);
void begin(const char* name, const char* entry, const char* profile, unsigned flags, const void* bytes, size_t size);
void define(const char* name, const char* value);
void includeFile(const char* requested, const char* resolved, const void* parent, const void* data, size_t size);
void preprocessed(const void* data, size_t size);
void compiled(const void* wrapper, const void* hardware, const void* bytes, size_t size, bool hit);
void forget(const void* wrapper);
}

#pragma once
#include <d3d11.h>
#include <cstdint>
#include <cstring>
#include <cstddef>
struct CoreStub { const char* Params; };
extern CoreStub Core;
void Msg(const char* format, ...);

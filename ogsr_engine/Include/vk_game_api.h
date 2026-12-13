// Native Vulkan game module boundary. GPT-6.3 Astra (Codex), December 2026.
#pragma once
#include <stdint.h>

namespace level_view { struct Draw; }

namespace vk_game
{
constexpr uint32_t version = 3;
using Log = void(__cdecl*)(const char*, ...);
using Texture = uint64_t; // 0 is invalid
struct Vertex
{
    float x, y, u, v; // pixels, top left origin, normalized UVs
    uint32_t rgba; // R is least significant byte
};
struct Rect { int32_t left, top, right, bottom; }; // exclusive right and bottom

// All arrays, HWND and callback are borrowed. Copy inputs before returning.
// Single render thread. No exceptions or allocator ownership cross the DLL boundary.
struct VertexSource { const uint8_t* data; uint32_t count, stride; };
struct IndexSource { const uint16_t* data; uint32_t count; };
struct WorldBuffers
{
    uint32_t generation;
    const VertexSource* vertices;
    uint32_t vbCount;
    const IndexSource* indices;
    uint32_t ibCount;
};

struct Api
{
    uint32_t abi, bytes;
    bool (__cdecl* create)(void* hwnd, Log log, bool validation);
    void (__cdecl* resize)();
    bool (__cdecl* begin)(uint32_t* width, uint32_t* height);
    Texture (__cdecl* texture)(const uint8_t* rgba, uint32_t width, uint32_t height);
    void (__cdecl* release)(Texture id);
    bool (__cdecl* draw)(Texture id, const Vertex* triangles, uint32_t count, const Rect* clip);
    bool (__cdecl* end)();
    bool (__cdecl* destroy)(); // false on validation or lifetime failures
    bool (__cdecl* controls)(); // opt-in negative tests on an active device
    bool (__cdecl* uploadWorld)(const WorldBuffers* sources);
    // vp is row-major, row vectors, depth 0..1. Draw offsets count elements.
    bool (__cdecl* worldFrame)(uint32_t generation, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    bool (__cdecl* unloadWorld)(uint32_t generation);
};
using Query = const Api* (__cdecl*)(); // export GetVkGameApi
// Engine-side state. Never share globals across the module boundary.
inline const Api* api = nullptr;
inline bool selected = false;
inline bool live = false; // N3.4, normal game simulation and camera
inline bool failed = false;
inline bool reachedLevel = false;
inline bool frameOpen = false;
inline bool closing = false;
}

// Native Vulkan game module boundary. GPT-6.3 Astra (Codex), December 2026.
// N4.1 generation-checked texture streaming by Amazon Ergo 1.0 (Bedrock US).
// N4.2 reduced static surface bindings (ABI 5) by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).
#pragma once
#include <stdint.h>

namespace level_view { struct Draw; }
namespace level_texture { struct Mip; }
namespace level_surface { struct Binding; }

namespace vk_game
{
constexpr uint32_t version = 5;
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
    // N4.1 level textures. The image is borrowed for the duration of the
    // call: mipCount level_texture::Mip entries, tightly packed row data in
    // each entry. No owning C++ object or STL container crosses the DLL
    // boundary. verifiedHash is a required out parameter set to the upload's
    // verified FNV-1a 64-bit hash, or zero on failure.
    bool (__cdecl* textureBegin)(uint32_t generation, uint32_t count, uint32_t anisotropy, float mipBias);
    bool (__cdecl* textureUpload)(uint32_t generation, uint32_t id, uint32_t width, uint32_t height,
        uint32_t format, const level_texture::Mip* mips, uint32_t mipCount, uint64_t* verifiedHash);
    bool (__cdecl* textureEnd)(uint32_t generation);
    // N4.2 immutable reduced-surface bindings, one per level shader id
    // including reserved shader 0, and one UV offset per normal vertex buffer
    // (24 or 28, or 0 when that VB has no supported surface layout). Called
    // exactly once per surface generation, after textureEnd and before any
    // worldFrame. The DLL copies both arrays before returning.
    bool (__cdecl* surfaceBegin)(uint32_t generation, const level_surface::Binding* bindings, uint32_t count,
        const uint32_t* uvOffsets, uint32_t vbCount);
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
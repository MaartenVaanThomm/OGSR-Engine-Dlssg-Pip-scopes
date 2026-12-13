#pragma once
// N6 M1 portable rigid draw stream (B). Self-contained (C++ standard library
// only): no D3D/DXGI/Vulkan/engine types appear here. level_view.h includes
// this header and appends one level_rigid::Stream rigid{} at the end of
// level_view::View, so the producer, both render adapters and the observer
// validate and hash the same words.
//
// Vertex is one 24-byte local-space row (position then normal). Draw carries
// the gameplay identity (object, lifetime, model, child, bone), the mesh hash
// of its whole local-space vb/ib (never a hardware read), the selected
// triangle window (first/count/vertices) and both row-major 16-float world
// matrices (world and previous) plus the history flag. Stream is one view's
// draw list for one level generation.
//
// meshHash: FNV-1a 64 over the concatenated whole 24-byte VB rows little
// endian then the whole uint16 IB little endian, no padding, even beyond the
// selected window. modelHash: FNV-1a 64 over the exact debug name bytes
// including any :part suffix, excluding the NUL terminator, no casing
// changes; null or empty returns 0.
//
// validate(): strict structural rules, failing closed. Inactive requires
// generation 0 and no draws; active requires a nonzero generation and at most
// 4096 draws (an empty active view is valid). Per draw: object/child/bone
// < 65535, lifetime > 0, model nonzero, mesh == meshHash, 0 < vertices <=
// vb.size() <= 65536, count > 0 and a multiple of 3, widened first+count <=
// ib.size(), every selected index < vertices, finite vertex data and both
// matrices, affine row-major [3,7,11,15] = 0,0,0,1 on both matrices, and a
// no-history draw keeps previous bitwise identical to world. No duplicate
// (object,lifetime,model,child) tuple in a view. No static or global state.
//
// History::resolve accepts an active stream with valid current data and
// overwrites history and previous per draw, independently per view (pip
// flag). Only the last accepted consecutive DEVICE frame (no wrap) of the
// same level generation reuses the last world as previous with history=true
// for an unchanged (object,lifetime,model,child,bone,mesh) key; every other
// draw gets previous=world bitwise and history=false. Gaps (a missing view
// included, PiP too), key changes and level replacement reset continuity.
// A non-increasing frame in the same generation/view and any generation
// regression are rejected, and a failure never publishes new history. clear()
// drops all continuity on unload. Only key+world metadata of the last view is
// kept per view - never geometry or pointers.
//
// receipt(): 46 uint32 words per draw in dense 0-based order - ordinal,
// object, lifetime, modelLo, modelHi, child, bone, meshLo, meshHi, first,
// count, vertices, history (0/1), generation, world[16], previous[16] as
// float bits. digest(): FNV-1a 64 over those receipt words serialized little
// endian; an empty receipt hashes to the offset basis 0xcbf29ce484222325.
// The sampled-view file <view>.rigid is exactly these raw LE words without a
// header, written by the producer for sampled active views even when empty;
// prior .issued/.trees and LEVELIVE formats are unchanged.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <cstdint>
#include <string>
#include <vector>

namespace level_rigid {

struct Vertex { float position[3]{}; float normal[3]{}; }; // 24 bytes, local space.
static_assert(sizeof(Vertex) == 24, "level_rigid::Vertex must be 24 bytes");

struct Draw { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0, bone=0; uint64_t mesh=0; uint32_t first=0, count=0, vertices=0; bool history=false; float world[16]{}, previous[16]{}; std::vector<Vertex> vb; std::vector<uint16_t> ib; };

struct Stream { bool active=false; uint32_t generation=0; std::vector<Draw> draws; };

inline uint64_t meshHash(const Draw& d);
inline uint64_t modelHash(const char* name);
inline bool validate(const Stream& s);

class History { public: bool resolve(Stream& s, bool pip, uint32_t frame); void clear(); };

inline std::vector<uint32_t> receipt(const Stream& s);
inline uint64_t digest(const Stream& s);

} // namespace level_rigid

#pragma once
// N6 M2 portable skinned draw stream (B). Self-contained (C++ standard
// library only): no D3D/DXGI/Vulkan/engine types appear here. level_view.h
// includes this header and appends one level_skin::Stream skin{} at the end
// of level_view::View, so the producer, both render adapters and the
// observer validate and hash the same words. Additive -level_skin exact
// opt-in on top of a valid -level_rigid pairing: no change to the prior
// mode, the SDR reference, gameplay or the existing static and rigid
// formats.
//
// Vertex is one 48-byte local-space row: position, normal, four uint16
// joints and four float weights (offsets 0, 12, 24, 32). Mesh is one shared
// immutable geometry (influences 1..4 plus whole vb/ib). Draw references
// that geometry through a shared_ptr<const Mesh> and carries the gameplay
// identity (object, lifetime, model, child), the mesh hash of the whole
// immutable vb/ib payload (never a hardware read), the selected triangle
// window (first/count/vertices), both row-major 16-float world matrices
// (world and previous) plus the history flag, and both palettes of 12-float
// bone rows (palette and previousPalette). Each bone row is 3 consecutive
// float4 rows exactly as fill_array uploads them (xyz dot input + w
// translation). Stream is one view's draw list for one level generation.
//
// Weight packing matches FSkinned.cpp exactly: influences is the number of
// slots per vertex (including zero weights), missing slots must be joint
// and weight zero, and the stored weights hold the quantized explicit
// inputs plus one residual. q(w) = float(floor(w * 255.f + .5f)) / 255.f;
// the residual is reconstructed in float32 by subtracting the explicit
// weights sequentially from 1. 1W = [1] (the single slot is the residual),
// 2W = [1-q(w), q(w)] (residual first), 3W and 4W = explicit q(w0..n-2)
// then the residual last. Quantization can make the residual slightly
// negative (the synthetic two-0.5-weights 3W case gives -1/255); that value
// is preserved as is - no repairs to a negative residual and no
// renormalizing.
//
// meshHash: FNV-1a 64 over the uint32 influences, vb size and ib size,
// then the whole 48-byte VB rows little endian (including the uint16
// joints), then the whole uint16 IB little endian. The exact model hash
// stays level_rigid::modelHash (the debug name bytes including any :part
// suffix, excluding NUL). No object pointers appear in any hash.
//
// validate(): strict structural rules, failing closed. Inactive requires
// generation 0 and no draws; active requires a nonzero generation and at
// most 4096 draws (an empty active view is valid). Per draw: object/child
// < 65535, lifetime > 0, model nonzero, mesh == meshHash of the referenced
// immutable geometry, 0 < vertices <= vb.size() <= 65536, count > 0 and a
// multiple of 3, widened first+count <= ib.size(), every selected index <
// vertices, finite vertex data (positions, normals, weights) and both
// matrices, affine row-major [3,7,11,15] = 0,0,0,1 on both matrices, a
// no-history draw keeps previous bitwise identical to world and
// previousPalette bitwise identical to palette, and no duplicate
// (object,lifetime,model,child) tuple in a view. Per mesh: influences 1..4,
// missing slots zero, weights finite and summing within 1e-5 of 1, the
// stored explicit weights in [0,1], the float32-reconstructed residual
// within [-1/255-1e-5, 1.00001], and every referenced joint index below
// the palette size. Palettes are 1..128 bones for this paired profile,
// both palette sizes equal and all bone rows finite. The geometry is
// immutable: repeated mesh checks (hash and payload) are amortized within
// one validate pass, and nothing is trusted across passes. No static or
// global state.
//
// History::resolve accepts an active stream with valid current data and
// overwrites history, previous and previousPalette per draw, independently
// per view (pip flag); their input values are never inspected. Only the
// last accepted consecutive DEVICE frame (no wrap) of the same level
// generation reuses the last world and palette as previous/previousPalette
// with history=true for an unchanged (object,lifetime,model,child,palette
// size,mesh) key - the M1 key with the bone replaced by the palette size.
// Every other draw resets bitwise (previous = world, previousPalette =
// palette, history = false), so an invisible draw means absent history on
// reappearance, independently per main/PiP. Gaps (a missing view included,
// PiP too), key changes and level replacement reset continuity. A
// non-increasing frame in the same generation/view and any generation
// regression are rejected, and a failure never mutates the stream or
// publishes new history. clear() drops all continuity on unload. Only
// key+world+palette metadata of the last accepted view is kept per view -
// never geometry or pointers.
//
// receipt(): per issued draw 47 + 24 * boneCount uint32 words in issue
// order without a file header - ordinal, object, lifetime, modelLo,
// modelHi, child, meshLo, meshHi, first, count, vertices, influences,
// boneCount, history (0/1), generation (15), world[16], previous[16] as
// float bits (47), then the current palette (boneCount*12) and the
// previous palette (boneCount*12); no other bytes. digest(): FNV-1a 64
// over all those words in issue order. keyDigest(): one FNV-1a 64 stream
// continued across the ordered draws over the per-draw key input -
// ordinal, object, lifetime, modelLo, modelHi, child, first, count,
// vertices, influences, boneCount (11), world[16] and the current palette
// (boneCount*12); the R4 actual key hashes that input independently. An
// empty active view hashes to the offset basis 0xcbf29ce484222325 and
// produces a zero-byte <view>.skin file from the producer; inactive views
// never write one. The .skin file is exactly these raw LE words without a
// header. The shader writes id 0xc0000000|ordinal; the older 0x80000000
// rigid and static ID spaces are unchanged.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <cstdint>
#include <memory>
#include <vector>

namespace level_skin {

struct Vertex { float position[3]{}, normal[3]{}; uint16_t joints[4]{}; float weights[4]{}; }; // 48 bytes, 0 12 24 32.
static_assert(sizeof(Vertex) == 48, "level_skin::Vertex must be 48 bytes");

struct Mesh { uint32_t influences=0; std::vector<Vertex> vb; std::vector<uint16_t> ib; }; // Shared immutable geometry.

struct Bone { float rows[12]{}; }; // 3 consecutive float4 rows, xyz dot input + w translation.
static_assert(sizeof(Bone) == 48, "level_skin::Bone must be 48 bytes");

struct Draw { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0; uint64_t mesh=0; uint32_t first=0,count=0,vertices=0; bool history=false; float world[16]{}, previous[16]{}; std::shared_ptr<const Mesh> geometry; std::vector<Bone> palette, previousPalette; };

struct Stream { bool active=false; uint32_t generation=0; std::vector<Draw> draws; };

inline uint64_t meshHash(const Mesh& m);
inline bool validate(const Stream& s);
inline std::vector<uint32_t> receipt(const Stream& s);
inline uint64_t digest(const Stream& s);
inline uint64_t keyDigest(const Stream& s);

class History { public: bool resolve(Stream& s, bool pip, uint32_t frame); void clear(); };

} // namespace level_skin

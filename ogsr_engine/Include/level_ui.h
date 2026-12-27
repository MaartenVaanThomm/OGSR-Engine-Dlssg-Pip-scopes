#pragma once
// N6 M4 portable flat UI display pass (B). Self-contained C++ standard
// library only: no D3D/DXGI/engine types, no Windows dependency, no path
// strings and no GPU handles appear in any portable type here. This header
// is the frozen interface between the collector (H), the native D3D12
// display pass (A), the D3D11 reference observer (C), the image resolver
// (G), the CPU issue mirror (D) and the offline checker (E): exactly one
// authored Frame per device frame, in actual issue order, validated and
// serialized here.
//
// All structures are aggregates with zero defaults, so default
// construction yields zero/empty members and aggregate initialization
// stays available. The types describe one strictly opt-in diagnostic flat
// display pass and change no earlier mode.
//   Role    the six supported UI contributions with fixed values 1..6;
//           any other stored value is invalid,
//   Vertex  the 20-byte raw transformed-lighting args the shaders consume:
//           float x, y; packed 0xAARRGGBB color; float u, v. z and w are
//           set in the vertex shader,
//   Image   base mip tightly packed original stored bytes RGBA8 UNORM (for
//           Movie roles the stored V U Y A decoder bytes), with no
//           transfer or alpha alteration ever applied. hash is FNV-1a 64
//           over the raw rgba bytes only,
//   Draw    one submitted primitive list: role, font shadow flag, the
//           half-open clip rectangle clip[4] = l,t,r,b in display pixels
//           already clamped to [0,width] x [0,height] (zero area allowed),
//           the logical normalized lowercase texture name, the immutable
//           shared image and the exact CPU vertex args in issue order,
//   Frame   one DEVICE frame: positive device frame number, display
//           extent 1..16384, menu and sample flags, at most 4096 draws
//           and at most 262144 vertices in total. A frame with zero draws
//           is valid,
//   Result  the renderer response: issued draw count and digest over the
//           actual D3D12 issued order for every rendered frame;
//           before/after readback rows exist for sampled frames only.
//
// validate(const Frame&) is the frozen seam and fails closed on:
//  - frame: device frame 0, extent outside 1..16384, more than 4096 draws
//    or more than 262144 vertices in total,
//  - draw: unknown role; non-finite x, y, u or v in any vertex; a clip
//    rectangle outside 0 <= l <= r <= width, 0 <= t <= b <= height; a
//    shadow flag on anything but the Glyph, Inverse and TintedGlyph fonts
//    (whether a foreground follows its shadow is an offline check),
//  - Reticle draws: line lists with an even positive vertex count, no
//    name and no image,
//  - all other draws: triangle lists with a positive vertex count that is
//    a multiple of 3 (Glyph, Inverse and TintedGlyph a multiple of 6), a
//    nonempty normalized lowercase logical texture name of at most 255 bytes with
//    no embedded nul and no forward slashes (original separators are
//    backslashes) and no ASCII uppercase, and an image,
//  - image: extent outside 1..16384, rgba length not exactly
//    width*height*4, more than 128 MiB of payload, hash 0, a recomputed
//    hash mismatch on sampled frames (B recomputes on samples; the hash
//    must be nonzero on every frame), or more than 256 MiB of distinct
//    payload per frame counted once per distinct pointer: the same
//    immutable shared image referenced by many draws counts once, equal
//    bytes behind different pointers count separately. There is no
//    duplicate identity constraint.
//
// receipt(const Frame&) is the frozen draws.bin grammar, parsed exactly by
// the offline checker: little-endian uint32 words, a 14-word header per
// draw - ordinal (0-based), role, shadow 0/1, clip l, clip t, clip r,
// clip b, name FNV-1a 64 lo hi (exact std::string bytes, zero hash for
// Reticle), image width, image height, image hash lo hi (zeroes for
// Reticle), vertex count - followed by 5 words per vertex x, y, color, u,
// v bit exact. digest(const Frame&) is FNV-1a 64 over those words
// serialized little endian, host-endianness independent; an empty receipt
// hashes to the offset basis 0xcbf29ce484222325. The frame identity and
// flags are not receipt words; they travel in the log row.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace level_ui {

enum class Role : uint32_t { Artwork=1, Glyph=2, Inverse=3, Reticle=4, Movie=5, TintedGlyph=6 };
struct Vertex { float x{},y{}; uint32_t color{}; float u{},v{}; }; // 20-byte raw TL args, packed 0xAARRGGBB. z,w set in VS
static_assert(sizeof(Vertex) == 20, "level_ui::Vertex must be 20 bytes");

// R4 draws the UI with anisotropy 16. A sampler may ask for it only on a device that has the
// samplerAnisotropy feature enabled.
struct SamplerAnisotropy { bool enable; float max; };
constexpr SamplerAnisotropy samplerAnisotropy(bool deviceFeature) noexcept
{
    return deviceFeature ? SamplerAnisotropy{true, 16.f} : SamplerAnisotropy{false, 1.f};
}
struct Image { uint32_t width{},height{}; uint64_t hash{}; std::vector<uint8_t> rgba; }; // base mip tightly packed original stored bytes RGBA8 UNORM, no transfer or alpha alteration. movie V U Y A. hash=FNV1a64 of raw rgba bytes only.
struct Draw { Role role{}; bool shadow{}; int32_t clip[4]{}; std::string name; std::shared_ptr<const Image> image; std::vector<Vertex> vertices; };
struct Frame { uint32_t deviceFrame{},width{},height{}; bool menu{},sample{}; std::vector<Draw> draws; };
struct Result { uint32_t issued{}; uint64_t digest{}; std::vector<uint8_t> before,after; }; // D3D12 actual issued order. No readbacks unless sample.

namespace detail {

// FNV-1a 64 over explicit little-endian words; host-endianness independent.
inline constexpr uint64_t kFnvOffsetBasis = 0xcbf29ce484222325ULL;
inline constexpr uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr uint32_t kMaxExtent = 16384u;
inline constexpr size_t kMaxDraws = 4096;
inline constexpr size_t kMaxVertices = 262144;
inline constexpr uint64_t kMaxImageBytes = 128ull * 1024ull * 1024ull;
inline constexpr uint64_t kMaxFrameImageBytes = 256ull * 1024ull * 1024ull;
inline constexpr uint64_t kMaxNameBytes = 255;

inline void fnvByte(uint64_t& state, uint8_t b) {
    state ^= static_cast<uint64_t>(b);
    state *= kFnvPrime;
}

inline void fnvU32(uint64_t& state, uint32_t v) {
    fnvByte(state, static_cast<uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 8) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 16) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 24) & 0xFFu));
}

inline uint32_t floatBits(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

} // namespace detail

// FNV-1a 64, standard offset basis 0xcbf29ce484222325, prime 1099511628211.
inline uint64_t hashBytes(const void* data, size_t size) {
    uint64_t state = detail::kFnvOffsetBasis;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i)
        detail::fnvByte(state, p[i]);
    return state;
}

namespace detail {

// Logical normalized lowercase texture name: nonempty, <=255 bytes, no
// embedded nul, original separators are backslashes (so no forward
// slashes), no ASCII uppercase.
inline bool validName(const std::string& name) {
    if (name.empty() || name.size() > kMaxNameBytes)
        return false;
    for (const char c : name) {
        if (c == '\0' || c == '/' || (c >= 'A' && c <= 'Z'))
            return false;
    }
    return true;
}

// Per-image rules, run once per distinct pointer per frame. The hash is
// recomputed and required equal on sampled frames and required nonzero on
// every frame.
inline bool validImage(const Image& image, bool sample) {
    if (image.width == 0u || image.width > kMaxExtent || image.height == 0u || image.height > kMaxExtent)
        return false;
    const uint64_t length = static_cast<uint64_t>(image.width) * static_cast<uint64_t>(image.height) * 4ull;
    if (length > kMaxImageBytes)
        return false;
    if (static_cast<uint64_t>(image.rgba.size()) != length)
        return false;
    if (image.hash == 0ull)
        return false;
    if (sample && image.hash != hashBytes(image.rgba.data(), image.rgba.size()))
        return false;
    return true;
}

// Per-draw structural rules against the frame extent.
inline bool validDraw(const Draw& d, uint32_t width, uint32_t height) {
    const uint32_t role = static_cast<uint32_t>(d.role);
    if (role < static_cast<uint32_t>(Role::Artwork) || role > static_cast<uint32_t>(Role::TintedGlyph))
        return false;
    const size_t count = d.vertices.size();
    if (role == static_cast<uint32_t>(Role::Reticle)) {
        // Even positive line list, no name and no image.
        if (count == 0u || (count & 1u) != 0u)
            return false;
        if (!d.name.empty() || d.image)
            return false;
    } else {
        // Positive triangle list, multiple of 3; the fonts multiple of 6.
        if (count == 0u || count % 3u != 0u)
            return false;
        if ((role == static_cast<uint32_t>(Role::Glyph) || role == static_cast<uint32_t>(Role::Inverse) ||
             role == static_cast<uint32_t>(Role::TintedGlyph)) && count % 6u != 0u)
            return false;
        if (!validName(d.name) || !d.image)
            return false;
    }
    // Shadow is a font-only flag; foreground-follows-shadow is offline.
    if (d.shadow && d.role != Role::Glyph && d.role != Role::Inverse && d.role != Role::TintedGlyph)
        return false;
    // Half-open clip already clamped to [0,width] x [0,height]; zero area allowed.
    const int32_t l = d.clip[0], t = d.clip[1], r = d.clip[2], b = d.clip[3];
    if (l < 0 || t < 0 || r < 0 || b < 0)
        return false;
    if (l > r || t > b)
        return false;
    if (r > static_cast<int32_t>(width) || b > static_cast<int32_t>(height))
        return false;
    for (const Vertex& v : d.vertices) {
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.u) || !std::isfinite(v.v))
            return false;
    }
    return true;
}

} // namespace detail

inline bool validate(const Frame& frame) {
    if (frame.deviceFrame == 0u)
        return false;
    if (frame.width == 0u || frame.width > detail::kMaxExtent || frame.height == 0u || frame.height > detail::kMaxExtent)
        return false;
    if (frame.draws.size() > detail::kMaxDraws)
        return false;
    size_t total = 0;
    for (const Draw& d : frame.draws) {
        if (!detail::validDraw(d, frame.width, frame.height))
            return false;
        total += d.vertices.size();
    }
    if (total > detail::kMaxVertices)
        return false;
    // Distinct images by pointer: per-image rules and the payload budget run
    // once per pointer. Identical bytes behind different pointers are
    // distinct payloads; shared immutable images are one payload.
    std::vector<const Image*> images;
    for (const Draw& d : frame.draws) {
        if (d.image)
            images.push_back(d.image.get());
    }
    std::sort(images.begin(), images.end());
    images.erase(std::unique(images.begin(), images.end()), images.end());
    uint64_t payload = 0;
    for (const Image* image : images) {
        if (!detail::validImage(*image, frame.sample))
            return false;
        payload += static_cast<uint64_t>(image->rgba.size());
        if (payload > detail::kMaxFrameImageBytes)
            return false;
    }
    return true;
}

// draws.bin words exactly as documented above; serialized unconditionally,
// validation is the caller's gate.
inline std::vector<uint32_t> receipt(const Frame& frame) {
    std::vector<uint32_t> words;
    uint32_t ordinal = 0;
    for (const Draw& d : frame.draws) {
        const bool reticle = d.role == Role::Reticle;
        words.push_back(ordinal++);
        words.push_back(static_cast<uint32_t>(d.role));
        words.push_back(d.shadow ? 1u : 0u);
        words.push_back(static_cast<uint32_t>(d.clip[0]));
        words.push_back(static_cast<uint32_t>(d.clip[1]));
        words.push_back(static_cast<uint32_t>(d.clip[2]));
        words.push_back(static_cast<uint32_t>(d.clip[3]));
        const uint64_t nameHash = reticle ? 0ull : hashBytes(d.name.data(), d.name.size());
        words.push_back(static_cast<uint32_t>(nameHash & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(nameHash >> 32));
        const Image* image = reticle ? nullptr : d.image.get();
        words.push_back(image ? image->width : 0u);
        words.push_back(image ? image->height : 0u);
        const uint64_t imageHash = image ? image->hash : 0ull;
        words.push_back(static_cast<uint32_t>(imageHash & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(imageHash >> 32));
        words.push_back(static_cast<uint32_t>(d.vertices.size()));
        for (const Vertex& v : d.vertices) {
            words.push_back(detail::floatBits(v.x));
            words.push_back(detail::floatBits(v.y));
            words.push_back(v.color);
            words.push_back(detail::floatBits(v.u));
            words.push_back(detail::floatBits(v.v));
        }
    }
    return words;
}

// FNV-1a 64 over the receipt words serialized little endian; an empty
// receipt hashes to the offset basis 0xcbf29ce484222325.
inline uint64_t digest(const Frame& frame) {
    const std::vector<uint32_t> words = receipt(frame);
    uint64_t state = detail::kFnvOffsetBasis;
    for (const uint32_t word : words)
        detail::fnvU32(state, word);
    return state;
}

} // namespace level_ui

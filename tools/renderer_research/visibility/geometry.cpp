#include "geometry.h"

#include <unordered_set>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace visibility {
namespace {

constexpr char kMagic[4] = {'R', '5', 'V', 'S'};
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kMinLeaves = 1;
constexpr std::uint32_t kMaxLeaves = 65535;
constexpr std::size_t kHeaderSize = 16;
constexpr std::size_t kMatrixBytes = 256; // 4 matrices x 16 binary32 values.
constexpr std::size_t kRowBytes = 28;     // uint32 ID + six binary32 bounds.
constexpr std::size_t kFixedSize = kHeaderSize + kMatrixBytes; // 272.

std::uint32_t load_u32_le(const char* p) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(p[0])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(p[1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(p[2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(p[3])) << 24);
}

float load_f32_le(const char* p) {
    std::uint32_t bits = load_u32_le(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

[[noreturn]] void fail(const std::string& what) {
    throw std::runtime_error("visibility::read: " + what);
}

} // namespace

Geometry read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        fail("cannot open file");
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    if (size < 0 || size > std::streamoff(kFixedSize + kMaxLeaves * kRowBytes))
        fail("unreadable or oversized geometry");
    file.seekg(0);
    std::vector<char> bytes(static_cast<std::size_t>(size));
    if (!file.read(bytes.data(), bytes.size()) || file.peek() != EOF || file.bad())
        fail("incomplete or changing geometry");
    if (bytes.size() < kHeaderSize)
        fail("truncated header");

    const char* data = bytes.data();
    if (std::memcmp(data, kMagic, sizeof kMagic) != 0)
        fail("malformed magic");
    if (load_u32_le(data + 4) != kVersion)
        fail("malformed version");
    const std::uint32_t frame = load_u32_le(data + 8);
    const std::uint32_t count = load_u32_le(data + 12);
    if (count < kMinLeaves || count > kMaxLeaves)
        fail("leaf count outside 1..65535");

    const std::size_t expected = kFixedSize + static_cast<std::size_t>(count) * kRowBytes;
    if (bytes.size() < expected)
        fail("missing or truncated data");
    if (bytes.size() > expected)
        fail("extra data");

    Geometry out;
    out.frame = frame;
    const char* matrices = data + kHeaderSize;
    for (int m = 0; m < 4; ++m)
        for (int i = 0; i < 16; ++i) {
            const float value = load_f32_le(matrices + (m * 16 + i) * 4);
            if (!std::isfinite(value))
                fail("nonfinite matrix value");
            out.matrices[m][i] = value;
        }

    out.leaves.reserve(count);
    const char* rows = data + kFixedSize;
    std::unordered_set<std::uint32_t> seen;
    for (std::uint32_t n = 0; n < count; ++n) {
        const char* row = rows + n * kRowBytes;
        const std::uint32_t id = load_u32_le(row);
        if (id == 0)
            fail("zero leaf ID");
        if (!seen.insert(id).second)
            fail("duplicate leaf ID");
        Leaf leaf;
        leaf.id = id;
        for (int i = 0; i < 6; ++i) {
            const float value = load_f32_le(row + 4 + i * 4);
            if (!std::isfinite(value))
                fail("nonfinite bound");
            leaf.bounds[i] = value;
        }
        for (int axis = 0; axis < 3; ++axis)
            if (leaf.bounds[axis] > leaf.bounds[axis + 3])
                fail("unordered bounds");
        out.leaves.push_back(leaf);
    }
    return out;
}

} // namespace visibility

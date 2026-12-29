#pragma once
// Leads 470 and 474: the built-in shader file. Every native shader the renderer can ask for is
// compiled offline (tools/r5_shaders) and found here by a hash of the complete compiler input, so a
// changed source, define, entry, target or flag never finds old bytecode. Standard library only.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace r5_shader_pack
{
using Digest = std::array<std::uint8_t, 32>;

class Sha256
{
public:
    void add(const void* data, std::size_t size) noexcept
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        total_ += size;
        while (size > 0)
        {
            const std::size_t take = (std::min)(size, block_.size() - used_);
            std::memcpy(block_.data() + used_, bytes, take);
            used_ += take;
            bytes += take;
            size -= take;
            if (used_ == block_.size())
            {
                mix();
                used_ = 0;
            }
        }
    }

    Digest finish() noexcept
    {
        const std::uint64_t bits = total_ * 8;
        const std::uint8_t one = 0x80, zero = 0;
        add(&one, 1);
        while (used_ != 56)
            add(&zero, 1);
        std::uint8_t length[8];
        for (int i = 0; i < 8; ++i)
            length[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
        add(length, 8);
        Digest out{};
        for (std::size_t i = 0; i < 32; ++i)
            out[i] = static_cast<std::uint8_t>(state_[i / 4] >> (24 - 8 * (i % 4)));
        return out;
    }

private:
    void mix() noexcept
    {
        static constexpr std::uint32_t k[64] = {0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
            0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
            0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c,
            0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = std::uint32_t{block_[4 * i]} << 24 | std::uint32_t{block_[4 * i + 1]} << 16 |
                std::uint32_t{block_[4 * i + 2]} << 8 | std::uint32_t{block_[4 * i + 3]};
        for (int i = 16; i < 64; ++i)
            w[i] = w[i - 16] + (std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
                (std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10));
        std::array<std::uint32_t, 8> s = state_;
        for (int i = 0; i < 64; ++i)
        {
            const std::uint32_t t1 = s[7] + (std::rotr(s[4], 6) ^ std::rotr(s[4], 11) ^ std::rotr(s[4], 25)) +
                ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
            const std::uint32_t t2 = (std::rotr(s[0], 2) ^ std::rotr(s[0], 13) ^ std::rotr(s[0], 22)) +
                ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            s = {t1 + t2, s[0], s[1], s[2], s[3] + t1, s[4], s[5], s[6]};
        }
        for (std::size_t i = 0; i < 8; ++i)
            state_[i] += s[i];
    }

    std::array<std::uint32_t, 8> state_{
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t total_ = 0;
};

struct Define
{
    const char* name;
    const char* value;
};

// The complete compiler input. Text may be null; null and "" are different inputs.
struct Request
{
    std::string_view source;
    const char* name = nullptr;
    std::span<const Define> defines;
    const char* entry = nullptr;
    const char* target = nullptr;
    std::uint32_t flags1 = 0;
    std::uint32_t flags2 = 0;
};

// Every part carries its length, so no two different inputs give the same bytes.
inline Digest key(const Request& request) noexcept
{
    Sha256 hash;
    const auto number = [&](std::uint64_t value) {
        std::uint8_t bytes[8];
        for (int i = 0; i < 8; ++i)
            bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
        hash.add(bytes, sizeof(bytes));
    };
    const auto text = [&](const char* value) {
        number(value ? 1 : 0);
        const std::size_t size = value ? std::strlen(value) : 0;
        number(size);
        hash.add(value, size);
    };
    hash.add("R5SHADER1", 9);
    number(request.source.size());
    hash.add(request.source.data(), request.source.size());
    text(request.name);
    number(request.defines.size());
    for (const Define& define : request.defines)
    {
        text(define.name);
        text(define.value);
    }
    text(request.entry);
    text(request.target);
    number(request.flags1);
    number(request.flags2);
    return hash.finish();
}

inline std::string hex(const Digest& digest)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : digest)
    {
        out.push_back(digits[byte >> 4]);
        out.push_back(digits[byte & 15]);
    }
    return out;
}

// File: magic, compiler version text, count, then rows sorted by key (key, offset, size), then code.
inline constexpr char kMagic[8] = {'R', '5', 'S', 'H', 'P', 'K', '0', '1'};
inline constexpr std::size_t kCompilerBytes = 32;
inline constexpr std::size_t kHeaderBytes = sizeof(kMagic) + kCompilerBytes + 8;
inline constexpr std::size_t kRowBytes = 40;

inline std::uint32_t read32(const std::uint8_t* at) noexcept
{
    return std::uint32_t{at[0]} | std::uint32_t{at[1]} << 8 | std::uint32_t{at[2]} << 16 | std::uint32_t{at[3]} << 24;
}

using Entry = std::pair<Digest, std::vector<std::uint8_t>>;

// Empty result: two entries with one key.
inline std::vector<std::uint8_t> write(std::vector<Entry> entries, std::string_view compiler)
{
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.first < b.first; });
    for (std::size_t i = 1; i < entries.size(); ++i)
        if (entries[i - 1].first == entries[i].first)
            return {};
    std::vector<std::uint8_t> out(kMagic, kMagic + sizeof(kMagic));
    const auto number = [&](std::size_t value) {
        for (int i = 0; i < 4; ++i)
            out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    for (std::size_t i = 0; i < kCompilerBytes; ++i)
        out.push_back(i + 1 < kCompilerBytes && i < compiler.size() ? static_cast<std::uint8_t>(compiler[i]) : 0);
    number(entries.size());
    number(0);
    std::size_t offset = kHeaderBytes + entries.size() * kRowBytes;
    for (const Entry& entry : entries)
    {
        out.insert(out.end(), entry.first.begin(), entry.first.end());
        number(offset);
        number(entry.second.size());
        offset += entry.second.size();
    }
    for (const Entry& entry : entries)
        out.insert(out.end(), entry.second.begin(), entry.second.end());
    return out;
}

// A view of the file. A damaged file has no entries, so every request compiles as before.
class Pack
{
public:
    Pack() = default;
    explicit Pack(std::span<const std::uint8_t> file) noexcept
    {
        if (file.size() < kHeaderBytes || std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0)
            return;
        const std::size_t count = read32(file.data() + kHeaderBytes - 8);
        if (count > (file.size() - kHeaderBytes) / kRowBytes)
            return;
        const std::size_t codeStart = kHeaderBytes + count * kRowBytes;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::uint8_t* row = file.data() + kHeaderBytes + i * kRowBytes;
            const std::size_t offset = read32(row + 32), size = read32(row + 36);
            if (size == 0 || offset < codeStart || offset > file.size() || size > file.size() - offset)
                return;
            if (i > 0 && std::memcmp(row - kRowBytes, row, 32) >= 0)
                return;
        }
        file_ = file;
        count_ = count;
    }

    std::size_t count() const noexcept { return count_; }
    std::string_view compiler() const noexcept
    {
        return count_ ? std::string_view(reinterpret_cast<const char*>(file_.data()) + sizeof(kMagic)) : std::string_view();
    }

    std::span<const std::uint8_t> find(const Digest& digest) const noexcept
    {
        std::size_t low = 0, high = count_;
        while (low < high)
        {
            const std::size_t middle = (low + high) / 2;
            const std::uint8_t* row = file_.data() + kHeaderBytes + middle * kRowBytes;
            const int order = std::memcmp(row, digest.data(), digest.size());
            if (order == 0)
                return file_.subspan(read32(row + 32), read32(row + 36));
            (order < 0 ? low : high) = order < 0 ? middle + 1 : middle;
        }
        return {};
    }

private:
    std::span<const std::uint8_t> file_;
    std::size_t count_ = 0;
};
} // namespace r5_shader_pack

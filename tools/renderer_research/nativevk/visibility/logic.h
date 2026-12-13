#pragma once
// Pure (std plus visibility/geometry.h) logic for the Phase 4.2 Vulkan visibility
// test: oracle mask parsing, a double-precision CPU frustum test, a host model of
// the ordered compaction in cull_vk.hlsl, and image comparison helpers.
// Nothing here touches Vulkan, so it is unit tested without a GPU.
//
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
#include "geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace visvk {

constexpr std::uint32_t kSentinel = 0xFFFFFFFFu;
constexpr std::uint32_t kBinStride = 130;  // words per group: [count, 64 ids, count, 64 ids] with ids at +1 / +66
constexpr double kTolerance = 0.0001;      // homogeneous clip units, same as overlap/frustum.py

struct MaskRow { std::uint32_t id = 0, view[2] = {0, 0}; };  // view[0] PiP, view[1] main

struct MaskFile {
    std::uint32_t frame = 0, count = 0;
    std::vector<MaskRow> rows;
    std::vector<std::vector<std::uint32_t>> bins[2];  // bins[view][group] = ordered IDs
};

inline std::size_t groupCount(std::size_t leaves) { return (leaves + 63) / 64; }

// Parses the R5MASK text written by visibility11 / the oracle (LF or CRLF).
inline MaskFile parseMask(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    auto fail = [](const std::string& what) { throw std::runtime_error("mask: " + what); };
    auto next = [&] {
        if (!std::getline(in, line)) fail("truncated");
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return std::istringstream(line);
    };
    MaskFile m;
    {
        auto s = next();
        std::string tag; unsigned version = 0;
        if (!(s >> tag >> version >> m.frame >> m.count) || tag != "R5MASK" || version != 1) fail("bad header");
    }
    for (std::uint32_t i = 0; i < m.count; ++i) {
        auto s = next();
        MaskRow r;
        if (!(s >> r.id >> r.view[0] >> r.view[1]) || r.view[0] > 1 || r.view[1] > 1) fail("bad row");
        m.rows.push_back(r);
    }
    const std::size_t groups = groupCount(m.count);
    for (auto& b : m.bins) b.resize(groups);
    for (std::size_t g = 0; g < groups; ++g)
        for (int v = 0; v < 2; ++v) {
            auto s = next();
            std::string tag, view; std::size_t group = 0, n = 0;
            if (!(s >> tag >> group >> view >> n) || tag != "BIN" || group != g || view != (v ? "main" : "pip")) fail("bad bin row");
            auto& ids = m.bins[v][g];
            for (std::size_t k = 0; k < n; ++k) {
                std::uint32_t id;
                if (!(s >> id)) fail("short bin row");
                ids.push_back(id);
            }
        }
    return m;
}

// Independent CPU reference: row vectors, all eight corners, D3D clip half-spaces,
// reject only when every corner is outside one plane by more than kTolerance.
inline bool cpuBoxVisible(const visibility::Leaf& leaf, const float view[16], const float proj[16]) {
    double best[6];
    std::fill(best, best + 6, -1e300);
    for (int c = 0; c < 8; ++c) {
        double p[4] = {leaf.bounds[(c & 1) ? 3 : 0], leaf.bounds[(c & 2) ? 4 : 1], leaf.bounds[(c & 4) ? 5 : 2], 1.0};
        double a[4] = {}, v[4] = {};
        for (int col = 0; col < 4; ++col) for (int r = 0; r < 4; ++r) a[col] += p[r] * view[r * 4 + col];
        for (int col = 0; col < 4; ++col) for (int r = 0; r < 4; ++r) v[col] += a[r] * proj[r * 4 + col];
        const double d[6] = {v[0] + v[3], v[3] - v[0], v[1] + v[3], v[3] - v[1], v[2], v[3] - v[2]};
        for (int k = 0; k < 6; ++k) best[k] = std::max(best[k], d[k]);
    }
    for (double b : best) if (b < -kTolerance) return false;
    return true;
}

inline MaskFile cpuMask(const visibility::Geometry& g) {
    MaskFile m;
    m.frame = g.frame;
    m.count = static_cast<std::uint32_t>(g.leaves.size());
    for (auto& b : m.bins) b.resize(groupCount(g.leaves.size()));
    for (std::size_t i = 0; i < g.leaves.size(); ++i) {
        MaskRow r;
        r.id = g.leaves[i].id;
        r.view[0] = cpuBoxVisible(g.leaves[i], g.matrices[0], g.matrices[1]);
        r.view[1] = cpuBoxVisible(g.leaves[i], g.matrices[2], g.matrices[3]);
        m.rows.push_back(r);
        for (int v = 0; v < 2; ++v) if (r.view[v]) m.bins[v][i / 64].push_back(r.id);
    }
    return m;
}

inline std::vector<std::uint32_t> visibleIds(const MaskFile& m, int view) {
    std::vector<std::uint32_t> ids;
    for (auto& r : m.rows) if (r.view[view]) ids.push_back(r.id);
    return ids;
}

// Host model of CompactMain: slot = (sum of earlier groups' counts) + (visible
// leaves before this one in its group). Returns slot -> leaf index (kSentinel when
// unused); `total` is the draw count. Throws on a slot collision or overflow.
inline std::vector<std::uint32_t> emulateCompact(const std::vector<std::uint32_t>& flags, std::uint32_t& total) {
    const std::size_t n = flags.size(), groups = groupCount(n);
    std::vector<std::uint32_t> counts(groups, 0);
    for (std::size_t i = 0; i < n; ++i) counts[i / 64] += flags[i];
    total = 0;
    for (auto c : counts) total += c;
    std::vector<std::uint32_t> slots(n, kSentinel);
    for (std::size_t i = 0; i < n; ++i) {
        if (!flags[i]) continue;
        std::uint32_t offset = 0, rank = 0;
        for (std::size_t g = 0; g < i / 64; ++g) offset += counts[g];
        for (std::size_t j = (i / 64) * 64; j < i; ++j) rank += flags[j];
        auto& s = slots.at(offset + rank);
        if (s != kSentinel) throw std::runtime_error("compaction slot collision");
        s = static_cast<std::uint32_t>(i);
    }
    return slots;
}

// ---- image helpers ----
struct ImageStats { std::size_t lit = 0; std::map<std::uint32_t, std::size_t> ids; };

inline ImageStats imageStats(const std::vector<std::uint32_t>& px) {
    ImageStats s;
    for (auto v : px) if (v) { ++s.lit; ++s.ids[v]; }
    return s;
}

// Number of differing pixels; index of the first one in `first` (or -1).
inline std::size_t diffPixels(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b, long long& first) {
    first = -1;
    if (a.size() != b.size()) { first = 0; return std::max(a.size(), b.size()); }
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size(); ++i) if (a[i] != b[i]) { if (!n) first = static_cast<long long>(i); ++n; }
    return n;
}

}  // namespace visvk

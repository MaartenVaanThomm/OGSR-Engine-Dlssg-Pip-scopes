// GPU-free tests for logic.h. Optional dataset check:
//   visibility_vk_logic_test [<visibility-inputs>/tree]   (or env VISVK_DATASET)
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
#include "logic.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", what.c_str()); }
}
std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s; s << f.rdbuf();
    return s.str();
}
}  // namespace

int main(int argc, char** argv) {
    using namespace visvk;
    // Compaction model: random flags, several sizes including a one-lane tail.
    std::mt19937 rng(7);
    for (std::size_t n : {1u, 63u, 64u, 65u, 257u, 665u, 1000u}) {
        for (int density : {0, 1, 3, 10}) {
            std::vector<std::uint32_t> flags(n);
            for (auto& f : flags) f = density == 0 ? 0 : (density == 10 ? 1 : (rng() % 10) < static_cast<unsigned>(density * 3));
            std::uint32_t total = 0;
            auto slots = emulateCompact(flags, total);
            std::vector<std::uint32_t> want;
            for (std::size_t i = 0; i < n; ++i) if (flags[i]) want.push_back(static_cast<std::uint32_t>(i));
            check(total == want.size(), "total n=" + std::to_string(n));
            bool ok = true;
            for (std::size_t k = 0; k < n; ++k) ok &= slots[k] == (k < want.size() ? want[k] : kSentinel);
            check(ok, "ordered compaction n=" + std::to_string(n) + " d=" + std::to_string(density));
        }
    }
    // Mask parser and CRLF.
    const std::string text = "R5MASK 1 5 3\r\n10 1 0\r\n20 0 1\r\n30 1 1\r\nBIN 0 pip 2 10 30\r\nBIN 0 main 2 20 30\r\n";
    auto m = parseMask(text);
    check(m.count == 3 && m.rows[1].view[1] == 1 && m.bins[1][0].size() == 2, "mask parse");
    check(visibleIds(m, 0) == std::vector<std::uint32_t>({10, 30}), "visibleIds");
    bool threw = false;
    try { parseMask("R5MASK 1 5 3\n10 1 0\n"); } catch (const std::exception&) { threw = true; }
    check(threw, "truncated mask rejected");
    // Image helpers.
    std::vector<std::uint32_t> a = {0, 1, 1, 2}, b = {0, 1, 3, 2};
    long long first = 0;
    check(diffPixels(a, b, first) == 1 && first == 2, "diffPixels");
    check(imageStats(a).lit == 3 && imageStats(a).ids.size() == 2, "imageStats");

    // Dataset: CPU double reference and compaction model against the frozen oracle.
    std::string root = argc > 1 ? argv[1] : (std::getenv("VISVK_DATASET") ? std::getenv("VISVK_DATASET") : "");
    if (root.empty()) {
        std::puts("dataset checks skipped (no path)");
    } else {
        const std::pair<const char*, std::string> cases[] = {
            {"synthetic", "controls.bin"}, {"swapped", "swapped.bin"},
            {"L064", "captures/L064/visibility/geometry.bin"}, {"L0192", "captures/L0192/visibility/geometry.bin"},
            {"L0319", "captures/L0319/visibility/geometry.bin"}};
        for (auto& [name, rel] : cases) {
            try {
                auto oracle = parseMask(slurp(root + "/oracle/" + name + ".mask"));
                auto geometry = visibility::read(root + "/" + rel);
                auto cpu = cpuMask(geometry);
                check(oracle.count == geometry.leaves.size(), std::string(name) + " leaf count");
                std::size_t diff = 0;
                for (std::size_t i = 0; i < oracle.rows.size(); ++i)
                    diff += oracle.rows[i].id != cpu.rows[i].id || oracle.rows[i].view[0] != cpu.rows[i].view[0] || oracle.rows[i].view[1] != cpu.rows[i].view[1];
                check(diff == 0, std::string(name) + " cpuMask equals oracle rows (" + std::to_string(diff) + " differ)");
                check(oracle.bins[0] == cpu.bins[0] && oracle.bins[1] == cpu.bins[1], std::string(name) + " bins");
                for (int v = 0; v < 2; ++v) {
                    std::vector<std::uint32_t> flags;
                    for (auto& r : oracle.rows) flags.push_back(r.view[v]);
                    std::uint32_t total = 0;
                    auto slots = emulateCompact(flags, total);
                    std::vector<std::uint32_t> ids;
                    for (std::uint32_t k = 0; k < total; ++k) ids.push_back(oracle.rows[slots[k]].id);
                    check(ids == visibleIds(oracle, v), std::string(name) + " compaction view " + std::to_string(v));
                }
                std::printf("%s: %u leaves, PiP %zu, main %zu\n", name, oracle.count, visibleIds(oracle, 0).size(), visibleIds(oracle, 1).size());
            } catch (const std::exception& e) {
                check(false, std::string(name) + ": " + e.what());
            }
        }
    }
    std::printf(failures ? "%d failure(s)\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}

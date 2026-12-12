#include "validation.h"
#include <charconv>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using renderer_validation::DrawState;
struct Context { unsigned frame, view, pass; };
bool operator==(Context a, Context b) { return a.frame == b.frame && a.view == b.view && a.pass == b.pass; }
unsigned number(const std::string& s) {
    unsigned n = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), n);
    if (s.empty() || r.ec != std::errc{} || r.ptr != s.data() + s.size()) throw std::runtime_error("invalid unsigned integer: " + s);
    return n;
}
std::vector<std::string> tokens(const std::string& line) {
    std::istringstream in(line); std::vector<std::string> result; std::string s;
    while (in >> s) result.push_back(s);
    return result;
}
void run(std::istream& in) {
    std::string line; unsigned line_no = 0; bool header = false;
    std::uint64_t ordinal = 0, total_d = 0, total_b = 0, total_m = 0, fallback = 0;
    std::map<std::string, std::uint64_t> reasons;
    std::vector<DrawState> draws; Context context{}; bool active = false; unsigned segment = 0;
    // Never let the grouping library join runs across a context or fallback boundary.
    auto flush = [&] {
        if (draws.empty()) return;
        auto c = renderer_validation::grouping(draws);
        std::cout << "segment " << ++segment << " frame=" << context.frame << " view=" << context.view << " pass=" << context.pass
                  << " D=" << c.draws << " B=" << c.batches << " M=" << c.material_runs << '\n';
        total_d += c.draws; total_b += c.batches; total_m += c.material_runs; draws.clear();
    };
    while (std::getline(in, line)) {
        ++line_no; auto t = tokens(line); if (t.empty()) continue;
        try {
            if (!header) {
                if (t.size() != 2 || t[0] != "draw-export" || t[1] != "1") throw std::runtime_error("expected draw-export 1 header");
                header = true; continue;
            }
            const bool draw = t[0] == "draw", barrier = t[0] == "fallback";
            if ((!draw && !barrier) || (draw && t.size() != 11) || (barrier && t.size() != 6)) throw std::runtime_error("invalid record or field count");
            const auto o = number(t[1]);
            if (o != ordinal) throw std::runtime_error("ordinal must be consecutive from 0; expected " + std::to_string(ordinal));
            ++ordinal;
            Context next{number(t[2]), number(t[3]), number(t[4])};
            if (active && !(next == context)) flush();
            context = next; active = true;
            if (barrier) {
                for (char ch : t[5]) if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) throw std::runtime_error("invalid fallback reason");
                flush(); ++fallback; ++reasons[t[5]];
            } else {
                auto indexable = number(t[10]);
                if (indexable > 1 || (t[10] != "0" && t[10] != "1")) throw std::runtime_error("material_indexable must be 0 or 1");
                draws.push_back({number(t[5]), number(t[6]), number(t[7]), number(t[8]), number(t[9]), indexable == 1});
                if (draws.size() > std::numeric_limits<unsigned>::max()) throw std::runtime_error("segment too large");
            }
        } catch (const std::exception& e) { throw std::runtime_error("line " + std::to_string(line_no) + ": " + e.what()); }
    }
    if (in.bad()) throw std::runtime_error("input read failure");
    if (!header) throw std::runtime_error("missing header");
    flush();
    std::cout << "total eligible D=" << total_d << " B=" << total_b << " M=" << total_m << " fallback=" << fallback << " records=" << total_d + fallback << '\n';
    for (const auto& entry : reasons) std::cout << "fallback reason=" << entry.first << " count=" << entry.second << '\n';
}
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: renderer_grouping <export.txt>\n"; return 2; }
    // Binary mode prevents Windows text-mode Ctrl+Z from hiding a malformed suffix.
    std::ifstream in(argv[1], std::ios::binary); if (!in) { std::cerr << "cannot open input\n"; return 2; }
    try { run(in); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

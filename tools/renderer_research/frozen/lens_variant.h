#pragma once
#include "format.h"
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace frozen {
// Trusted local SM5 captures only. Refuse even a benign change to the
// reflection or linkage chunks. This is a substitution test, not a way
// to manufacture new game archives or to infer cross-launch parity.
inline Bytes lens_chunk(const Bytes& b, const char (&name)[5]) {
    const auto word = [&](size_t at) {
        if (at > b.size() || b.size() - at < 4) throw std::runtime_error("short DXBC");
        uint32_t v;
        std::memcpy(&v, b.data() + at, 4);
        return v;
    };
    if (b.size() < 32 || std::memcmp(b.data(), "DXBC", 4) || word(24) != b.size() ||
        word(28) > (b.size() - 32) / 4) throw std::runtime_error("invalid DXBC directory");
    Bytes result;
    for (size_t i = 0; i < word(28); ++i) {
        size_t at = word(32 + 4*i);
        if (at < 32 + 4ull*word(28) || at > b.size() - 8 || word(at+4) > b.size()-at-8)
            throw std::runtime_error("invalid DXBC chunk");
        if (std::memcmp(b.data()+at, name, 4)) continue;
        if (!result.empty() || !word(at+4)) throw std::runtime_error("duplicate or empty DXBC chunk");
        result.assign(b.begin()+at+8, b.begin()+at+8+word(at+4));
    }
    if (result.empty()) throw std::runtime_error("missing lens DXBC interface");
    return result;
}
inline void substitute_lens(Draw& base, Draw candidate) {
    if (base.ordinal != UINT32_MAX-1 || base.view != 1 || candidate.ordinal != base.ordinal ||
        candidate.view != base.view || base.gs.code.empty() || candidate.gs.code != base.gs.code ||
        base.vs.code != candidate.vs.code || base.ps.code == candidate.ps.code)
        throw std::runtime_error("expected a different lens PS with identical VS and GS");
    const auto& a = base.ps.code;
    const auto& b = candidate.ps.code;
    if (lens_chunk(a,"RDEF") != lens_chunk(b,"RDEF") || lens_chunk(a,"ISGN") != lens_chunk(b,"ISGN") ||
        lens_chunk(a,"OSGN") != lens_chunk(b,"OSGN"))
        throw std::runtime_error("lens PS interface mismatch");
    std::cout << "diagnostic lens PS substitution, base frame=" << base.frame
              << " donor frame=" << candidate.frame << " bytes=" << a.size() << "->" << b.size() << '\n';
    base.ps.code = std::move(candidate.ps.code);
}
}

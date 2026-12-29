#pragma once
// Walks the input elements of a vertex shader signature blob, as
// D3DGetInputSignatureBlob returns it: a DXBC container with one ISGN (or
// ISG1) chunk. Standard library only.
// Author: Claude Sonnet 5.6 (Claude Code).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace level_vs_signature {

// Calls fn(semanticName, semanticIndex) for each element the vertex buffers
// must supply (system values excluded). False when the blob does not parse;
// fn may already have run for earlier elements then.
template <class Fn>
bool forEachInput(const void* blob, size_t size, Fn&& fn) {
    const uint8_t* bytes = static_cast<const uint8_t*>(blob);
    const auto word = [bytes](size_t at) {
        uint32_t v;
        std::memcpy(&v, bytes + at, 4);
        return v;
    };
    if (bytes == nullptr || size < 32 || std::memcmp(bytes, "DXBC", 4) != 0)
        return false;
    const size_t chunks = word(28);
    if (chunks > (size - 32) / 4)
        return false;
    for (size_t c = 0; c < chunks; ++c) {
        const size_t at = word(32 + 4 * c);
        if (at > size || size - at < 8)
            return false;
        const bool v1 = std::memcmp(bytes + at, "ISG1", 4) == 0;
        if (!v1 && std::memcmp(bytes + at, "ISGN", 4) != 0)
            continue;
        const size_t data = at + 8, length = word(at + 4);
        const size_t stride = v1 ? 32 : 24, lead = v1 ? 4 : 0;
        if (length > size - data || length < 8 || word(data) > (length - 8) / stride)
            return false;
        for (size_t i = 0; i < word(data); ++i) {
            const size_t element = data + 8 + i * stride + lead;
            const size_t name = word(element);
            if (name >= length || std::memchr(bytes + data + name, 0, length - name) == nullptr)
                return false;
            if (word(element + 8) == 0)
                fn(reinterpret_cast<const char*>(bytes + data + name), word(element + 4));
        }
        return true;
    }
    return false;
}

} // namespace level_vs_signature

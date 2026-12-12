#pragma once
#include <cstddef>
#include <cstdint>
#include <d3d11.h>

namespace renderer_copies {
enum class View : std::uint8_t { main, pip };
enum class Site : std::uint8_t { scope, scope_depth, zbuffer };
enum class Decision : std::uint8_t { issued, skipped };
enum class Reason : std::uint8_t { issued, pip_dead_copy };
struct Key { std::uint64_t frame; View view; std::uint64_t invocation; };
struct Record {
    Key key;
    Site site;
    Decision decision;
    Reason reason;
    // Required for issued records; ignored for skipped records.
    const D3D11_TEXTURE2D_DESC* source;
    const D3D11_TEXTURE2D_DESC* destination;
};
enum class Error { none, missing, unknown, duplicate, order, invalid_decision,
                   invalid_descriptor, unsupported_descriptor, count_mismatch, overflow };
struct Result { Error error; std::uint64_t issued, read_bytes, write_bytes; };
// Computes a + b without modifying out on overflow.
bool checked_add(std::uint64_t a, std::uint64_t b, std::uint64_t& out) noexcept;
// Records for an invocation must be contiguous and in historical site order.
// submitted is an independent count of actual CopyResource submissions.
Result account(const Record* records, std::size_t count, std::uint64_t submitted) noexcept;
}

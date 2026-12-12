#include "copies.h"
#include <limits>

namespace renderer_copies {
namespace {
bool same_key(const Key& a, const Key& b) noexcept {
    return a.frame == b.frame && a.view == b.view && a.invocation == b.invocation;
}
bool valid_view(View v) noexcept { return v == View::main || v == View::pip; }
bool valid_site(Site s) noexcept { return s == Site::scope || s == Site::scope_depth || s == Site::zbuffer; }
Error descriptor(const D3D11_TEXTURE2D_DESC* d) noexcept {
    if (!d || !d->Width || !d->Height || !d->MipLevels || !d->ArraySize || !d->SampleDesc.Count ||
        d->Width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || d->Height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return Error::invalid_descriptor;
    if (d->Format != DXGI_FORMAT_R24G8_TYPELESS || d->MipLevels != 1 || d->ArraySize != 1 ||
        d->SampleDesc.Count != 1 || d->SampleDesc.Quality != 0)
        return Error::unsupported_descriptor;
    return Error::none;
}
Result fail(Error e) noexcept { return {e, 0, 0, 0}; }
}
bool checked_add(std::uint64_t a, std::uint64_t b, std::uint64_t& out) noexcept {
    if (b > (std::numeric_limits<std::uint64_t>::max)() - a) return false;
    out = a + b;
    return true;
}
Result account(const Record* records, std::size_t count, std::uint64_t submitted) noexcept {
    if (!records || !count) return fail(Error::missing);
    Result result{Error::none, 0, 0, 0};
    std::size_t i = 0;
    while (i < count) {
        const Key key = records[i].key;
        if (!valid_view(key.view)) return fail(Error::unknown);
        for (std::size_t prior = 0; prior < i; ++prior)
            if (same_key(records[prior].key, key)) return fail(Error::duplicate);
        const Site main_sites[] = {Site::scope, Site::scope_depth, Site::zbuffer};
        const std::size_t required = key.view == View::main ? 3 : 1;
        for (std::size_t pos = 0; pos < required; ++pos) {
            if (i == count || !same_key(records[i].key, key)) return fail(Error::missing);
            const Record& r = records[i++];
            if (!valid_site(r.site)) return fail(Error::unknown);
            const Site expected = key.view == View::main ? main_sites[pos] : Site::zbuffer;
            if (r.site != expected) {
                for (std::size_t previous = 0; previous < pos; ++previous)
                    if (r.site == main_sites[previous]) return fail(Error::duplicate);
                return fail(Error::order);
            }
            if (r.decision != Decision::issued && r.decision != Decision::skipped) return fail(Error::unknown);
            if (r.reason != Reason::issued && r.reason != Reason::pip_dead_copy) return fail(Error::unknown);
            if (r.decision == Decision::skipped) {
                if (key.view != View::pip || r.reason != Reason::pip_dead_copy) return fail(Error::invalid_decision);
                continue;
            }
            if (r.reason != Reason::issued) return fail(Error::invalid_decision);
            Error e = descriptor(r.source);
            if (e != Error::none) return fail(e);
            e = descriptor(r.destination);
            if (e != Error::none) return fail(e);
            if (r.source->Width != r.destination->Width || r.source->Height != r.destination->Height)
                return fail(Error::invalid_descriptor);
            const std::uint64_t bytes = std::uint64_t(r.source->Width) * r.source->Height * 4;
            if (!checked_add(result.issued, 1, result.issued) ||
                !checked_add(result.read_bytes, bytes, result.read_bytes) ||
                !checked_add(result.write_bytes, bytes, result.write_bytes)) return fail(Error::overflow);
        }
        if (i < count && same_key(records[i].key, key)) return fail(Error::duplicate);
    }
    if (result.issued != submitted) return fail(Error::count_mismatch);
    return result;
}
}

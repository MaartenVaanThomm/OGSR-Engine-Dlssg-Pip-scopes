#include "copies.h"
#include <cstdio>
#include <limits>
using namespace renderer_copies;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
int main() {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = 1920; d.Height = 1080; d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R24G8_TYPELESS; d.SampleDesc.Count = 1;
    Key main{1, View::main, 0}, pip{1, View::pip, 0};
    Record r[] = {{main, Site::scope, Decision::issued, Reason::issued, &d, &d},
                  {main, Site::scope_depth, Decision::issued, Reason::issued, &d, &d},
                  {main, Site::zbuffer, Decision::issued, Reason::issued, &d, &d},
                  {pip, Site::zbuffer, Decision::skipped, Reason::pip_dead_copy, nullptr, nullptr}};
    auto a = account(r, 4, 3);
    CHECK(a.error == Error::none && a.issued == 3 && a.read_bytes == 24883200 && a.write_bytes == 24883200);
    r[3].decision = Decision::issued; r[3].reason = Reason::issued; r[3].source = r[3].destination = &d;
    a = account(r, 4, 4);
    CHECK(a.error == Error::none && a.read_bytes == 33177600 && a.write_bytes == 33177600);
    CHECK(account(r, 4, 3).error == Error::count_mismatch);
    CHECK(account(nullptr, 0, 0).error == Error::missing);
    CHECK(account(r, 2, 2).error == Error::missing);
    r[1].site = Site::scope; CHECK(account(r, 4, 4).error == Error::duplicate);
    r[1].site = Site::zbuffer; CHECK(account(r, 4, 4).error == Error::order);
    r[1].site = Site::scope_depth;
    r[0].reason = Reason::pip_dead_copy; CHECK(account(r, 4, 4).error == Error::invalid_decision); r[0].reason = Reason::issued;
    r[0].site = static_cast<Site>(99); CHECK(account(r, 4, 4).error == Error::unknown); r[0].site = Site::scope;
    r[0].source = nullptr; CHECK(account(r, 4, 4).error == Error::invalid_descriptor); r[0].source = &d;
    auto other = d; other.Width++; r[0].destination = &other; CHECK(account(r, 4, 4).error == Error::invalid_descriptor);
    other = d; other.SampleDesc.Count = 4; CHECK(account(r, 4, 4).error == Error::unsupported_descriptor);
    other = d; other.MipLevels = 2; CHECK(account(r, 4, 4).error == Error::unsupported_descriptor);
    other = d; other.ArraySize = 2; CHECK(account(r, 4, 4).error == Error::unsupported_descriptor);
    other = d; other.Format = DXGI_FORMAT_R32_FLOAT; CHECK(account(r, 4, 4).error == Error::unsupported_descriptor);
    other = d; other.Width = 0; CHECK(account(r, 4, 4).error == Error::invalid_descriptor); r[0].destination = &d;
    Record repeated[] = {r[3], r[3]}; CHECK(account(repeated, 2, 2).error == Error::duplicate);
    std::uint64_t out = 17;
    CHECK(!checked_add((std::numeric_limits<std::uint64_t>::max)(), 1, out) && out == 17);
    CHECK(checked_add((std::numeric_limits<std::uint64_t>::max)() - 1, 1, out) && out == (std::numeric_limits<std::uint64_t>::max)());
    d.Width = 3840; d.Height = 2160;
    a = account(r, 4, 4); CHECK(a.error == Error::none && a.read_bytes == 132710400 && a.write_bytes == 132710400);
    return failures ? 1 : 0;
}

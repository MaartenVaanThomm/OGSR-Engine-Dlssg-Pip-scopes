#include "format.h"
#include "lens_variant.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace
{
void check(bool value) { if (!value) throw std::runtime_error("format test failed"); }
void lens_test()
{
    // A minimal directory, not executable shader bytecode.
    frozen::Draw base{};
    base.view = 1; base.ordinal = UINT32_MAX-1; base.gs.code = {1}; base.vs.code = {2};
    base.ps.code.resize(84);
    auto* p = base.ps.code.data();
    std::memcpy(p, "DXBC", 4); p[24] = 84; p[28] = 4;
    for (unsigned i = 0; i < 4; ++i) {
        const auto offset = 48 + i*9;
        p[32+4*i] = static_cast<unsigned char>(offset);
        std::memcpy(p+offset, "RDEFISGNOSGNSHEX"+i*4, 4);
        p[offset+4] = 1;
    }
    auto donor = base; donor.frame = 2; donor.ps.code.back() = 9;
    auto reject = [&](frozen::Draw bad) {
        bool failed = false;
        try { frozen::substitute_lens(base, bad); } catch (const std::runtime_error&) { failed=true; }
        check(failed && base.ps.code.back() == 0);
    };
    reject(base);
    for (unsigned index : {0, 24, 28, 32, 52, 56, 65, 74}) {
        auto bad = donor; bad.ps.code[index] = 255; reject(bad);
    }
    auto duplicate = donor; duplicate.ps.code[44] = 48; reject(duplicate);
    auto wrong = donor; wrong.gs.code = {3}; reject(wrong);
    frozen::substitute_lens(base, donor);
    check(base.frame == 0 && base.ps.code == donor.ps.code);
}
const wchar_t* path = L"frozen_format_test.tmp";
std::vector<unsigned char> load()
{
    FILE* f = nullptr; check(_wfopen_s(&f, path, L"rb") == 0 && f);
    check(std::fseek(f, 0, SEEK_END) == 0); long n = std::ftell(f); check(n >= 0);
    std::rewind(f); std::vector<unsigned char> data(static_cast<size_t>(n));
    check(std::fread(data.data(), 1, data.size(), f) == data.size()); check(std::fclose(f) == 0); return data;
}
void save(const std::vector<unsigned char>& data)
{
    FILE* f = nullptr; check(_wfopen_s(&f, path, L"wb") == 0 && f);
    check(std::fwrite(data.data(), 1, data.size(), f) == data.size()); check(std::fclose(f) == 0);
}
void rejected(const std::vector<unsigned char>& data)
{
    save(data); bool failed = false;
    try { (void)frozen::read(path); } catch (const std::runtime_error&) { failed = true; }
    check(failed);
}
void rehash(std::vector<unsigned char>& data)
{
    unsigned hash = 2166136261u;
    for (size_t i = 24; i < data.size(); ++i) { hash ^= data[i]; hash *= 16777619u; }
    std::memcpy(data.data() + 20, &hash, sizeof(hash));
}
}
int main()
{
    try
    {
        lens_test();
        frozen::Draw input{}; input.frame = 17; input.view = 1; input.ordinal = 3;
        input.count = 42; input.base = -4; input.vb = {1,2,3}; input.ib = {4,5};
        frozen::Element e{}; std::memcpy(e.name, "POSITION", 9); e.slot = 2; input.elements.push_back(e);
        input.vs.code = {6,7}; input.vs.constants.push_back({2, {8,9}});
        frozen::Resource resource{}; resource.slot = 4; resource.texture.desc.Width = 2;
        resource.texture.data = {{10,11}, {12}}; input.ps.resources.push_back(resource);
        frozen::Sampler sampler{}; sampler.slot = 3; input.ps.samplers.push_back(sampler);
        frozen::Target target{}; target.before.data = {{13}}; target.after.data = {{14}}; input.targets.push_back(target);
        input.depthAfter.data = {{15}}; input.factor[2] = 0.5f;
        frozen::write(path, input); auto original = load(); auto output = frozen::read(path);
        check(output.frame == 17 && output.view == 1 && output.ordinal == 3 && output.count == 42 && output.base == -4);
        check(output.vb == input.vb && output.ib == input.ib && output.elements.size() == 1 && output.elements[0].slot == 2);
        check(output.vs.code == input.vs.code && output.vs.constants[0].data == input.vs.constants[0].data);
        check(output.ps.resources[0].texture.data == resource.texture.data && output.ps.samplers[0].slot == 3);
        check(output.targets[0].after.data == target.after.data && output.depthAfter.data == input.depthAfter.data && output.factor[2] == 0.5f);
        auto bad = original; bad.pop_back(); rejected(bad);
        bad = original; bad.push_back(0); rejected(bad);
        bad = original; bad[8]++; rejected(bad);
        bad = original; bad.back() ^= 1; rejected(bad);
        bad = original; std::memset(bad.data() + 12, 0xff, 8); rejected(bad);
        // First blob length follows eleven 32-bit draw fields.
        bad = original; std::memset(bad.data() + 24 + 44, 0xff, 8); rehash(bad); rejected(bad);
        std::remove("frozen_format_test.tmp"); return 0;
    }
    catch (...) { std::remove("frozen_format_test.tmp"); return 1; }
}

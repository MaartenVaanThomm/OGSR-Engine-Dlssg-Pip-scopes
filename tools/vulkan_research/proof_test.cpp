#include "../renderer_research/frozen/format.h"
#include "proof_impl.h"
#include <iostream>

int main()
{
    if (_putenv_s("OGSR_VK_PROOF", "1") != 0 || !vkproof::active()) return 1;
    const frozen::Bytes code{1, 2, 3};
    int a{}, b{}, shared{}, other{};
    for (auto wrapper : {&a, &b})
    {
        const auto label = wrapper == &a ? "first" : "second";
        vkproof::source(label);
        vkproof::begin(label, "main", "vs_5_0", 8, label, strlen(label));
        vkproof::compiled(wrapper, &shared, code.data(), code.size(), false);
    }
    const auto rejected = [&](const void* hardware, const frozen::Bytes& data) {
        try { vkproof::stage('v', hardware, data); }
        catch (const std::runtime_error&) { return true; }
        return false;
    };
    vkproof::select('v', &a, &shared);
    if (vkproof::stage('v', &shared, code).find("stage\tfirst\t") != 0) return 2;
    vkproof::select('v', &b, &shared);
    if (vkproof::stage('v', &shared, code).find("stage\tsecond\t") != 0) return 3;
    if (!rejected(&other, code) || !rejected(&shared, {1, 2})) return 4;
    vkproof::forget(&b);
    if (!rejected(&shared, code)) return 5;
    vkproof::select('v', &a, &shared);
    vkproof::invalidate();
    if (!rejected(&shared, code)) return 6;
    std::cout << "PASS: shared hardware alias, hardware and byte mismatch, deletion, invalidation\n";
}

// Lead 491 D: the source scan of tools/r5_shaders must not miss a compile call by its spelling.
// Author: Claude Opus 5.6 (claude-opus-5-6).
#include "mini_test.h"

#include "../tools/r5_shaders/call_scan.h"

namespace
{
std::vector<unsigned> find(std::string_view text, std::string_view name = "D3DCompile")
{
    return call_scan::uses(call_scan::codeOnly(text), name);
}
using Lines = std::vector<unsigned>;
} // namespace

TEST(CallScan, EverySpellingOfACallIsFound)
{
    CHECK(find("hr = D3DCompile(a, b);") == Lines{1});
    CHECK(find("hr = D3DCompile (a, b);") == Lines{1});
    CHECK(find("\nhr = ::D3DCompile\n    (a, b);") == Lines{2});
    CHECK(find("hr = D3DCompile /* why */ (a);") == Lines{1});
    CHECK(find("hr = D3DCompile // why\r\n(a);\nD3DCompile\t(b);") == (Lines{1, 3}));
    CHECK(find("auto* compile = &D3DCompile;") == Lines{1});
    CHECK(find("f(\"x // y\"); D3DCompile(a);") == Lines{1});
    CHECK(find("char c = '\"'; D3DCompile(a); char d = '\"';") == Lines{1});
    CHECK(find("int n = 1'000; D3DCompile(a);") == Lines{1});
    CHECK(find("auto t = R\"(a \" b)\"; D3DCompile(a);") == Lines{1});
    CHECK(find("r5_shader::compile(a); r5_shader :: compile (b);\nr5_shader::\n  compile(c);", "r5_shader::compile") ==
        (Lines{1, 1, 2}));
}

TEST(CallScan, TextThatIsNoCallIsNotFound)
{
    CHECK(find("// D3DCompile(a)\n/* D3DCompile(\n a) */").empty());
    CHECK(find("// continued \\\nD3DCompile(a)").empty());
    CHECK(find("log(\"D3DCompile(a) \\\" D3DCompile(b)\");").empty());
    CHECK(find("auto t = R\"hlsl(D3DCompile(a) )\" )hlsl\";").empty());
    CHECK(find("MyD3DCompile(a); D3DCompile2(b); D3DCompile_(c);").empty());
    CHECK(find("other::compile(a); r5_shader::compiler(b);", "r5_shader::compile").empty());
}

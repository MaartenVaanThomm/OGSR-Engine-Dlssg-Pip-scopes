#include "mini_test.h"
#include "test_env.h"

#include <fstream>
#include <iterator>

#include "pip_cfg_check.h"

// ---- string helpers used by the engine (pip_lower / pip_trim) ----

TEST(PipCfgStrings, LowerIsAsciiOnlyAndNullSafe)
{
    CHECK_EQ(pipdlssg::ToLowerAscii<std::string>("WPN_AK74M"), std::string("wpn_ak74m"));
    CHECK_EQ(pipdlssg::ToLowerAscii<std::string>(nullptr), std::string());
    CHECK_EQ(pipdlssg::ToLowerAscii<std::string>("a\xC4\x84z"), std::string("a\xC4\x84z")); // bytes >= 0x80 untouched
}

TEST(PipCfgStrings, TrimStripsOuterWhitespaceOnly)
{
    using pipdlssg::TrimLtx;
    CHECK_EQ(TrimLtx(std::string("  abc \r\n")), std::string("abc"));
    CHECK_EQ(TrimLtx(std::string("\t x y\t")), std::string("x y"));
    CHECK_EQ(TrimLtx(std::string(" \t\r\n ")), std::string());
    CHECK_EQ(TrimLtx(std::string()), std::string());
}

// ---- validator behaviour ----

TEST(PipCfgValidator, AcceptsValidFile)
{
    const char* text =
        "; comment\n"
        "[wpn_svd]\n"
        "lens_scale = 1.35 ; trailing comment\n"
        "body = 0.5\n"
        "z_offset = -0.05\r\n"
        "\n"
        "[wpn_lr300_m1]\n"
        "z_offset = 0.2\n";
    CHECK(pipcfg::Validate(text).empty());
}

TEST(PipCfgValidator, AcceptsEmptyCommentOnlyFile)
{
    CHECK(pipcfg::Validate("").empty());
    CHECK(pipcfg::Validate("; just a comment\n; [not a section]\n").empty());
}

TEST(PipCfgValidator, ReportsValidatedCounts)
{
    const pipcfg::Result r = pipcfg::ValidateCounted(
        "; comment\n"
        "[wpn_svd]\n"
        "lens_scale = 1.35 ; trailing comment\n"
        "body = 0.5\n"
        "\n"
        "[wpn_lr300_m1]\n"
        "z_offset = 0.2\n");
    CHECK(r.errors.empty());
    CHECK_EQ(r.sections, size_t(2));
    CHECK_EQ(r.keys, size_t(3));
}

TEST(PipCfgValidator, AcceptsRangeBoundaries)
{
    CHECK(pipcfg::Validate("[a]\nlens_scale = 1\nbody = 0\nz_offset = -0.15\n[b]\nlens_scale = 2.5\nbody = 1\nz_offset = 0.2\n").empty());
}

TEST(PipCfgValidator, RejectsOutOfRange)
{
    CHECK_EQ(pipcfg::Validate("[a]\nlens_scale = 12\n").size(), size_t(1));
    CHECK_EQ(pipcfg::Validate("[a]\nlens_scale = 0.9\n").size(), size_t(1));
    CHECK_EQ(pipcfg::Validate("[a]\nbody = 1.1\n").size(), size_t(1));
    CHECK_EQ(pipcfg::Validate("[a]\nz_offset = -0.2\n").size(), size_t(1));
    CHECK_EQ(pipcfg::Validate("[a]\nz_offset = 0.25\n").size(), size_t(1));
}

TEST(PipCfgValidator, RejectsStructuralErrors)
{
    CHECK(!pipcfg::Validate("lens_scale = 1.2\n").empty()); // key outside section
    CHECK(!pipcfg::Validate("[a\nlens_scale = 1.2\n").empty()); // unterminated header
    CHECK(!pipcfg::Validate("[a]\nlens_scale 1.2\n").empty()); // missing '='
    CHECK(!pipcfg::Validate("[a]\nlens_scale = abc\n").empty()); // not a number
    CHECK(!pipcfg::Validate("[a]\nlens_scale =\n").empty()); // empty value
    CHECK(!pipcfg::Validate("[a]\nlens_skale = 1.2\n").empty()); // typo in key
}

TEST(PipCfgValidator, RejectsDuplicates)
{
    CHECK(!pipcfg::Validate("[a]\nbody = 1\nbody = 0\n").empty());
    CHECK(!pipcfg::Validate("[wpn_x]\nbody = 1\n[WPN_X]\nbody = 0\n").empty()); // case-insensitive section clash
}

// ---- shipped data ----

TEST(PipCfgShipped, PipScopesLtxIsValid)
{
    const std::string path = g_repoRoot + "/Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx";
    std::ifstream f(path, std::ios::binary);
    CHECK(f.good()); // wrong --root or the file moved
    if (!f.good())
        return;
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const pipcfg::Result r = pipcfg::ValidateCounted(text);
    for (const std::string& e : r.errors)
        mini::Fail(__FILE__, __LINE__, "pip_scopes.ltx " + e);
    // The shipped file is currently comment-only (no sections yet): that is accepted, every key
    // is optional. ReportsValidatedCounts above proves the validator checks real content.
}

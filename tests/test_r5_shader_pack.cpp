// Built-in shader file, leads 470 and 474: hash, key and lookup.
// Author: Claude Opus 5.6 (claude-opus-5-6).
#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/level_deferred_shader.h"
#include "../ogsr_engine/Include/level_post_shafts_shader.h"
#include "../ogsr_engine/Include/level_r4_aces_shader.h"
#include "../ogsr_engine/Include/level_surface_shader.h"
#include "../ogsr_engine/Include/level_temporal_shader.h"
#include "../ogsr_engine/Include/r5_diag_gate.h"
#include "../ogsr_engine/Include/r5_shader_pack.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace pack = r5_shader_pack;

namespace
{
std::string sha(std::string_view text)
{
    pack::Sha256 hash;
    hash.add(text.data(), text.size());
    return pack::hex(hash.finish());
}

const pack::Define kDefines[] = {{"A", "1"}, {"B", "0"}};
const pack::Request kRequest{"float4 PSMain() : SV_Target { return 1; }", "shader.h", kDefines, "PSMain", "ps_5_0", 0x8800, 0};

std::vector<std::uint8_t> sample()
{
    std::vector<pack::Entry> entries;
    entries.emplace_back(pack::key(kRequest), std::vector<std::uint8_t>{1, 2, 3});
    for (std::uint8_t i = 0; i < 20; ++i)
    {
        pack::Request other = kRequest;
        other.flags2 = i + 1u;
        entries.emplace_back(pack::key(other), std::vector<std::uint8_t>(i + 1u, i));
    }
    return pack::write(entries, "1.2.3.4");
}

std::string repoFile(const char* name)
{
    std::ifstream in(std::filesystem::path(g_repoRoot) / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string file(const char* name) { return repoFile((std::string("ogsr_engine/xr_3da/") + name).c_str()); }

// The switches of the packaged start command (release/flags.txt).
constexpr const wchar_t* kRelease = L"xrEngine.exe -ltx p.ltx -nodlssg -r5_native_only -r5_native -level_live -level_live_no_import "
    L"-level_grade_present -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin "
    L"-level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui -n7_interactive "
    L"-start server(all/single/alife/load) client(localhost)";

// The engine is built with /source-charset:utf-8, these tests are not: do the same conversion here.
std::string engineText(std::string_view utf8)
{
    std::wstring wide(utf8.size() + 1, L'\0');
    wide.resize(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
        wide.data(), static_cast<int>(wide.size()))));
    std::string out(utf8.size() + 1, '\0');
    out.resize(static_cast<std::size_t>(WideCharToMultiByte(CP_ACP, 0, wide.data(), static_cast<int>(wide.size()),
        out.data(), static_cast<int>(out.size()), nullptr, nullptr)));
    return out;
}

bool builtIn(std::string_view text, const char* name, const char* entry, const char* target)
{
    const std::string bytes = file("r5_shaders.bin");
    const pack::Pack view({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    return !view.find(pack::key({text, name, {}, entry, target, 0x8800, 0})).empty();
}
} // namespace

TEST(R5ShaderPack, Sha256MatchesThePublishedVectors)
{
    CHECK_EQ(sha(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_EQ(sha("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_EQ(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    CHECK_EQ(sha(std::string(1000000, 'a')), std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

TEST(R5ShaderPack, EveryPartOfTheInputChangesTheKey)
{
    const pack::Digest base = pack::key(kRequest);
    CHECK(pack::key(kRequest) == base);
    std::vector<pack::Digest> keys{base};
    const auto differs = [&](const pack::Request& request) {
        const pack::Digest made = pack::key(request);
        for (const pack::Digest& other : keys)
            CHECK(made != other);
        keys.push_back(made);
    };
    // One changed character anywhere in the source.
    const std::string source(kRequest.source);
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        std::string changed = source;
        changed[i] ^= 1;
        pack::Request request = kRequest;
        request.source = changed;
        CHECK(pack::key(request) != base);
    }
    pack::Request request = kRequest;
    request.name = "other.h";
    differs(request);
    request.name = nullptr;
    differs(request);
    request.name = "";
    differs(request);
    request = kRequest;
    request.entry = "PSMainLayers";
    differs(request);
    request = kRequest;
    request.target = "ps_5_1";
    differs(request);
    request = kRequest;
    request.flags1 = 0x48800;
    differs(request);
    request = kRequest;
    request.flags2 = 1;
    differs(request);
}

TEST(R5ShaderPack, DefinesKeepTheirBordersOrderAndAbsence)
{
    const pack::Define swapped[] = {{"B", "0"}, {"A", "1"}};
    const pack::Define shifted[] = {{"A1", ""}, {"B", "0"}};
    const pack::Define missing[] = {{"A", nullptr}, {"B", "0"}};
    const pack::Define empty[] = {{"A", ""}, {"B", "0"}};
    const pack::Define one[] = {{"A", "1"}};
    std::vector<pack::Digest> keys{pack::key(kRequest)};
    for (const std::span<const pack::Define> defines : {std::span<const pack::Define>(swapped),
             std::span<const pack::Define>(shifted), std::span<const pack::Define>(missing),
             std::span<const pack::Define>(empty), std::span<const pack::Define>(one), std::span<const pack::Define>()})
    {
        pack::Request request = kRequest;
        request.defines = defines;
        const pack::Digest made = pack::key(request);
        for (const pack::Digest& other : keys)
            CHECK(made != other);
        keys.push_back(made);
    }
}

TEST(R5ShaderPack, LookupReturnsOnlyTheExactRequest)
{
    const auto bytes = sample();
    const pack::Pack view(bytes);
    CHECK_EQ(view.count(), std::size_t{21});
    CHECK(view.compiler() == "1.2.3.4");
    const auto found = view.find(pack::key(kRequest));
    CHECK(std::vector<std::uint8_t>(found.begin(), found.end()) == (std::vector<std::uint8_t>{1, 2, 3}));
    for (std::uint8_t i = 0; i < 20; ++i)
    {
        pack::Request other = kRequest;
        other.flags2 = i + 1u;
        CHECK_EQ(view.find(pack::key(other)).size(), std::size_t{i} + 1);
    }
    std::string changed(kRequest.source);
    changed.back() = ' ';
    pack::Request request = kRequest;
    request.source = changed;
    CHECK(view.find(pack::key(request)).empty());
    CHECK(pack::Pack().find(pack::key(kRequest)).empty());
}

TEST(R5ShaderPack, TwoEntriesWithOneKeyAreRefused)
{
    const std::vector<pack::Entry> entries(2, {pack::key(kRequest), {1}});
    CHECK(pack::write(entries, "1").empty());
}

TEST(R5ShaderPack, DamagedFileHasNoEntries)
{
    const auto good = sample();
    for (std::size_t size = 0; size < good.size(); ++size)
        CHECK_EQ(pack::Pack(std::span(good).first(size)).count(), std::size_t{0});
    auto bad = good;
    bad[0] ^= 1;
    CHECK_EQ(pack::Pack(bad).count(), std::size_t{0});
    bad = good;
    bad[pack::kHeaderBytes - 8] = 255; // more rows than the file holds
    CHECK_EQ(pack::Pack(bad).count(), std::size_t{0});
    bad = good;
    bad[pack::kHeaderBytes + 35] = 255; // offset past the end
    CHECK_EQ(pack::Pack(bad).count(), std::size_t{0});
    bad = good;
    bad[pack::kHeaderBytes] ^= 0xff; // rows out of order
    CHECK_EQ(pack::Pack(bad).count(), std::size_t{0});
}

// The full comparison against the compiler is tools\r5_shaders\make.cmd check.
TEST(R5ShaderPack, ShippedFileAgreesWithItsList)
{
    const std::string bytes = file("r5_shaders.bin");
    const pack::Pack view({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    std::istringstream list(file("r5_shaders.txt"));
    std::string line;
    std::size_t rows = 0;
    while (std::getline(list, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        ++rows;
        std::istringstream text(line);
        std::vector<std::string> field{std::istream_iterator<std::string>(text), {}};
        CHECK_EQ(field.size(), std::size_t{8});
        if (field.size() != 8 || field[7].size() != 64)
            return;
        pack::Digest key{};
        for (std::size_t i = 0; i < key.size(); ++i)
            key[i] = static_cast<std::uint8_t>(std::stoi(field[7].substr(2 * i, 2), nullptr, 16));
        const auto code = view.find(key);
        CHECK_EQ(std::to_string(code.size()), field[6]);
        CHECK(code.size() > 4 && std::string(code.begin(), code.begin() + 4) == "DXBC");
    }
    CHECK(rows > 0);
    CHECK_EQ(view.count(), rows);
}

// The three kinds of fault the first game run found while the offline comparison passed.
TEST(R5ShaderPack, TheReleaseSwitchesPickBuiltInText)
{
    const auto release = r5_diag_gate::parse(kRelease);
    CHECK(!release.unlocked);
    for (const std::string_view name : r5_diag_gate::kAllowed)
        CHECK_EQ(r5_diag_gate::has(release, name), name != r5_diag_gate::kDiag && name != r5_diag_gate::kFrameLog);

    // LevelLive::ensureTemporal: a switch decides about the text.
    const bool display = r5_diag_gate::has(release, "-r5_native_only") && r5_diag_gate::has(release, "-level_grade_present") &&
        !r5_diag_gate::has(release, "-level_legacy_n7") && !r5_diag_gate::has(release, "-level_post_trace_test") &&
        !r5_diag_gate::has(release, "-ptt");
    CHECK(display);
    const std::string plain = engineText(level_temporal_shader::source);
    const std::string temporal = engineText("#define R5_TAA_DISPLAY\n" + std::string(level_r4_aces_shader::source)) + plain;
    CHECK(builtIn(temporal, "level_temporal_shader.h", "VSMain", "vs_5_0"));
    CHECK(builtIn(temporal, "level_temporal_shader.h", "PSMain", "ps_5_0"));
    CHECK(builtIn(temporal, "level_temporal_shader.h", "PSCopy", "ps_5_0"));
    CHECK(!builtIn(plain, "level_temporal_shader.h", "PSMain", "ps_5_0"));

    // LevelSurface::ensurePipelines before the deferred inputs exist.
    const std::string surface = engineText(level_surface::source);
    for (const char* entry : {"VSMain", "VSTree", "VSSky"})
        CHECK(builtIn(surface, "level_surface_shader.h", entry, "vs_5_0"));
    for (const char* entry : {"PSMain", "PSSky"})
        CHECK(builtIn(surface, "level_surface_shader.h", entry, "ps_5_0"));

    // Text with a character outside ASCII: the engine's bytes, not the source file's.
    const std::string_view shafts = level_post_shafts_shader::source;
    CHECK(engineText(shafts) != shafts);
    CHECK(builtIn(engineText(shafts), "level_post_shafts_shader.h", "PSMain", "ps_5_0"));
    CHECK(!builtIn(shafts, "level_post_shafts_shader.h", "PSMain", "ps_5_0"));

    // DeferredPass::compile, native-only.
    CHECK(builtIn(engineText("#define N7_SELF_LIT 1\n" + std::string(level_gbuffer::source) + "\n" + level_deferred::source),
        "r5_deferred", "PSAccum", "ps_5_0"));
}

TEST(R5ShaderPack, TheToolUsesTheEnginesSettings)
{
    const std::string make = repoFile("tools/r5_shaders/make.cmd");
    const std::string props = repoFile("ogsr_engine/Engine_properties.props");
    CHECK(props.find("/source-charset:utf-8") != std::string::npos);
    CHECK(make.find("/source-charset:utf-8") != std::string::npos);
    CHECK(props.find("execution-charset") == std::string::npos && make.find("execution-charset") == std::string::npos);
    const auto from = make.find("set \"START=");
    CHECK(from != std::string::npos);
    if (from == std::string::npos)
        return;
    std::string line = make.substr(from + 11, make.find('"', from + 11) - from - 11);
    const auto tool = r5_diag_gate::parse(r5_diag_gate::widen("tool " + line).c_str());
    const auto release = r5_diag_gate::parse(kRelease);
    for (const std::string_view name : r5_diag_gate::kAllowed)
        CHECK_EQ(r5_diag_gate::has(tool, name), r5_diag_gate::has(release, name));
    CHECK(tool.ignored.empty());
}

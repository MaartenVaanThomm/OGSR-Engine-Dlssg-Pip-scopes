// M4 C1 gate. Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
#include "mini_test.h"

#include "../ogsr_engine/Include/r5_diag_gate.h"

#include <filesystem>
#include <fstream>
#include <regex>
#include <string>

using namespace r5_diag_gate;

namespace
{
Parsed line(const wchar_t* text) { return parse((std::wstring(L"x.exe ") + text).c_str()); }
} // namespace

TEST(R5DiagGate, ReleaseSwitchesAreSeenAndDiagnosticsAreNot)
{
    const Parsed p = line(L"-r5_native_only -r5_native -level_live -nodlssg -r5_fault=draw -level_live_dir \"a b\" -ptt");
    CHECK(has(p, "-r5_native_only"));
    CHECK(has(p, "-level_live"));
    CHECK(has(p, "-nodlssg"));
    CHECK(!has(p, "-ptt"));
    CHECK(!has(p, "-level_live_dir"));
    CHECK(after(p, "-r5_fault=").empty());
    CHECK(p.ignored.size() == 3u);
}

// The reviewer's inputs: what each consumer asks, has("-switch"), stays false.
TEST(R5DiagGate, APlayersFileNameIsNeverASwitch)
{
    for (const wchar_t* text : {L"-ltx user-level_ssr_fail_alloc.ltx", L"-ltx user-level_ssr_omit.ltx",
             L"-ltx x-s0omit.ltx", L"-s0omitX", L"-ltx -r5_profile.ltx", L"-ltx -level_ssr_omit",
             L"-ltx \"a \\\" -level_ssr_omit\""})
    {
        const Parsed p = line(text);
        CHECK(!has(p, "-level_ssr_fail_alloc"));
        CHECK(!has(p, "-level_ssr_omit"));
        CHECK(!has(p, "-s0omit"));
        CHECK(!has(p, "-r5_profile.ltx"));
        CHECK(!p.unlocked);
    }
    CHECK(value(line(L"-ltx -r5_profile.ltx"), "-ltx") == "-r5_profile.ltx");
    CHECK(value(line(L"-ltx user-level_ssr_omit.ltx"), "-ltx") == "user-level_ssr_omit.ltx");
    CHECK(line(L"-ltx -r5_profile.ltx").ignored.empty());
}

TEST(R5DiagGate, AFileNameCannotUnlockTheGate)
{
    const Parsed p = line(L"-ltx -r5_diag -r5_crow");
    CHECK(!p.unlocked);
    CHECK(!has(p, "-r5_diag"));
    CHECK(!has(p, "-r5_crow"));
    CHECK(value(p, "-ltx") == "-r5_diag");
    CHECK(line(L"-r5_diag -r5_crow").unlocked);
    CHECK(has(line(L"-r5_diag -r5_crow"), "-r5_crow"));
    CHECK(!line(L"-r5_diagx -r5_crow").unlocked);
}

TEST(R5DiagGate, EscapedQuotesFollowWindows)
{
    // \" is a literal quote, so the switch after it stays outside the value.
    const Parsed p = line(L"-ltx a\\\"b -r5_crow");
    CHECK(value(p, "-ltx") == "a\"b");
    CHECK(p.ignored.size() == 1u);
}

TEST(R5DiagGate, AMissingValueIsEmpty)
{
    CHECK(value(line(L"-ltx"), "-ltx").empty());
    CHECK(value(line(L"-nodlssg -fsltx"), "-fsltx").empty());
    CHECK(value(line(L"-r5_diag -m2c_level"), "-m2c_level").empty());
    CHECK(value(line(L"-r5_diag -m2c_level l01"), "-m2c_level") == "l01");
}

TEST(R5DiagGate, ArgumentLoopsGetTheSameView)
{
    const Parsed p = line(L"-ltx -r5_profile.ltx -window_pos -1920 0 -r5_crow -level_ui");
    int count = 0;
    wchar_t** const list = argv(p, &count);
    CHECK(count == 7);
    CHECK(std::wstring(list[2]) == L" -r5_profile.ltx");
    CHECK(std::wstring(list[4]) == L"-1920");
    CHECK(std::wstring(list[6]) == L"-level_ui");
    LocalFree(list);
}

TEST(R5DiagGate, SwitchesWithoutAFamilyPrefixAndAnyCaseAreGated)
{
    for (const char* name : {"-pbd", "-ptt", "-lwm", "-s0omit", "-s11omit", "-vhomit", "-r4_capture",
             "-m2b_digest", "-m2c_neg_vb", "-m3_omit_dynwm", "-R5_Timeline"})
        CHECK(diagnosticSwitch(name));
    for (const char* name : {"-ltx", "-nodlssg", "-nosound", "-r4", "-r5", "-somit", "-immersion_replay",
             "-bg_window", "-start"})
        CHECK(!diagnosticSwitch(name));
    CHECK(has(line(L"-R5_NATIVE"), "-R5_NATIVE"));
}

TEST(R5DiagGate, VariablesAndRows)
{
    static const wchar_t block[] = L"=C:=C:\\x\0PATH=a\0R5_DIAG_BG=1\0ogsr_n8_bgra=1\0R5_WINDOW_POS=1,1\0";
    bool window = false;
    const auto names = diagnosticVariables(block, &window);
    CHECK(window);
    CHECK(names.size() == 2u);
    CHECK(row("-r5_crow") == "R5DIAG ignored=-r5_crow needs=-r5_diag");
    CHECK(!diagnosticVariable("PATH"));
}

// Lead 440 and the M4 review: startup gives these texts to the console; nothing in them is a switch.
TEST(R5DiagGate, ASaveNameIsNeverASwitch)
{
    const wchar_t* text = L"-r5_native -level_live -load test -r5_diag -level_ssr_fail_alloc";
    const Parsed p = line(text);
    CHECK(!p.unlocked);
    CHECK(!has(p, "-r5_diag"));
    CHECK(!has(p, "-level_ssr_fail_alloc"));
    CHECK(has(p, "-r5_native"));
    CHECK(has(p, "-level_live"));
    CHECK(p.ignored.empty());
    // The console still gets the original save name.
    const std::string params = "x.exe -r5_native -load test -r5_diag -level_ssr_fail_alloc";
    CHECK(std::string(startupCommand(params.c_str(), kLoad) + 1) == "load test -r5_diag -level_ssr_fail_alloc");
    // An unlock alone in the name leaves inherited diagnostic variables hidden.
    CHECK(!line(L"-load -r5_diag").unlocked);
    // A release switch inside a name is not seen either.
    CHECK(!has(line(L"-load my save -r5_native_only"), "-r5_native_only"));
    CHECK(!has(line(L"-load \"q -r5_diag\" -level_fx"), "-level_fx"));
}

TEST(R5DiagGate, TheStartPayloadIsNeverASwitch)
{
    const Parsed p = line(L"-level_fx -start server(test -r5_diag -level_ssr_omit slot/single/alife/load) client(localhost) -level_sun");
    CHECK(!p.unlocked);
    CHECK(!has(p, "-level_ssr_omit"));
    CHECK(has(p, "-level_fx"));
    CHECK(has(p, "-level_sun"));
    CHECK(!line(L"-start server(a) client(x -r5_diag y)").unlocked);
    CHECK(!line(L"-start server(x -load -r5_diag)").unlocked);
    const std::string params = "x.exe -start server(test -r5_diag/single/alife/load) client(localhost)";
    CHECK(std::string(startupCommand(params.c_str(), kStart) + 1) == "start server(test -r5_diag/single/alife/load) client(localhost)");
}

TEST(R5DiagGate, AValueOptionsValueIsNeverASwitch)
{
    for (const wchar_t* option : {L"-ltx", L"-fsltx", L"-renderer", L"-demomode", L"-smem_disable_limit", L"-window_pos",
             L"-load", L"-start", L"-immersion_replay", L"-level_live_dir", L"-level_live_frames", L"-level_ui_dir",
             L"-level_ui_frames", L"-level_draw_dir", L"-level_draw_fault", L"-r4_attach_dump_dir",
             L"-r4_attach_dump_frames", L"-r4_attach_dump_max_mb", L"-r5_somit", L"-r5_vis_ids", L"-r5_ui_drop",
             L"-r5_debug_inject", L"-r5_audit_inject", L"-m2c_dump_id", L"-m2c_level"})
        for (const wchar_t* given : {L" -r5_diag", L" \"-r5_diag\"", L" \"a -r5_diag\""})
        {
            const std::wstring text = std::wstring(option) + given;
            CHECK(!line(text.c_str()).unlocked);
            CHECK(!has(line(text.c_str()), "-r5_diag"));
        }
    // A refused diagnostic keeps no value.
    CHECK(value(line(L"-m2c_level l01_escape"), "-m2c_level").empty());
}

TEST(R5DiagGate, RealDiagnosticSwitchesStillWork)
{
    const Parsed p = line(L"-ltx p.ltx -r5_diag -level_live_dir l -level_live_frames 5,6 -r5_fault=draw -load test -level_ssr_omit x");
    CHECK(p.unlocked);
    CHECK(value(p, "-ltx") == "p.ltx");
    CHECK(value(p, "-level_live_dir") == "l");
    CHECK(value(p, "-level_live_frames") == "5,6");
    CHECK(after(p, "-r5_fault=") == "draw");
    CHECK(!has(p, "-level_ssr_omit"));
    // The replay option stays visible on either side of -load, as startup treats it.
    const Parsed replay = line(L"-r5_diag -load test -immersion_replay \"runs\\a b.imr\"");
    CHECK(has(replay, "-immersion_replay"));
    CHECK(value(replay, "-immersion_replay") == "runs\\a b.imr");
}

// No reader may look for a diagnostic as a part of a string, or go round the gate.
TEST(R5DiagGate, NoSourceReadsADiagnosticPastTheGate)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::path(__FILE__).parent_path().parent_path() / "ogsr_engine";
    const std::regex bad("(str|wcs)str\\([^;]*\"-(r5_|level_|n7_|n8_|r4_|m2b_|m2c_|m3_|s[0-9]+omit|pb|pt|gwo|lwm)|"
                         "CommandLineToArgvW\\(GetCommandLineW|GetEnvironmentVariable[AW]\\(");
    int scanned = 0, found = 0;
    for (const char* dir : {"Layers", "Include", "xr_3da", "xrGame"})
        for (const auto& entry : fs::recursive_directory_iterator(root / dir))
        {
            const auto extension = entry.path().extension();
            if ((extension != ".h" && extension != ".cpp") || entry.path().filename() == "r5_diag_gate.h")
                continue;
            std::ifstream file(entry.path(), std::ios::binary);
            std::string text;
            ++scanned;
            while (std::getline(file, text))
                if (std::regex_search(text, bad))
                {
                    ++found;
                    std::printf("gate bypass: %s: %s\n", entry.path().string().c_str(), text.c_str());
                }
        }
    CHECK(scanned > 100);
    CHECK(found == 0);
}

// Lead 494: the rows of every frame need their own switch; -r5_diag brings them too.
TEST(R5DiagGate, FrameRowsNeedTheirSwitch)
{
    CHECK(!frameLog(line(L"-r5_native_only -r5_native -level_live -level_ui")));
    CHECK(frameLog(line(L"-r5_native -r5_frame_log")));
    CHECK(frameLog(line(L"-r5_native -r5_diag")));
    CHECK(!frameLog(line(L"-ltx -r5_frame_log")));
    CHECK(!frameLog(line(L"-load x -r5_frame_log")));
    const Parsed p = line(L"-r5_frame_log -level_ssr_omit");
    CHECK(!p.unlocked);
    CHECK(!has(p, "-level_ssr_omit"));
    CHECK(p.ignored.size() == 1u);
}

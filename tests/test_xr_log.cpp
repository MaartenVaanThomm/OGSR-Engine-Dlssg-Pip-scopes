#include "mini_test.h"
#include "../ogsr_engine/xrCore/log_sink.h"

#include <chrono>
#include <filesystem>
#include <iterator>
#include <stdexcept>

TEST(XrLog, QuietStartupAndLiveDiskSwitch)
{
    namespace fs = std::filesystem;
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = fs::temp_directory_path() / ("ogsr-xr-log-" + unique);
    if (!fs::create_directory(root)) throw std::runtime_error("Cannot create isolated log test directory");
    const auto path = (root / "switch.log").string();
    int prepared = 0;
    const auto prepare = [&](const char*) { ++prepared; };
    xr_logging::Sink sink;
    CHECK_EQ(sink.Mode(), 0);
    CHECK(!sink.Enabled(false));
    CHECK(sink.Enabled(true));
    sink.Write("start", 5);
    sink.Flush();
    CHECK_EQ(sink.SetMode(1, path.c_str(), prepare), 1);
    CHECK(sink.Enabled(false));
    sink.Write("console", 7);
    CHECK_EQ(sink.SetMode(2, "", prepare), 1);
    CHECK_EQ(prepared, 0);
    CHECK(!fs::exists(path));

    CHECK_EQ(sink.SetMode(2, path.c_str(), prepare), 2);
    sink.Write("first", 5);
    CHECK_EQ(sink.SetMode(2, path.c_str(), prepare), 2);
    CHECK_EQ(prepared, 1);
    CHECK_EQ(sink.SetMode(0, path.c_str(), prepare), 0);
    sink.Write("off", 3);
    sink.Flush();
    CHECK_EQ(fs::file_size(path), 5u);
    CHECK_EQ(sink.SetMode(2, path.c_str(), prepare), 2);
    sink.Write("-second", 7);
    CHECK_EQ(sink.SetMode(1, path.c_str(), prepare), 1);
    sink.Write("console", 7);
    CHECK_EQ(prepared, 2);
    {
        std::ifstream in(path);
        const std::string contents{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        CHECK_EQ(contents, std::string("first-second"));
    }
    CHECK(fs::remove(path));
    CHECK(fs::remove(root));
}

TEST(XrLog, FatalErrorReportKeepsTheStartAndTheEnd)
{
    using xr_logging::RecentLines;
    RecentLines recent;
    std::vector<std::string> written;
    const auto write = [&](const std::string& line) { written.push_back(line); };
    CHECK(recent.Empty());
    recent.Add("build");
    recent.Add("crash");
    recent.Drain(write);
    CHECK(recent.Empty());
    CHECK_EQ(written.size(), 2u);
    CHECK_EQ(written.at(0), std::string("build"));
    CHECK_EQ(written.at(1), std::string("crash"));

    // A long session may not grow without limit, and the lines just before the error matter most.
    written.clear();
    constexpr std::size_t kept = RecentLines::firstLimit + RecentLines::lastLimit, total = kept + 5000;
    for (std::size_t i = 0; i < total; ++i) recent.Add(std::to_string(i));
    recent.Drain(write);
    CHECK_EQ(written.size(), kept + 1);
    CHECK_EQ(written.front(), std::string("0"));
    CHECK_EQ(written.at(RecentLines::firstLimit - 1), std::to_string(RecentLines::firstLimit - 1));
    CHECK(written.at(RecentLines::firstLimit).find("5000") != std::string::npos);
    CHECK_EQ(written.at(RecentLines::firstLimit + 1), std::to_string(total - RecentLines::lastLimit));
    CHECK_EQ(written.back(), std::to_string(total - 1));
    recent.Add("next");
    recent.Clear();
    CHECK(recent.Empty());
}

TEST(XrLog, FailureFallsBackToConsole)
{
    xr_logging::Sink sink;
    const auto fail = [](const char*) { throw std::runtime_error("path unavailable"); };
    CHECK_EQ(sink.SetMode(2, "unavailable", fail), 1);
    CHECK_EQ(sink.SetMode(-1, "unavailable", fail), 1);
    CHECK_EQ(sink.SetMode(3, "unavailable", fail), 1);
    CHECK_EQ(sink.SetMode(0, "unavailable", fail), 0);
    CHECK(!sink.Enabled(false));
}

TEST(XrLog, ScrollAfterQuietStartOrClear)
{
    using xr_logging::ReadLines;
    std::vector<std::string> history, lines;
    CHECK_EQ(xr_logging::ScrollLimit(0), 0);
    CHECK_EQ(ReadLines(history, lines, -1, 50), 0);
    CHECK(lines.empty());
    history = {"first", "second", "third"};
    CHECK_EQ(xr_logging::ScrollLimit(3), 2);
    CHECK_EQ(ReadLines(history, lines, 0, 2), 3);
    CHECK_EQ(lines.size(), 2u);
    CHECK_EQ(lines.at(0), std::string("second"));
    CHECK_EQ(lines.at(1), std::string("third"));
    CHECK_EQ(ReadLines(history, lines, 20, 2), 3);
    history.clear();
    CHECK_EQ(lines.size(), 1u);
    CHECK_EQ(lines.at(0), std::string("first"));
    CHECK_EQ(ReadLines(history, lines, 20, 2), 0);
    CHECK(lines.empty());
}

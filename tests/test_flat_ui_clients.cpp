// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/flat_ui_clients.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
struct Entry
{
    int Object;
    int Prio;
};

std::string Body(const char* file, const char* from)
{
    std::ifstream in(g_repoRoot + file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto at = text.find(from);
    return at == std::string::npos ? std::string{} : text.substr(at, 2000);
}

bool InOrder(const std::string& text, std::initializer_list<const char*> parts)
{
    std::size_t at = 0;
    for (const char* part : parts)
    {
        at = text.find(part, at);
        if (at == std::string::npos)
            return false;
    }
    return true;
}
} // namespace

TEST(FlatUiClients, VisitsInRegistratorOrderAndSkipsRemoved)
{
    const std::vector<Entry> entries{{1, 5}, {2, -1}, {3, 3}, {4, 3}};
    std::vector<int> seen;
    flat_ui::VisitLive(entries, 0xffffffffu, [&](int client) { seen.push_back(client); });
    CHECK(seen == (std::vector<int>{1, 3, 4}));
}

TEST(FlatUiClients, DragItemDrawsBeforeTutorialsAndCursorAsInR4)
{
    constexpr int low = 0x11111111; // REG_PRIORITY_LOW
    enum
    {
        Drag = 1,
        Tutorial,
        Cursor,
        Console,
        Gone
    };
    // Registration order, then the registrator's own sort: priority high to low, removed entries (-1) last.
    std::vector<Entry> entries{{Cursor, 1}, {Tutorial, 3}, {Gone, -1}, {Drag, low - 5000}, {Console, 1}};
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.Prio > b.Prio; });
    std::vector<int> seen;
    flat_ui::VisitLive(entries, 0xffffffffu, [&](int client) { seen.push_back(client); });
    CHECK(seen == (std::vector<int>{Drag, Tutorial, Cursor, Console}));
}

TEST(FlatUiClients, FlatPathsCallTheClientsAfterTheUi)
{
    CHECK(InOrder(Body("/ogsr_engine/xrGame/Level.cpp", "void CLevel::OnRenderFlatUi()"),
        {"HUD().RenderUI();", "g_btnHint->OnRender();", "load_screen_renderer.OnRender();", "RenderFlatSeqClients();"}));
    CHECK(InOrder(Body("/ogsr_engine/xrGame/MainMenu.h", "void RenderFlatMenu() override"),
        {"OnRender();", "RenderFlatSeqClients();"}));
}

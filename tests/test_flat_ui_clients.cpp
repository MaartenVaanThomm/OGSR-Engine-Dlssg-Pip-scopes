// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/flat_ui_clients.h"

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

TEST(FlatUiClients, TutorialsDrawBetweenTheUiAndTheCursor)
{
    CHECK(InOrder(Body("/ogsr_engine/xrGame/Level.cpp", "void CLevel::OnRenderFlatUi()"),
        {"HUD().RenderUI();", "load_screen_renderer.OnRender();", "RenderFlatSequencers();", "GetUICursor()->OnRender();"}));
    CHECK(InOrder(Body("/ogsr_engine/xrGame/MainMenu.h", "void RenderFlatMenu() override"),
        {"OnRender();", "RenderFlatSequencers();", "GetUICursor()->OnRender();"}));
}

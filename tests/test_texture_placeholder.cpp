// R4 placeholder for a missing texture (lead items 25/26), by Claude Sonnet 5.6.
#include "mini_test.h"
#include "../ogsr_engine/Include/level_texture.h"
#include <cstring>
#include <string>

TEST(TexturePlaceholder, PresentMissingAndNoPlaceholder)
{
    bool placeholder = true;
    const auto all = [](const char*) { return true; };
    CHECK(level_texture::textureFileName("wpn\\a", all, placeholder) == "wpn\\a");
    CHECK(!placeholder);
    const auto onlyPlaceholder = [](const char* n) { return std::strcmp(n, "ed\\ed_not_existing_texture") == 0; };
    CHECK(level_texture::textureFileName("wpn\\a", onlyPlaceholder, placeholder) == "ed\\ed_not_existing_texture");
    CHECK(placeholder);
    const auto none = [](const char*) { return false; };
    CHECK(level_texture::textureFileName("wpn\\a", none, placeholder).empty());
    CHECK(!placeholder);
}

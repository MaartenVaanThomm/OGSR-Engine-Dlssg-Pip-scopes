#include "mini_test.h"

#include "../ogsr_engine/Include/level_arena_share.h"

#include <vector>

// Negative for the GA rain out-of-memory: many submeshes and passes share one
// palette, so the arena must hold it once. Claude Sonnet 5.6.
TEST(ArenaShare, RepeatedPaletteTakesOneSlice)
{
    level_arena_share::Index<int> index;
    std::vector<unsigned char> palette(12288, 3);
    int allocations = 0;
    for (int draw = 0; draw < 600; ++draw)
        if (!index.find(palette.data(), palette.size()))
            index.add(palette.data(), palette.size(), ++allocations);
    CHECK_EQ(allocations, 1);

    palette[12000] = 4; // a different pose must not reuse the slice
    CHECK(index.find(palette.data(), palette.size()) == nullptr);
    index.add(palette.data(), palette.size(), 2);
    CHECK_EQ(*index.find(palette.data(), palette.size()), 2);
    CHECK(index.find(palette.data(), 6144) == nullptr);

    index.clear();
    CHECK(index.find(palette.data(), palette.size()) == nullptr);
    CHECK_EQ(index.size(), 0u);
}

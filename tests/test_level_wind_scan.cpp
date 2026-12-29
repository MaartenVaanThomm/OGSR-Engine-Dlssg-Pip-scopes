#include "mini_test.h"

#include "../ogsr_engine/Include/level_wind_scan.h"

TEST(LevelWindScan, NoBranchShaderNeedsNoWind)
{
    const level_wind_scan::Scan scan;
    CHECK(scan.none());
}

TEST(LevelWindScan, OneImageRepeatedIsAccepted)
{
    level_wind_scan::Scan scan;
    CHECK(scan.add("wind\\wind_wave"));
    CHECK(scan.add("wind\\wind_wave"));
    CHECK(!scan.none());
    CHECK(scan.name == "wind\\wind_wave");
}

TEST(LevelWindScan, SecondImageIsAmbiguous)
{
    level_wind_scan::Scan scan;
    CHECK(scan.add("wind\\wind_wave"));
    CHECK(!scan.add("wind\\other"));
    CHECK(scan.name == "wind\\wind_wave");
}

// Wind level, level without, wind level: each load has its own scan.
TEST(LevelWindScan, ReloadCarriesNothingOver)
{
    level_wind_scan::Scan first;
    CHECK(first.add("wind\\wind_wave"));
    level_wind_scan::Scan second;
    CHECK(second.none());
    CHECK(second.name.empty());
    level_wind_scan::Scan third;
    CHECK(third.add("wind\\other"));
    CHECK(!third.none());
}

TEST(LevelWindScan, GrassWithoutBranchShaderNamesTheGrassImage)
{
    level_wind_scan::Scan scan;
    scan.addGrass(true);
    CHECK(!scan.none());
    CHECK(scan.name == "fx\\wind_wave");
}

TEST(LevelWindScan, NeitherGrassNorBranchNeedsNoWind)
{
    level_wind_scan::Scan scan;
    scan.addGrass(false);
    CHECK(scan.none());
}

TEST(LevelWindScan, BranchImageWinsOverGrass)
{
    level_wind_scan::Scan scan;
    CHECK(scan.add("wind\\other"));
    scan.addGrass(true);
    CHECK(scan.name == "wind\\other");
}

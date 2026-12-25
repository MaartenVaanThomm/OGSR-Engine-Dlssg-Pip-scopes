// Cancelled load: teardown waits for a launched or running collision build only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../ogsr_engine/xrCDB/cdb_build_wait.h"

#include <chrono>
#include <stdexcept>
#include <thread>

TEST(CdbBuildWait, IdleAndReadyModelsDoNotWait)
{
    for (std::uint32_t s : {CDB::kModelIdle, CDB::kModelReady})
    {
        std::atomic<std::uint32_t> status{s};
        CDB::waitForPendingBuild(status);
        CHECK_EQ(status.load(), s);
    }
}

TEST(CdbBuildWait, LaunchedBuildIsWaitedForBeforeItsThreadRuns)
{
    std::atomic<std::uint32_t> status{CDB::kModelIdle};
    std::atomic<bool> built{false};
    std::thread builder;
    CHECK(CDB::launchPendingBuild(status, [&] {
        builder = std::thread{[&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            CHECK(CDB::claimBuild(status));
            built = true;
            status = CDB::kModelReady;
        }};
    }));
    CDB::waitForPendingBuild(status);
    CHECK(built.load());
    builder.join();
}

TEST(CdbBuildWait, FailedLaunchLeavesNothingPendingAndOneBuilderClaims)
{
    std::atomic<std::uint32_t> status{CDB::kModelIdle};
    CHECK(!CDB::launchPendingBuild(status, [] { throw std::runtime_error("no thread"); }));
    CDB::waitForPendingBuild(status);
    CHECK(CDB::claimBuild(status));
    CHECK(!CDB::claimBuild(status));
}

#include "mini_test.h"

#include "../ogsr_engine/xrCDB/cdb_build_wait.h"

#include <chrono>
#include <stdexcept>

// N8 M2 2B early cancel: the wait used by CDB::MODEL::~MODEL.
// Claude Sonnet 5.6 (Claude Code).

TEST(CdbBuildWait, UnstartedAndFinishedModelsReturn) {
    // Without the guard an idle model spins here forever.
    const std::atomic<std::uint32_t> idle{CDB::kModelIdle};
    CDB::waitForPendingBuild(idle);
    const std::atomic<std::uint32_t> ready{CDB::kModelReady};
    CDB::waitForPendingBuild(ready);
    CHECK(idle.load() == CDB::kModelIdle);
}

TEST(CdbBuildWait, PendingBuildIsWaitedFor) {
    std::atomic<std::uint32_t> status{CDB::kModelBuilding};
    std::atomic<bool> built{false};
    std::thread builder([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        built = true;
        status = CDB::kModelReady;
    });
    CDB::waitForPendingBuild(status);
    CHECK(built.load());
    builder.join();
}

TEST(CdbBuildWait, FailedLaunchLeavesNothingToWaitFor) {
    std::atomic<std::uint32_t> status{CDB::kModelIdle};
    CHECK(!CDB::launchPendingBuild(status, [] { throw std::runtime_error("no thread"); }));
    CHECK(status.load() == CDB::kModelIdle);
    CDB::waitForPendingBuild(status);
    CHECK(CDB::claimBuild(status)); // the synchronous fallback may still build
}

TEST(CdbBuildWait, LaunchedBuildIsWaitedForBeforeItStarts) {
    std::atomic<std::uint32_t> status{CDB::kModelIdle};
    std::atomic<bool> built{false};
    std::thread builder;
    CHECK(CDB::launchPendingBuild(status, [&] {
        builder = std::thread([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            CHECK(CDB::claimBuild(status));
            built = true;
            status = CDB::kModelReady;
        });
    }));
    CDB::waitForPendingBuild(status);
    CHECK(built.load());
    builder.join();
}

TEST(CdbBuildWait, SecondBuildIsRejected) {
    std::atomic<std::uint32_t> status{CDB::kModelIdle};
    CHECK(CDB::claimBuild(status));
    CHECK(!CDB::claimBuild(status));
    status = CDB::kModelReady;
    CHECK(!CDB::claimBuild(status));
}

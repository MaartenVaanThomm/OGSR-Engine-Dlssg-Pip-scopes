#pragma once
// Early cancel of a collision model (N7 F4). Ported from the DX12 branch's N8 M2 2B
// header. Claude Sonnet 5.6 (Claude Code). Pure std so tests/ can exercise it.

#include <atomic>
#include <cstdint>
#include <thread>

namespace CDB
{
enum : std::uint32_t
{
    kModelIdle = 0, // no build requested: nothing will ever publish kModelReady
    kModelBuilding = 1,
    kModelReady = 2,
    kModelRequested = 3 // a build thread was launched and has not entered build()
};

// Teardown wait. A cancelled load destroys a model that was never built, so
// only a launched or running build may be waited for.
inline void waitForPendingBuild(const std::atomic<std::uint32_t>& status)
{
    for (std::uint32_t s = status.load(); s == kModelRequested || s == kModelBuilding; s = status.load())
        std::this_thread::yield();
}

// Publishes the request before the thread exists, so teardown cannot miss it,
// and withdraws it if the launch throws: then no thread will ever finish it.
template <class Launch>
bool launchPendingBuild(std::atomic<std::uint32_t>& status, Launch&& launch)
{
    status = kModelRequested;
    try
    {
        launch();
        return true;
    }
    catch (...)
    {
        status = kModelIdle;
        return false;
    }
}

// Entry of build(): one builder only, either unannounced or the launched one.
inline bool claimBuild(std::atomic<std::uint32_t>& status)
{
    std::uint32_t expected = kModelIdle;
    if (status.compare_exchange_strong(expected, kModelBuilding))
        return true;
    return expected == kModelRequested && status.compare_exchange_strong(expected, kModelBuilding);
}
} // namespace CDB

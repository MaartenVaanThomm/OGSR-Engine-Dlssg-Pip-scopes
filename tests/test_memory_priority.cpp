// Lead 525: the memory priority of the level loader's thread.
// Author: Claude Opus 5.6 (claude-opus-5-6).
#include "mini_test.h"

#include "../ogsr_engine/Include/memory_priority.h"

#include <stdexcept>

namespace
{
ULONG current()
{
    MEMORY_PRIORITY_INFORMATION now{};
    GetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &now, sizeof(now));
    return now.MemoryPriority;
}

struct At
{
    ULONG before = current();
    explicit At(ULONG value) { set(value); }
    ~At() { set(before); }
    static void set(ULONG value)
    {
        MEMORY_PRIORITY_INFORMATION wanted{value};
        SetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &wanted, sizeof(wanted));
    }
};
} // namespace

TEST(MemoryPriority, RaisedForTheScopeAndPutBack)
{
    At low(MEMORY_PRIORITY_BELOW_NORMAL);
    CHECK(current() == MEMORY_PRIORITY_BELOW_NORMAL);
    {
        memory_priority::NormalScope scope;
        CHECK(current() == MEMORY_PRIORITY_NORMAL);
    }
    CHECK(current() == MEMORY_PRIORITY_BELOW_NORMAL);
}

TEST(MemoryPriority, PutBackAfterAnException)
{
    At low(MEMORY_PRIORITY_LOW);
    try
    {
        memory_priority::NormalScope scope;
        throw std::runtime_error("x");
    }
    catch (const std::runtime_error&)
    {}
    CHECK(current() == MEMORY_PRIORITY_LOW);
}

TEST(MemoryPriority, NormalIsLeftAlone)
{
    At normal(MEMORY_PRIORITY_NORMAL);
    {
        memory_priority::NormalScope scope;
        At::set(MEMORY_PRIORITY_LOW); // a scope that set nothing puts nothing back
    }
    CHECK(current() == MEMORY_PRIORITY_LOW);
}

#pragma once
// Lead 525: how long Windows keeps the pages a thread reads depends on the thread's memory priority. A
// process started from a tool can have less than normal, and then loses them first when memory is short.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <windows.h>

namespace memory_priority
{
// Raises the calling thread to normal for a scope. A thread that has normal already, or whose value can't
// be read, stays as it is.
class NormalScope
{
public:
    NormalScope()
    {
        if (GetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &old_, sizeof(old_)) && old_.MemoryPriority < MEMORY_PRIORITY_NORMAL)
        {
            MEMORY_PRIORITY_INFORMATION normal{MEMORY_PRIORITY_NORMAL};
            raised_ = SetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &normal, sizeof(normal)) != FALSE;
        }
    }
    ~NormalScope()
    {
        if (raised_)
            SetThreadInformation(GetCurrentThread(), ThreadMemoryPriority, &old_, sizeof(old_));
    }
    NormalScope(const NormalScope&) = delete;
    NormalScope& operator=(const NormalScope&) = delete;

private:
    MEMORY_PRIORITY_INFORMATION old_{};
    bool raised_{};
};
} // namespace memory_priority

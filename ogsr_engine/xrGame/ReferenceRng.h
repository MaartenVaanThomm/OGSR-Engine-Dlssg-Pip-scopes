// Private ::Random stream for a step that runs on a pool worker in the immersion reference replay.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#pragma once

#include "ImmersionReplay.h"

// -immersion_reference only: a worker thread's thread-local ::Random is seeded from OS entropy, and which
// worker runs a job varies with timing. The guard swaps the calling thread's generator for a stream seeded
// with `seed` for the guard's lifetime and restores it after, so the step neither perturbs nor reads any
// thread's shared stream. Without the reference flag the constructor does nothing.
class CReferenceRng
{
public:
    explicit CReferenceRng(u32 seed) : m_active(ImmersionReplay::ReferenceActive())
    {
        if (m_active)
        {
            m_saved = xr_new<CRandom>(Random);
            Random.seed(seed);
        }
    }
    ~CReferenceRng()
    {
        if (m_active)
        {
            Random = *m_saved;
            xr_delete(m_saved);
        }
    }

private:
    CReferenceRng(const CReferenceRng&) = delete;
    CReferenceRng& operator=(const CReferenceRng&) = delete;

    const bool m_active;
    CRandom* m_saved = nullptr;
};

// Reference replay only: a task the engine joins at frame end runs here instead, on the submitting thread, so
// it reads this tick's state and its results are complete before the caller goes on. One log line per tick
// that ran any (written when the next such tick starts): their number and total cost.
template <class Task>
void RunReferenceInline(const Task& task)
{
    const auto start = std::chrono::steady_clock::now();
    task();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    static std::mutex lock;
    static u32 tick = 0, calls = 0;
    static double total = 0.;
    std::scoped_lock guard(lock);
    const u32 now = ImmersionReplay::ReferenceTick();
    if (calls && now != tick)
    {
        Msg("N7INLINE tick=%u calls=%u ms=%.3f", tick, calls, total);
        calls = 0;
        total = 0.;
    }
    tick = now;
    ++calls;
    total += ms;
}

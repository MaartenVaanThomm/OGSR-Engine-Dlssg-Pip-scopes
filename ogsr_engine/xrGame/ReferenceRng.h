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

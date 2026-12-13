#pragma once
// R5 GPU/CPU timeline collector (opt-in, D3D11 immediate context).
// Standalone header included by r4.cpp. Caller owns enabling and start
// alignment and drives one call sequence per CRender::Begin:
//   begin(dev, ctx, frame, offset) every frame, offset 0 at seg:still,
//   beforeWait() at end of scene before HW.WaitOnSwapChain,
//   afterWait(), beforePresent(), afterPresent() around HW.PresentSwapChain.
// Measures GPU only for offsets 64..319 (256 rows). Polls with DONOTFLUSH
// from begin() once offset > 326 and emits exactly one report block.
// No exceptions, no locks, no success logging while measuring.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <wrl/client.h>
#include <d3d11_1.h>

namespace r5timeline {
namespace detail {
using Microsoft::WRL::ComPtr;

constexpr unsigned kGpuFirst = 64;
constexpr unsigned kRows = 256;
constexpr unsigned kGpuLast = kGpuFirst + kRows - 1; // 319
constexpr unsigned kPollAfter = 326;

inline ComPtr<ID3D11Query> g_start[kRows];
inline ComPtr<ID3D11Query> g_end[kRows];
inline ComPtr<ID3D11Query> g_disjoint[kRows];
inline ID3D11DeviceContext* g_ctx = nullptr;

inline bool g_active = false; // capture started at offset 0, not yet emitted
inline bool g_reported = false; // one R5TIME block (report or error) already out
inline bool g_queries = false; // all 256 sets created for this capture

inline unsigned long long g_qpcFreq = 0;
inline unsigned g_curRow = 0;
inline bool g_curValid = false;

inline unsigned g_frame[kRows] = {};
inline unsigned long long g_cpuBegin[kRows] = {};
inline unsigned long long g_cpuBeforeWait[kRows] = {};
inline unsigned long long g_cpuAfterWait[kRows] = {};
inline unsigned long long g_cpuBeforePresent[kRows] = {};
inline unsigned long long g_cpuAfterPresent[kRows] = {};
inline bool g_haveBegin[kRows] = {};
inline bool g_haveBeforeWait[kRows] = {};
inline bool g_haveAfterWait[kRows] = {};
inline bool g_haveBeforePresent[kRows] = {};
inline bool g_haveAfterPresent[kRows] = {};

inline unsigned long long qpcNow() noexcept
{
    LARGE_INTEGER li{};
    if (!::QueryPerformanceCounter(&li))
        return 0;
    return static_cast<unsigned long long>(li.QuadPart);
}

inline void fail(const char* reason) noexcept
{
    ::Msg("R5TIME error %s", reason ? reason : "unknown");
    g_active = false;
    g_reported = true;
    g_curValid = false;
}

inline void clearRows() noexcept
{
    for (unsigned i = 0; i < kRows; ++i)
    {
        g_frame[i] = 0;
        g_cpuBegin[i] = g_cpuBeforeWait[i] = g_cpuAfterWait[i] = 0;
        g_cpuBeforePresent[i] = g_cpuAfterPresent[i] = 0;
        g_haveBegin[i] = g_haveBeforeWait[i] = g_haveAfterWait[i] = false;
        g_haveBeforePresent[i] = g_haveAfterPresent[i] = false;
    }
}

// Single non-blocking poll pass. Returns when ready and emitted, when
// failed, or immediately while any query is still busy (retry next begin).
inline void tryCollect() noexcept
{
    if (!g_active || g_reported || !g_queries || !g_ctx)
        return;
    for (unsigned i = 0; i < kRows; ++i)
    {
        if (!g_start[i] || !g_end[i] || !g_disjoint[i])
        {
            fail("no_queries");
            return;
        }
        if (!g_haveBegin[i] || !g_haveBeforeWait[i] || !g_haveAfterWait[i] || !g_haveBeforePresent[i] || !g_haveAfterPresent[i])
        {
            fail("missing_cpu");
            return;
        }
    }

    unsigned long long freq[kRows] = {};
    unsigned long long ts0[kRows] = {};
    unsigned long long ts1[kRows] = {};
    for (unsigned i = 0; i < kRows; ++i)
    {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        const HRESULT hrDj = g_ctx->GetData(g_disjoint[i].Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hrDj == S_FALSE)
            return; // not ready yet, retry on a later begin
        if (FAILED(hrDj))
        {
            fail("gpu_failed");
            return;
        }
        if (dj.Disjoint)
        {
            // Honest report: D3D11On12-style backends report Disjoint==TRUE
            // with unusable ticks instead of real GPU timestamps.
            fail("disjoint");
            return;
        }
        freq[i] = static_cast<unsigned long long>(dj.Frequency);
        HRESULT hr0 = g_ctx->GetData(g_start[i].Get(), &ts0[i], sizeof(ts0[i]), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hr0 == S_FALSE)
            return;
        if (FAILED(hr0))
        {
            fail("gpu_failed");
            return;
        }
        HRESULT hr1 = g_ctx->GetData(g_end[i].Get(), &ts1[i], sizeof(ts1[i]), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hr1 == S_FALSE)
            return;
        if (FAILED(hr1))
        {
            fail("gpu_failed");
            return;
        }
    }

    ::Msg("R5TIME begin %llu", g_qpcFreq);
    for (unsigned i = 0; i < kRows; ++i)
    {
        ::Msg("R5TIME row %u %llu %llu %llu %llu %llu %llu %llu %llu", g_frame[i], g_cpuBegin[i],
            g_cpuBeforeWait[i], g_cpuAfterWait[i], g_cpuBeforePresent[i], g_cpuAfterPresent[i], freq[i], ts0[i], ts1[i]);
    }
    ::Msg("R5TIME end 256");
    g_active = false;
    g_reported = true;
    g_curValid = false;
}
} // namespace detail

inline void reset() noexcept
{
    for (unsigned i = 0; i < detail::kRows; ++i)
    {
        detail::g_start[i].Reset();
        detail::g_end[i].Reset();
        detail::g_disjoint[i].Reset();
    }
    detail::g_ctx = nullptr;
    detail::g_active = false;
    detail::g_reported = false;
    detail::g_queries = false;
    detail::g_qpcFreq = 0;
    detail::g_curValid = false;
    detail::clearRows();
}

inline void begin(ID3D11Device* device, ID3D11DeviceContext* ctx, unsigned frame, unsigned offset) noexcept
{
    if (offset == 0)
    {
        // Fresh capture: drop any previous session and pre-create all sets.
        reset();
        if (!device || !ctx)
        {
            detail::fail("no_device");
            return;
        }
        LARGE_INTEGER fq{};
        if (!::QueryPerformanceFrequency(&fq) || fq.QuadPart <= 0)
        {
            detail::fail("qpc");
            return;
        }
        detail::g_qpcFreq = static_cast<unsigned long long>(fq.QuadPart);
        for (unsigned i = 0; i < detail::kRows; ++i)
        {
            D3D11_QUERY_DESC qd{};
            qd.MiscFlags = 0;
            qd.Query = D3D11_QUERY_TIMESTAMP;
            if (FAILED(device->CreateQuery(&qd, &detail::g_start[i])) || !detail::g_start[i])
            {
                detail::fail("create_failed");
                return;
            }
            if (FAILED(device->CreateQuery(&qd, &detail::g_end[i])) || !detail::g_end[i])
            {
                detail::fail("create_failed");
                return;
            }
            qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            if (FAILED(device->CreateQuery(&qd, &detail::g_disjoint[i])) || !detail::g_disjoint[i])
            {
                detail::fail("create_failed");
                return;
            }
        }
        detail::g_ctx = ctx;
        detail::g_queries = true;
        detail::g_active = true;
        detail::g_reported = false;
    }

    if (!detail::g_active || detail::g_reported || !detail::g_queries || !detail::g_ctx)
    {
        // Not opted in, or this capture already reported: stay silent.
        if (offset == 0)
            return; // offset 0 failure already reported by fail()
        return;
    }
    // Keep the latest immediate context in case the caller re-fetches it.
    if (ctx)
        detail::g_ctx = ctx;

    if (offset >= detail::kGpuFirst && offset <= detail::kGpuLast)
    {
        const unsigned row = offset - detail::kGpuFirst;
        detail::g_curRow = row;
        detail::g_curValid = true;
        detail::g_frame[row] = frame;
        const unsigned long long t = detail::qpcNow();
        if (t)
        {
            detail::g_cpuBegin[row] = t;
            detail::g_haveBegin[row] = true;
        }
        detail::g_ctx->Begin(detail::g_disjoint[row].Get());
        detail::g_ctx->End(detail::g_start[row].Get());
        return;
    }

    detail::g_curValid = false;
    if (offset > detail::kPollAfter)
        detail::tryCollect();
}

inline void beforeWait() noexcept
{
    if (!detail::g_active || detail::g_reported || !detail::g_curValid || !detail::g_ctx)
        return;
    const unsigned row = detail::g_curRow;
    if (row >= detail::kRows)
        return;
    const unsigned long long t = detail::qpcNow();
    if (t)
    {
        detail::g_cpuBeforeWait[row] = t;
        detail::g_haveBeforeWait[row] = true;
    }
    // Close the GPU span opened in begin().
    detail::g_ctx->End(detail::g_end[row].Get());
    detail::g_ctx->End(detail::g_disjoint[row].Get());
}

inline void afterWait() noexcept
{
    if (!detail::g_active || detail::g_reported || !detail::g_curValid)
        return;
    const unsigned row = detail::g_curRow;
    if (row >= detail::kRows)
        return;
    const unsigned long long t = detail::qpcNow();
    if (t)
    {
        detail::g_cpuAfterWait[row] = t;
        detail::g_haveAfterWait[row] = true;
    }
}

inline void beforePresent() noexcept
{
    if (!detail::g_active || detail::g_reported || !detail::g_curValid)
        return;
    const unsigned row = detail::g_curRow;
    if (row >= detail::kRows)
        return;
    const unsigned long long t = detail::qpcNow();
    if (t)
    {
        detail::g_cpuBeforePresent[row] = t;
        detail::g_haveBeforePresent[row] = true;
    }
}

inline void afterPresent() noexcept
{
    if (!detail::g_active || detail::g_reported || !detail::g_curValid)
        return;
    const unsigned row = detail::g_curRow;
    if (row >= detail::kRows)
        return;
    const unsigned long long t = detail::qpcNow();
    if (t)
    {
        detail::g_cpuAfterPresent[row] = t;
        detail::g_haveAfterPresent[row] = true;
    }
}
} // namespace r5timeline

#pragma once
// Opt-in lifetime and pipeline-creation measurements for nativevk_opaque
// (--stress N). Measurement only: no replay logic lives here.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <dxgi1_4.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>
#include <vulkan/vulkan.hpp>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "dxgi.lib")

namespace lifetime {
constexpr unsigned maxCycles = 100000;

// Parses the value after --stress. Throws on anything but 1..maxCycles.
inline unsigned parseCount(const wchar_t *text) {
  wchar_t *end = nullptr;
  const unsigned long v = std::wcstoul(text, &end, 10);
  if (!*text || *end || v < 1 || v > maxCycles)
    throw std::runtime_error("--stress needs an integer in 1..100000");
  return static_cast<unsigned>(v);
}

inline int64_t now() { // monotonic: QueryPerformanceCounter
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}
inline int64_t frequency() {
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  return f.QuadPart;
}
inline double ms(int64_t ticks) {
  return 1000.0 * double(ticks) / double(frequency());
}

// Process private bytes (commit charge), as in the DX12 methodology.
inline uint64_t privateBytes() {
  PROCESS_MEMORY_COUNTERS_EX c{};
  c.cb = sizeof c;
  if (!GetProcessMemoryInfo(GetCurrentProcess(),
                            reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&c),
                            sizeof c))
    throw std::runtime_error("GetProcessMemoryInfo failed");
  return c.PrivateUsage;
}

// Per-process video memory from DXGI QueryVideoMemoryInfo, summed over
// hardware adapters. The Vulkan device is not matched to an adapter
// (device.h exposes no LUID), so this is process-wide and unverified as
// belonging to the replay device. available == false when DXGI fails.
struct Gpu {
  bool available = false;
  uint64_t local = 0, nonlocal = 0;
};
template <class F> inline void eachAdapter(F f) {
  IDXGIFactory1 *factory = nullptr;
  if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),
                                reinterpret_cast<void **>(&factory))))
    return;
  for (UINT i = 0;; ++i) {
    IDXGIAdapter1 *a1 = nullptr;
    if (factory->EnumAdapters1(i, &a1) == DXGI_ERROR_NOT_FOUND)
      break;
    DXGI_ADAPTER_DESC1 desc{};
    IDXGIAdapter3 *a3 = nullptr;
    if (SUCCEEDED(a1->GetDesc1(&desc)) &&
        !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
        SUCCEEDED(a1->QueryInterface(__uuidof(IDXGIAdapter3),
                                     reinterpret_cast<void **>(&a3)))) {
      DXGI_QUERY_VIDEO_MEMORY_INFO local{}, nonlocal{};
      if (SUCCEEDED(a3->QueryVideoMemoryInfo(
              0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) &&
          SUCCEEDED(a3->QueryVideoMemoryInfo(
              0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonlocal)))
        f(desc, local.CurrentUsage, nonlocal.CurrentUsage);
      a3->Release();
    }
    a1->Release();
  }
  factory->Release();
}
inline Gpu gpuMemory() {
  Gpu g;
  eachAdapter([&](const DXGI_ADAPTER_DESC1 &, uint64_t l, uint64_t n) {
    g.available = true;
    g.local += l;
    g.nonlocal += n;
  });
  return g;
}

inline size_t cacheBytes(vk::Device d, vk::PipelineCache c) {
  return d.getPipelineCacheData(c).size();
}

struct Cycle {
  int64_t pipelineTicks = 0; // vkCreateGraphicsPipelines only
  int64_t cycleTicks = 0;    // whole replay including teardown of its scope
  uint64_t privateBytes = 0; // after retirement (waitIdle)
  size_t cacheBytes = 0;
  Gpu gpu;
  unsigned errors = 0; // cumulative validation errors seen so far
};

inline double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

class Series {
  std::vector<Cycle> rows;
  static constexpr double mib = 1024.0 * 1024.0;

public:
  void header() const {
    std::printf("stress_clock qpc_hz=%lld\n", static_cast<long long>(frequency()));
    bool any = false;
    eachAdapter([&](const DXGI_ADAPTER_DESC1 &d, uint64_t, uint64_t) {
      std::printf("stress_gpu adapter=%ls (summed in CSV; not matched to the "
                  "Vulkan device)\n",
                  d.Description);
      any = true;
    });
    if (!any)
      std::puts("stress_gpu unavailable (columns are -1)");
    std::puts("stress_csv,iter,pipeline_ticks,pipeline_ms,cycle_ticks,cycle_ms,"
              "private_bytes,cache_bytes,gpu_local_bytes,gpu_nonlocal_bytes,"
              "validation_errors");
  }
  void add(const Cycle &c) {
    rows.push_back(c);
    std::printf("stress_csv,%zu,%lld,%.4f,%lld,%.4f,%llu,%zu,%lld,%lld,%u\n",
                rows.size(), static_cast<long long>(c.pipelineTicks),
                ms(c.pipelineTicks), static_cast<long long>(c.cycleTicks),
                ms(c.cycleTicks),
                static_cast<unsigned long long>(c.privateBytes), c.cacheBytes,
                c.gpu.available ? static_cast<long long>(c.gpu.local) : -1,
                c.gpu.available ? static_cast<long long>(c.gpu.nonlocal) : -1,
                c.errors);
    std::fflush(stdout);
  }
  void summary() const {
    if (rows.empty())
      return;
    auto stat = [&](const char *name, auto field) {
      std::vector<double> rest;
      for (size_t i = 1; i < rows.size(); ++i)
        rest.push_back(field(rows[i]));
      if (rest.empty())
        std::printf("stress_summary %s first_ms=%.4f repeats=0\n", name,
                    field(rows[0]));
      else
        std::printf("stress_summary %s first_ms=%.4f repeat_median_ms=%.4f "
                    "repeat_min_ms=%.4f repeat_max_ms=%.4f repeats=%zu\n",
                    name, field(rows[0]), median(rest),
                    *std::min_element(rest.begin(), rest.end()),
                    *std::max_element(rest.begin(), rest.end()), rest.size());
    };
    stat("pipeline", [](const Cycle &c) { return ms(c.pipelineTicks); });
    stat("cycle", [](const Cycle &c) { return ms(c.cycleTicks); });
    auto [lo, hi] = std::minmax_element(
        rows.begin(), rows.end(), [](const Cycle &a, const Cycle &b) {
          return a.privateBytes < b.privateBytes;
        });
    std::printf("stress_summary private_mib first=%.2f min=%.2f max=%.2f "
                "final=%.2f (post-retirement samples; transient peaks not "
                "captured)\n",
                rows.front().privateBytes / mib, lo->privateBytes / mib,
                hi->privateBytes / mib, rows.back().privateBytes / mib);
    if (rows.front().gpu.available) {
      auto [gl, gh] = std::minmax_element(
          rows.begin(), rows.end(), [](const Cycle &a, const Cycle &b) {
            return a.gpu.local < b.gpu.local;
          });
      std::printf("stress_summary gpu_local_mib first=%.2f min=%.2f max=%.2f "
                  "final=%.2f\n",
                  rows.front().gpu.local / mib, gl->gpu.local / mib,
                  gh->gpu.local / mib, rows.back().gpu.local / mib);
    }
    std::printf("stress_summary pipeline_cache_bytes first=%zu final=%zu\n",
                rows.front().cacheBytes, rows.back().cacheBytes);
  }
};
} // namespace lifetime

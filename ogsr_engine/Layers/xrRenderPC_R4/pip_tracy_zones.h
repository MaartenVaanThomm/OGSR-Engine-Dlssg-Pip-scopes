#pragma once

// R13: emit each phase-0 zone under a main-pass name and a pip_-prefixed PiP-pass
// name, selected via Tracy's active flag. The source-location statics are declared
// manually (instead of via ZoneNamedN / TracyD3D11NamedZone) so the two zones on
// one source line get distinct names. Expands to nothing without TRACY_ENABLE, so
// the pip expression is never evaluated (and never warns) in plain Release.
// Requires stdafx.h (tracy/TracyD3D11.hpp) to be included first.
#ifdef TRACY_ENABLE

#  if defined TRACY_HAS_CALLSTACK && defined TRACY_CALLSTACK
#    define RR_PIP_ZONE(name)                                                                                                                                 \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_sl_main_, TracyLine){ name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };            \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_sl_pip_, TracyLine){ "pip_" name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };       \
        tracy::ScopedZone TracyConcat(__rr_z_main_, TracyLine)(&TracyConcat(__rr_sl_main_, TracyLine), TRACY_CALLSTACK, !RImplementation.m_bRenderingPipScope); \
        tracy::ScopedZone TracyConcat(__rr_z_pip_, TracyLine)(&TracyConcat(__rr_sl_pip_, TracyLine), TRACY_CALLSTACK, RImplementation.m_bRenderingPipScope)
#    define RR_PIP_GPU_ZONE(name)                                                                                                                                     \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_slg_main_, TracyLine){ name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };              \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_slg_pip_, TracyLine){ "pip_" name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };         \
        tracy::D3D11ZoneScope TracyConcat(__rr_zg_main_, TracyLine)(HW.profiler_ctx, &TracyConcat(__rr_slg_main_, TracyLine), TRACY_CALLSTACK, !RImplementation.m_bRenderingPipScope); \
        tracy::D3D11ZoneScope TracyConcat(__rr_zg_pip_, TracyLine)(HW.profiler_ctx, &TracyConcat(__rr_slg_pip_, TracyLine), TRACY_CALLSTACK, RImplementation.m_bRenderingPipScope)
#  else
#    define RR_PIP_ZONE(name)                                                                                                                               \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_sl_main_, TracyLine){ name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };            \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_sl_pip_, TracyLine){ "pip_" name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };       \
        tracy::ScopedZone TracyConcat(__rr_z_main_, TracyLine)(&TracyConcat(__rr_sl_main_, TracyLine), !RImplementation.m_bRenderingPipScope);                 \
        tracy::ScopedZone TracyConcat(__rr_z_pip_, TracyLine)(&TracyConcat(__rr_sl_pip_, TracyLine), RImplementation.m_bRenderingPipScope)
#    define RR_PIP_GPU_ZONE(name)                                                                                                                               \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_slg_main_, TracyLine){ name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };              \
        static constexpr tracy::SourceLocationData TracyConcat(__rr_slg_pip_, TracyLine){ "pip_" name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 };         \
        tracy::D3D11ZoneScope TracyConcat(__rr_zg_main_, TracyLine)(HW.profiler_ctx, &TracyConcat(__rr_slg_main_, TracyLine), !RImplementation.m_bRenderingPipScope); \
        tracy::D3D11ZoneScope TracyConcat(__rr_zg_pip_, TracyLine)(HW.profiler_ctx, &TracyConcat(__rr_slg_pip_, TracyLine), RImplementation.m_bRenderingPipScope)
#  endif

#else

#  define RR_PIP_ZONE(name)
#  define RR_PIP_GPU_ZONE(name)

#endif

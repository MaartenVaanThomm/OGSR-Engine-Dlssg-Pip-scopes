#pragma once

// Claude Sonnet 5.6. The present failure message only had the outer call name
// ("recordView"); record the source line that produced E_UNEXPECTED. Used on the
// render thread; needs HRESULT from the including header.

namespace r5::native {

inline const char* gFailFile = nullptr;
inline int gFailLine = 0;

inline HRESULT failSite(const char* file, int line) noexcept
{
    for (const char* p = file; *p; ++p)
        if (*p == '\\' || *p == '/')
            file = p + 1;
    gFailFile = file;
    gFailLine = line;
    return E_UNEXPECTED;
}

} // namespace r5::native

#define R5_UNEXPECTED ::r5::native::failSite(__FILE__, __LINE__)

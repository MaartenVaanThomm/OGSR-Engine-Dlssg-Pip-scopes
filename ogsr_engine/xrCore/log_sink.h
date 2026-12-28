#pragma once
#include <algorithm>
#include <atomic>
#include <fstream>

namespace xr_logging
{
// The logger serializes mode changes and writes under the same lock.
// Producers can skip formatting and locking when the mode is zero.
class Sink
{
    std::atomic<int> mode{0};
    std::ofstream file;

public:
    int Mode() const noexcept { return mode.load(std::memory_order_relaxed); }
    bool Enabled(bool manual) const noexcept { return manual || Mode() != 0; }

    template<class Prepare>
    int SetMode(int requested, const char* path, Prepare prepare)
    {
        if (requested < 0 || requested > 2) return Mode();
        if (requested == 2 && (!path || !*path)) requested = 1;
        if (requested != 2)
        {
            mode.store(requested);
            if (file.is_open()) file.close();
            return requested;
        }
        if (!file.is_open())
        {
            try
            {
                prepare(path);
                file.clear();
                file.open(path, std::ios::out | std::ios::app);
            }
            catch (...) { requested = 1; }
            if (!file.is_open()) requested = 1;
        }
        mode.store(requested);
        return requested;
    }

    void Write(const char* data, std::streamsize size)
    {
        if (Mode() == 2) file.write(data, size);
    }
    void Flush()
    {
        if (Mode() == 2) file.flush();
    }
};

inline int ScrollLimit(int count) noexcept { return (std::max)(0, count - 1); }

// Copy only the visible lines while locked. The renderer can then call
// font code without holding the logger lock or taking dangling pointers.
template<class Lines>
int ReadLines(const Lines& source, Lines& visible, int scroll, int limit)
{
    const int count = static_cast<int>(source.size());
    const int end = count - (std::clamp)(scroll, 0, ScrollLimit(count));
    const int begin = end - (std::clamp)(limit, 0, end);
    visible.assign(source.begin() + begin, source.begin() + end);
    return count;
}
}

#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <deque>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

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

// Lines kept in memory while nothing goes to disk, for the report of a fatal error. The first ones name
// the build, the machine and the settings, so they are kept apart from the rolling rest.
class RecentLines
{
public:
    static constexpr std::size_t firstLimit = 400, lastLimit = 1600;

private:
    std::vector<std::string> first;
    std::deque<std::string> last;
    std::size_t omitted{};

public:
    bool Empty() const noexcept { return first.empty(); }

    void Add(std::string line)
    {
        if (first.size() < firstLimit)
        {
            first.push_back(std::move(line));
            return;
        }
        if (last.size() == lastLimit)
        {
            last.pop_front();
            ++omitted;
        }
        last.push_back(std::move(line));
    }

    void Clear()
    {
        first.clear();
        last.clear();
        omitted = 0;
    }

    template<class Write>
    void Drain(Write write)
    {
        for (const auto& line : first) write(line);
        if (omitted) write("\n... " + std::to_string(omitted) + " older lines omitted ...");
        for (const auto& line : last) write(line);
        Clear();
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

#pragma once
// Lead 470: timers for first-use work and a report of every gap over 0.1 s between presents.
// It measures only; no caller's behaviour depends on it.
// Authors: Claude Sonnet 5.6 (claude-sonnet-5-6); Claude Opus 5.6 (claude-opus-5-6), play state and totals.

#include <optional>

namespace r5_timing
{
// Main thread, start of each engine frame.
void frame(unsigned deviceFrame) noexcept;
// Main thread, after each swapchain present. level: a level is loaded; precache: its warm-up frames
// left. Play starts at the first present with a level and no warm-up, and ends with the level.
void presented(unsigned deviceFrame, bool level, unsigned precache) noexcept;
// Lead 483 B: the loading screen was taken down in this frame. The freeze limits count from the
// present that ends it.
void loadingScreenStopped(unsigned deviceFrame) noexcept;
// Read on slow frames only: video memory in use and its budget, in bytes.
using VideoMemory = bool (*)(unsigned long long& used, unsigned long long& budget);
void setVideoMemory(VideoMemory read) noexcept;
// log.cpp: ticks() before taking the log lock, logWritten() after the flush. Writes no log line.
long long ticks() noexcept;
void logWritten(long long start) noexcept;

enum class Kind
{
    Cause, // work that can be named as the cause of a slow frame
    Phase  // where in the frame the time went; never a cause by itself
};

// Inclusive time of one scope. Scopes of 5 ms or more are logged on their own line.
class Span
{
public:
    Span(const char* category, const char* detail = nullptr, Kind kind = Kind::Cause) noexcept;
    ~Span();
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;
    double stop() noexcept; // ms; later calls and the destructor do nothing
private:
    const char* category_;
    char detail_[160];
    long long start_;
    Kind kind_;
    bool open_;
};

// Consecutive phases of one function: next() ends the running one and starts the named one.
class Steps
{
public:
    explicit Steps(const char* first) noexcept { next(first); }
    void next(const char* category) noexcept
    {
        span_.reset();
        span_.emplace(category, nullptr, Kind::Phase);
    }

private:
    std::optional<Span> span_;
};

// State of the run for the compile and pipeline lines.
struct State
{
    unsigned frame;
    unsigned thread;
    int main;  // 1 on the thread that calls frame()
    int play;  // 0 not in play, 1 first 5 s of play, 2 later
};
State state() noexcept;
// One shader request: found in the built-in file, or compiled.
void countShader(bool found) noexcept;
// One engine log line, written as it is.
void log(const char* text) noexcept;
} // namespace r5_timing

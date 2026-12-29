#pragma once
// Lead 507: files read once by a few background threads, so that Windows has them in memory before the
// game needs them. The bytes are dropped; the caller reads the file again in its own way.
// The owner hands in finished descriptions. A thread sees only its own copy of one and the reader that
// open() made for that thread. Standard library only; tests/test_read_ahead.cpp.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace read_ahead
{
enum class Added
{
    Yes,
    Known, // this file was handed in before
    Excluded,
    LimitReached, // over the size limit, the first one; it stays unread
    Limit, // over the limit, a later one
    NoThreads, // Windows gave no thread: closed from now on
    Closed
};

struct Totals
{
    unsigned files{}, failed{}, left{}, refused{}, skipped{}; // read, unreadable, not read yet, over the limit, excluded
    std::uint64_t bytes{}, leftBytes{}; // really read, also of files that failed or were interrupted; not read yet
    double ms{}; // from the first file handed in to the last one finished
    bool running{}; // threads exist
};

constexpr std::uint64_t Step = 1 << 20;

// Reads one file. open() gets it ready, step(at, size) returns the bytes it delivered. stopped() is asked
// before each of them, so a stop starts no new disk work. All delivered bytes go to `done`; a short step
// fails the file.
template <class Stopped, class OpenFile, class ReadStep>
bool readSteps(std::uint64_t bytes, const Stopped& stopped, std::uint64_t& done, OpenFile&& open, ReadStep&& step)
{
    if (stopped() || !open())
        return false;
    for (std::uint64_t at = 0; at < bytes;)
    {
        if (stopped())
            return false;
        const std::uint64_t size = std::min(bytes - at, Step);
        const std::int64_t got = step(at, size);
        if (got > 0)
            done += static_cast<std::uint64_t>(got);
        if (got != static_cast<std::int64_t>(size))
            return false;
        at += size;
    }
    return true;
}

// File: copyable, with a member `bytes`. A Reader reads one file, adds what it read to `done` and returns
// whether it read all; it asks the stop token at least once per megabyte, which bounds the wait in stop().
template <class File>
class Queue
{
public:
    using Reader = std::function<bool(const File&, std::stop_token, std::uint64_t& done)>;
    using Open = std::function<Reader()>; // called on each new thread

    using Work = std::function<void(std::stop_token)>;
    using Launch = std::function<std::jthread(Work)>; // throws when there is no thread; replaced in a test

    Queue(unsigned threads, std::uint64_t limit, Open open, Launch launch = [](Work work) { return std::jthread(std::move(work)); })
        : threadCount_(threads), limit_(limit), open_(std::move(open)), launch_(std::move(launch))
    {}
    ~Queue() { close(); }
    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    bool known(const std::string& name) const
    {
        std::scoped_lock guard(lock_);
        return names_.contains(name);
    }

    // Queues a file and starts the threads when there are none. Each name is taken once; one over the limit may come again.
    Added add(const std::string& name, File file)
    {
        std::scoped_lock guard(lock_);
        if (closed_)
            return Added::Closed;
        if (names_.contains(name))
            return Added::Known;
        if (excluded_.contains(name))
        {
            names_.insert(name);
            ++totals_.skipped;
            return Added::Excluded;
        }
        const std::uint64_t bytes = file.bytes;
        const std::uint64_t taken = totals_.bytes + totals_.leftBytes;
        if (bytes > limit_ || taken > limit_ - bytes)
        {
            ++totals_.refused;
            return std::exchange(limitReached_, true) ? Added::Limit : Added::LimitReached;
        }
        names_.insert(name);
        if (!started_)
            first_ = last_ = Clock::now(), started_ = true;
        totals_.leftBytes += bytes;
        waiting_.try_emplace(order_++, name, std::move(file));
        if (!startLocked())
            return Added::NoThreads;
        wake_.notify_one();
        return Added::Yes;
    }

    // A file the owner has read itself: skipped when it is handed in.
    void exclude(const std::string& name)
    {
        std::scoped_lock guard(lock_);
        excluded_.insert(name);
    }

    // Ends the threads and waits for them. A file that was being read stays in the queue and starts again
    // from its beginning. The next add() or resume() goes on. Not from two threads at once. Returns whether
    // there were threads to end.
    bool stop()
    {
        std::vector<std::jthread> ended;
        {
            std::scoped_lock guard(lock_);
            ended.swap(threads_);
        }
        for (std::jthread& thread : ended)
            thread.request_stop();
        for (std::jthread& thread : ended)
            thread.join();
        return !ended.empty();
    }

    // False when Windows gave no thread; the queue is closed then.
    bool resume()
    {
        std::scoped_lock guard(lock_);
        return closed_ || waiting_.empty() || startLocked();
    }

    // Forgets everything, after stop(). The next level hands all its files in again.
    void newLevel()
    {
        std::scoped_lock guard(lock_);
        waiting_.clear();
        names_.clear();
        excluded_.clear();
        totals_ = {};
        limitReached_ = started_ = false;
    }

    // Stops for good.
    void close()
    {
        {
            std::scoped_lock guard(lock_);
            closed_ = true;
        }
        stop();
    }

    Totals totals() const
    {
        std::scoped_lock guard(lock_);
        Totals out = totals_;
        out.left = static_cast<unsigned>(waiting_.size()) + reading_;
        out.running = !threads_.empty();
        out.ms = started_ ? std::chrono::duration<double, std::milli>((out.left ? Clock::now() : last_) - first_).count() : 0.;
        return out;
    }

private:
    using Clock = std::chrono::steady_clock;

    // One thread is enough to go on. Without any, nothing would ever be read: gives up for good.
    bool startLocked()
    {
        if (!threads_.empty())
            return true;
        try
        {
            threads_.reserve(threadCount_); // a thread that exists must not be lost to a failed push_back
            while (threads_.size() < threadCount_)
                threads_.push_back(launch_([this](std::stop_token stop) { run(stop); }));
        }
        catch (...)
        {}
        if (!threads_.empty())
            return true;
        closed_ = true;
        totals_.failed += static_cast<unsigned>(waiting_.size());
        totals_.leftBytes = 0;
        waiting_.clear();
        return false;
    }

    void run(std::stop_token stop)
    {
        Reader read;
        try
        {
            read = open_();
        }
        catch (...)
        {} // out of memory: every file counts as failed
        std::unique_lock guard(lock_);
        while (wake_.wait(guard, stop, [this] { return !waiting_.empty(); }) && !stop.stop_requested())
        {
            auto next = waiting_.extract(waiting_.begin()); // taking and giving back allocates nothing
            const File& file = next.mapped().second;
            ++reading_;
            guard.unlock();
            bool ok = false;
            std::uint64_t done = 0;
            try
            {
                ok = read && read(file, stop, done);
            }
            catch (...)
            {}
            guard.lock();
            --reading_;
            totals_.bytes += done;
            if (!ok && stop.stop_requested())
            {
                waiting_.insert(std::move(next)); // in its old place
                // It will be read twice in part, so the last ones may no longer fit.
                while (!waiting_.empty() && totals_.bytes + totals_.leftBytes > limit_)
                {
                    const auto last = std::prev(waiting_.end());
                    totals_.leftBytes -= last->second.second.bytes;
                    names_.erase(last->second.first);
                    waiting_.erase(last);
                    ++totals_.refused;
                }
                break;
            }
            totals_.leftBytes -= file.bytes;
            ++(ok ? totals_.files : totals_.failed);
            last_ = Clock::now();
        }
    }

    const unsigned threadCount_;
    const std::uint64_t limit_;
    const Open open_;
    const Launch launch_;
    mutable std::mutex lock_;
    std::condition_variable_any wake_;
    std::map<std::uint64_t, std::pair<std::string, File>> waiting_; // name and file, in the order they came
    std::unordered_set<std::string> names_, excluded_;
    std::vector<std::jthread> threads_;
    Totals totals_;
    std::uint64_t order_{};
    unsigned reading_{};
    Clock::time_point first_{}, last_{};
    bool started_{}, closed_{}, limitReached_{};
};
} // namespace read_ahead

// Leads 507 and 519: the queue of the background reading.
// Author: Claude Opus 5.6 (claude-opus-5-6).
#include "mini_test.h"

#include "../ogsr_engine/Include/read_ahead.h"

#include <atomic>
#include <memory>
#include <system_error>

namespace
{
using namespace std::chrono_literals;

struct File
{
    std::string name;
    std::uint64_t bytes{};
};

// A disk the test holds shut: read() waits for open() or for the stop.
struct Disk
{
    std::mutex lock;
    std::vector<std::string> read;
    std::atomic<bool> open{true};
    std::atomic<int> readers{}, inside{};
    std::atomic<std::uint64_t> part{}; // read of a file before the stop

    read_ahead::Queue<File>::Open opener()
    {
        return [this] {
            ++readers;
            return [this](const File& file, std::stop_token stop, std::uint64_t& done) {
                ++inside;
                while (!open && !stop.stop_requested())
                    std::this_thread::sleep_for(1ms);
                --inside;
                if (stop.stop_requested())
                {
                    done += part;
                    return false;
                }
                if (file.name == "bad")
                    return false;
                if (file.name == "throws")
                    throw std::bad_alloc();
                std::scoped_lock guard(lock);
                read.push_back(file.name);
                done += file.bytes;
                return true;
            };
        };
    }
    std::size_t count()
    {
        std::scoped_lock guard(lock);
        return read.size();
    }
};

template <class Done>
bool within(Done&& done)
{
    for (int i = 0; i < 2000; ++i, std::this_thread::sleep_for(1ms))
        if (done())
            return true;
    return false;
}
} // namespace

TEST(ReadAhead, EachFileOnceAndLaterOnesToo)
{
    Disk disk;
    read_ahead::Queue<File> queue(2, 1000, disk.opener());
    CHECK(!queue.totals().running);
    CHECK(queue.add("a", {"a", 10}) == read_ahead::Added::Yes);
    CHECK(queue.add("a", {"a", 10}) == read_ahead::Added::Known);
    CHECK(queue.known("a") && !queue.known("b"));
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.add("b", {"b", 5}) == read_ahead::Added::Yes); // the threads wait for more
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().files == 2u && queue.totals().bytes == 15u && queue.totals().leftBytes == 0u);
    CHECK(disk.count() == 2u && within([&] { return disk.readers == 2; }));
}

TEST(ReadAhead, ExcludedFilesAreNotRead)
{
    Disk disk;
    read_ahead::Queue<File> queue(1, 1000, disk.opener());
    queue.exclude("level");
    CHECK(!queue.known("level"));
    CHECK(queue.add("level", {"level", 1}) == read_ahead::Added::Excluded);
    CHECK(queue.add("level", {"level", 1}) == read_ahead::Added::Known);
    CHECK(!queue.totals().running && queue.totals().left == 0u && queue.totals().skipped == 1u);
}

TEST(ReadAhead, LimitIsReportedOnceAndRenewed)
{
    Disk disk;
    read_ahead::Queue<File> queue(1, 100, disk.opener());
    CHECK(queue.add("a", {"a", 60}) == read_ahead::Added::Yes);
    CHECK(queue.add("b", {"b", 41}) == read_ahead::Added::LimitReached);
    CHECK(queue.add("c", {"c", ~std::uint64_t{0}}) == read_ahead::Added::Limit);
    CHECK(queue.add("d", {"d", 40}) == read_ahead::Added::Yes);
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().refused == 2u && queue.totals().bytes == 100u);
    queue.newLevel();
    CHECK(queue.add("b", {"b", 41}) == read_ahead::Added::Yes); // a refused file may come back
    CHECK(queue.add("e", {"e", 60}) == read_ahead::Added::LimitReached);
}

TEST(ReadAhead, ANewLevelReadsTheFilesAgain)
{
    Disk disk;
    read_ahead::Queue<File> queue(1, 100, disk.opener());
    queue.exclude("level");
    queue.add("level", {"level", 1});
    queue.add("model", {"model", 10});
    CHECK(within([&] { return queue.totals().left == 0; }));
    queue.stop();
    queue.newLevel();
    const read_ahead::Totals fresh = queue.totals();
    CHECK(fresh.files == 0u && fresh.skipped == 0u && fresh.bytes == 0u && fresh.ms == 0.);
    CHECK(queue.add("level", {"level", 1}) == read_ahead::Added::Yes);
    CHECK(queue.add("model", {"model", 10}) == read_ahead::Added::Yes);
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().files == 2u && queue.totals().bytes == 11u && disk.count() == 3u);
}

// Astra's case for 3f6: an unload while files wait, then a level that names only those and files its loader read.
TEST(ReadAhead, FilesLeftAtAnUnloadAreReadForTheNextLevel)
{
    Disk disk;
    disk.open = false;
    read_ahead::Queue<File> queue(2, 100, disk.opener());
    for (const char* name : {"a", "b", "c"})
        queue.add(name, {name, 33});
    queue.stop();
    queue.newLevel();
    CHECK(queue.totals().left == 0u && queue.totals().leftBytes == 0u);
    queue.exclude("level");
    disk.open = true;
    CHECK(queue.add("level", {"level", 1}) == read_ahead::Added::Excluded);
    for (const char* name : {"a", "b", "c"})
        CHECK(queue.add(name, {name, 33}) == read_ahead::Added::Yes);
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().files == 3u && queue.totals().skipped == 1u);
}

TEST(ReadAhead, InterruptedReadsCountForTheLimit)
{
    Disk disk;
    disk.open = false;
    disk.part = 15;
    read_ahead::Queue<File> queue(1, 50, disk.opener());
    for (const char* name : {"a", "b", "c"})
        queue.add(name, {name, 16});
    CHECK(within([&] { return disk.inside == 1; }));
    queue.stop(); // 15 of a read, and 48 to go: c no longer fits
    read_ahead::Totals t = queue.totals();
    CHECK(t.bytes == 15u && t.left == 2u && t.leftBytes == 32u && t.refused == 1u);
    CHECK(!queue.known("c"));
    disk.open = true;
    CHECK(queue.resume());
    CHECK(within([&] { return queue.totals().left == 0; }));
    t = queue.totals();
    CHECK(t.files == 2u && t.bytes == 47u); // never more than 50
    CHECK(queue.add("c", {"c", 16}) == read_ahead::Added::LimitReached);
}

// Astra's two cases for 3f7.
TEST(ReadAhead, AStopBeforeTheFirstReadOpensNothing)
{
    std::atomic<int> waiting{}, opened{}, steps{};
    read_ahead::Queue<File> queue(1, 100, [&] {
        return [&](const File& file, std::stop_token stop, std::uint64_t& done) {
            ++waiting;
            while (!stop.stop_requested()) // the delay of the private fault build
                std::this_thread::sleep_for(1ms);
            return read_ahead::readSteps(file.bytes, [&] { return stop.stop_requested(); }, done, [&] { ++opened; return true; },
                [&](std::uint64_t, std::uint64_t size) { ++steps; return static_cast<std::int64_t>(size); });
        };
    });
    queue.add("a", {"a", 10});
    CHECK(within([&] { return waiting == 1; }));
    queue.stop();
    CHECK(opened == 0 && steps == 0 && queue.totals().left == 1u && queue.totals().bytes == 0u);
}

TEST(ReadAhead, AShortStepCountsAndFailsTheFile)
{
    constexpr std::uint64_t MB = read_ahead::Step;
    const auto never = [] { return false; };
    const auto ready = [] { return true; };
    std::uint64_t done = 0;
    CHECK(read_ahead::readSteps(2 * MB + 5, never, done, ready, [](std::uint64_t, std::uint64_t size) { return static_cast<std::int64_t>(size); }));
    CHECK(done == 2 * MB + 5);
    done = 0;
    CHECK(!read_ahead::readSteps(MB, never, done, ready, [](std::uint64_t, std::uint64_t) { return std::int64_t{-1}; }) && done == 0u);
    CHECK(!read_ahead::readSteps(MB, never, done, [] { return false; }, [](std::uint64_t, std::uint64_t) { return std::int64_t{1}; }) && done == 0u);

    // A quarter of the file arrives; the next file may only use what is left of the limit.
    read_ahead::Queue<File> queue(1, MB, [&] {
        return [&](const File& file, std::stop_token, std::uint64_t& read) {
            return read_ahead::readSteps(file.bytes, never, read, ready,
                [&](std::uint64_t, std::uint64_t size) { return static_cast<std::int64_t>(file.name == "short" ? size / 4 : size); });
        };
    });
    queue.add("short", {"short", MB});
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().failed == 1u && queue.totals().bytes == MB / 4);
    CHECK(queue.add("over", {"over", MB / 4 * 3 + 1}) == read_ahead::Added::LimitReached);
    CHECK(queue.add("fits", {"fits", MB / 4 * 3}) == read_ahead::Added::Yes);
}

TEST(ReadAhead, OneThreadIsEnoughAndNoneClosesTheQueue)
{
    using Queue = read_ahead::Queue<File>;
    Disk disk;
    int allowed = 1;
    const Queue::Launch launch = [&allowed](Queue::Work work) {
        if (allowed-- <= 0)
            throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        return std::jthread(std::move(work));
    };
    Queue one(2, 100, disk.opener(), launch);
    CHECK(one.add("a", {"a", 1}) == read_ahead::Added::Yes);
    CHECK(within([&] { return one.totals().left == 0; }));
    CHECK(one.totals().files == 1u && disk.readers == 1);

    Queue none(2, 100, disk.opener(), launch);
    CHECK(none.add("a", {"a", 1}) == read_ahead::Added::NoThreads);
    CHECK(none.add("b", {"b", 1}) == read_ahead::Added::Closed);
    CHECK(none.totals().left == 0u && none.totals().leftBytes == 0u && none.totals().failed == 1u);

    // The same after a restart of the renderer.
    allowed = 1;
    disk.open = false;
    Queue later(1, 100, disk.opener(), launch);
    later.add("a", {"a", 1});
    later.stop();
    CHECK(!later.resume());
    CHECK(later.totals().left == 0u && later.totals().failed == 1u);
}

TEST(ReadAhead, StopWaitsAndKeepsWhatIsLeft)
{
    Disk disk;
    disk.open = false;
    read_ahead::Queue<File> queue(2, 1000, disk.opener());
    for (const char* name : {"a", "b", "c", "d"})
        queue.add(name, {name, 1});
    CHECK(within([&] { return disk.inside == 2; }));
    CHECK(queue.stop());
    CHECK(disk.inside == 0 && !queue.totals().running);
    CHECK(queue.totals().left == 4u && queue.totals().files == 0u && queue.totals().failed == 0u);
    CHECK(!queue.stop()); // nothing to end
    disk.open = true;
    queue.resume();
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().files == 4u && queue.totals().leftBytes == 0u && disk.count() == 4u);
}

TEST(ReadAhead, FailuresDoNotStopTheRest)
{
    Disk disk;
    read_ahead::Queue<File> queue(1, 1000, disk.opener());
    for (const char* name : {"bad", "throws", "good"})
        queue.add(name, {name, 1});
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().failed == 2u && queue.totals().files == 1u);
}

TEST(ReadAhead, AReaderThatCannotStartFailsItsFiles)
{
    read_ahead::Queue<File> queue(2, 1000, []() -> read_ahead::Queue<File>::Reader { throw std::bad_alloc(); });
    queue.add("a", {"a", 1});
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().failed == 1u);
}

TEST(ReadAhead, ClosedForGood)
{
    Disk disk;
    disk.open = false;
    auto queue = std::make_unique<read_ahead::Queue<File>>(2, 1000, disk.opener());
    queue->add("a", {"a", 1});
    queue->close();
    CHECK(queue->add("b", {"b", 1}) == read_ahead::Added::Closed);
    queue->resume();
    CHECK(!queue->totals().running && queue->totals().left == 1u);
    queue.reset();
    // The destructor alone ends the threads as well.
    queue = std::make_unique<read_ahead::Queue<File>>(2, 1000, disk.opener());
    queue->add("a", {"a", 1});
    queue.reset();
    CHECK(disk.inside == 0);
}

TEST(ReadAhead, ManyThreadsHandIn)
{
    Disk disk;
    read_ahead::Queue<File> queue(2, 1u << 20, disk.opener());
    {
        std::vector<std::jthread> hands;
        for (int t = 0; t < 8; ++t)
            hands.emplace_back([&] {
                for (int i = 0; i < 200; ++i)
                    queue.add(std::to_string(i), {std::to_string(i), 1});
            });
    }
    CHECK(within([&] { return queue.totals().left == 0; }));
    CHECK(queue.totals().files == 200u && disk.count() == 200u);
}

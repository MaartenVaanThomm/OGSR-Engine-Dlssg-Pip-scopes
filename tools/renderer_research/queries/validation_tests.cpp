#include "timestamp_collector.h"
#include <iostream>
#include <type_traits>
using namespace timestamp11;

static_assert(!std::is_copy_constructible_v<Collector>);
static_assert(!std::is_copy_assignable_v<Collector>);

int main() {
    Sample sample{{1, View::Main, 2}, 1000, {0, 0, 1, 2, 3, 3, 4, 4}};
    auto check = [](bool condition, const char* message) {
        if (!condition) std::cerr << message << '\n';
        return condition;
    };
    bool ok = check(validate(sample, false) == Result::Ready, "allowed equal boundaries rejected");
    for (size_t i = 1; i < sample.ticks.size(); ++i) {
        auto invalid = sample;
        invalid.ticks[i] = invalid.ticks[i - 1] - 1;
        // Avoid unsigned underflow at the first edge.
        if (sample.ticks[i - 1] == 0) {
            for (auto& tick : invalid.ticks) tick += 10;
            invalid.ticks[i] = invalid.ticks[i - 1] - 1;
        }
        ok &= check(validate(invalid, false) == Result::Invalid, "inversion accepted");
    }
    for (size_t i : {1u, 2u, 3u, 5u}) {
        auto invalid = sample;
        invalid.ticks[i + 1] = invalid.ticks[i];
        ok &= check(validate(invalid, false) == Result::Invalid, "zero span accepted");
    }
    auto invalid = sample;
    invalid.frequency = 0;
    ok &= check(validate(invalid, false) == Result::Invalid, "zero frequency accepted");
    invalid = sample;
    invalid.key.view = static_cast<View>(99);
    ok &= check(validate(invalid, false) == Result::Invalid, "invalid view accepted");
    ok &= check(validate(sample, true) == Result::Disjoint, "disjoint accepted");
    sample.key.view = View::Pip;
    ok &= check(validate(sample, false) == Result::Ready, "pip view rejected");
    FrameSample frame{};
    frame.count = 2;
    frame.views[0] = sample;
    frame.views[1] = sample;
    frame.views[1].key.view = View::Main;
    frame.views[1].key.invocation = 99;
    for (auto& tick : frame.views[1].ticks) tick += 4;
    ok &= check(validate(frame, false) == Result::Ready, "valid pair rejected");
    auto bad = frame;
    bad.views[1].key.frame++;
    ok &= check(validate(bad, false) == Result::Invalid, "different frames accepted");
    bad = frame; bad.views[1].key.view = bad.views[0].key.view;
    ok &= check(validate(bad, false) == Result::Invalid, "duplicate views accepted");
    bad = frame; bad.views[1].ticks[0] = frame.views[0].ticks[7] - 1;
    ok &= check(validate(bad, false) == Result::Invalid, "cross-view inversion accepted");
    bad = frame; bad.views[1].frequency++;
    ok &= check(validate(bad, false) == Result::Invalid, "different frequencies accepted");
    bad = frame; bad.count = 3;
    ok &= check(validate(bad, false) == Result::Invalid, "invalid count accepted");
    ok &= check(validate(frame, true) == Result::Disjoint, "paired disjoint accepted");
    return ok ? 0 : 1;
}

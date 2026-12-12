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
    return ok ? 0 : 1;
}

#include "fence_wait.h"
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <vector>

struct Fake {
    HRESULT signal_result = S_OK, event_result = S_OK, reason = S_OK;
    DWORD wait_result = WAIT_OBJECT_0;
    std::vector<UINT64> values{0, 0};
    size_t index = 0;
    int signals = 0, registrations = 0, waits = 0, reasons = 0;
    HRESULT signal(UINT64 value) { ++signals; if (value != 5) std::abort(); return signal_result; }
    UINT64 completed() { auto i = index++; return values[i < values.size() ? i : values.size() - 1]; }
    HRESULT register_event(UINT64 value) { ++registrations; if (value != 5) std::abort(); return event_result; }
    DWORD wait() { ++waits; return wait_result; }
    HRESULT removal_reason() { ++reasons; return reason; }
};

static void check(bool condition) { if (!condition) throw std::runtime_error("test assertion failed"); }
struct Cleanup { ~Cleanup() { std::fprintf(stderr, "CLEANUP_RAN\n"); } };

static Fake scenario(const char *name) {
    Fake f;
    if (!std::strcmp(name, "signal")) f.signal_result = E_FAIL;
    else if (!std::strcmp(name, "event")) f.event_result = E_FAIL;
    else if (!std::strcmp(name, "timeout")) f.wait_result = WAIT_TIMEOUT;
    else if (!std::strcmp(name, "wait_failed")) f.wait_result = WAIT_FAILED;
    else if (!std::strcmp(name, "sentinel")) f.values = {0, UINT64_MAX};
    else if (!std::strcmp(name, "reason")) f.reason = DXGI_ERROR_DEVICE_REMOVED;
    else if (!std::strcmp(name, "wait_incomplete")) f.values = {0, 0};
    else if (!std::strcmp(name, "reason_complete")) { f.values = {5, 5}; f.reason = DXGI_ERROR_DEVICE_REMOVED; }
    else throw std::runtime_error("unknown scenario");
    return f;
}

int main(int argc, char **argv) {
    try {
        if (argc == 2) {
            auto f = scenario(argv[1]);
            Cleanup cleanup;
            try { native12::retire_impl(f, 5); }
            catch (const std::runtime_error &e) {
                std::fprintf(stderr, "EXCEPTION: %s\n", e.what());
                return 2;
            }
            return 0;
        }
        Fake immediate; immediate.values = {5, 5};
        native12::retire_impl(immediate, 5);
        check(immediate.signals == 1 && immediate.registrations == 0 && immediate.waits == 0 && immediate.reasons == 1);
        Fake waited; waited.values = {0, 5};
        native12::retire_impl(waited, 5);
        check(waited.signals == 1 && waited.registrations == 1 && waited.waits == 1 && waited.reasons == 1);
        // A failure can race with completion: cleanup is safe, but the operation still fails.
        for (const char *name : {"signal", "event", "timeout", "wait_failed"}) {
            auto f = scenario(name);
            f.values = {0, 5};
            if (!std::strcmp(name, "signal")) f.values = {5};
            bool threw = false;
            try { native12::retire_impl(f, 5); } catch (const std::runtime_error &) { threw = true; }
            check(threw && f.signals == 1 && f.reasons == 1);
            check(f.registrations == (std::strcmp(name, "signal") != 0));
            check(f.waits == (std::strcmp(name, "signal") != 0 && std::strcmp(name, "event") != 0));
        }
        return 0;
    } catch (const std::exception &e) { std::fprintf(stderr, "TEST FAILURE: %s\n", e.what()); return 3; }
}

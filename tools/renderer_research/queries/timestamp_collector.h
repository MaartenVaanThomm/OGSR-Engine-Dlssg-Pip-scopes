#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <vector>

namespace timestamp11 {
using Microsoft::WRL::ComPtr;
enum class View { Main, Pip };
struct Key { uint64_t frame; View view; uint64_t invocation; };
enum class Marker : unsigned { RenderStart, GbufferBegin, GbufferEnd, LightsBegin, LightsEnd, CombineBegin, CombineEnd, RenderEnd, Count };
struct Sample { Key key{}; uint64_t frequency = 0; std::array<uint64_t, 8> ticks{}; std::array<uint64_t, 7> gap{}; std::array<uint64_t, 6> sun{}; bool hasGap = false, hasSun = false; };
struct FrameSample { std::array<Sample, 2> views{}; unsigned count = 0; };
enum class Result { Ready, Pending, Dropped, Disjoint, Invalid, Error, Misuse };

Result validate(const Sample& sample, bool disjoint);
Result validate(const FrameSample& sample, bool disjoint);

// Owns fixed query objects; all calls must be serialized on the immediate-context thread.
class Collector {
public:
    Collector() = default;
    Collector(const Collector&) = delete;
    Collector& operator=(const Collector&) = delete;
    // Detailed mode preallocates seven additional timestamps per view. Call
    // markGap(0..6), in order, between GbufferEnd and LightsBegin for each view.
    HRESULT initialize(ID3D11Device* device, ID3D11DeviceContext* context, size_t capacity, bool detailed = false, bool sun = false);
    Result begin(Key key);
    Result beginFrame(Key first, const Key* second);
    Result pollFrame(FrameSample& sample, HRESULT& error);
    Result cancelFrame();
    Result mark(Marker marker);
    Result markGap(unsigned index);
    Result markSun(unsigned index);
    Result poll(Sample& sample, HRESULT& error);
    uint64_t dropped() const { return dropped_; }
private:
    enum class State { Free, Recording, Pending, Cancelled, Quarantined };
    struct Slot { ComPtr<ID3D11Query> disjoint; std::array<ComPtr<ID3D11Query>, 42> stamps; std::array<Key, 2> keys{}; unsigned count = 0; State state = State::Free; unsigned next = 0; };
    Result pollImpl(FrameSample& sample, HRESULT& error, bool single);
    ComPtr<ID3D11DeviceContext> context_;
    std::vector<Slot> slots_;
    size_t cursor_ = 0;
    size_t active_ = static_cast<size_t>(-1);
    uint64_t dropped_ = 0;
    bool detailed_ = false, sun_ = false;
};
}

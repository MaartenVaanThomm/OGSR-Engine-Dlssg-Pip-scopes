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
struct Sample { Key key{}; uint64_t frequency = 0; std::array<uint64_t, 8> ticks{}; };
enum class Result { Ready, Pending, Dropped, Disjoint, Invalid, Error, Misuse };

Result validate(const Sample& sample, bool disjoint);

// Owns fixed query objects; all calls must be serialized on the immediate-context thread.
class Collector {
public:
    Collector() = default;
    Collector(const Collector&) = delete;
    Collector& operator=(const Collector&) = delete;
    HRESULT initialize(ID3D11Device* device, ID3D11DeviceContext* context, size_t capacity);
    Result begin(Key key);
    Result mark(Marker marker);
    Result poll(Sample& sample, HRESULT& error);
    uint64_t dropped() const { return dropped_; }
private:
    enum class State { Free, Recording, Pending, Quarantined };
    struct Slot { ComPtr<ID3D11Query> disjoint; std::array<ComPtr<ID3D11Query>, 8> stamps; Key key{}; State state = State::Free; unsigned next = 0; };
    ComPtr<ID3D11DeviceContext> context_;
    std::vector<Slot> slots_;
    size_t cursor_ = 0;
    size_t active_ = static_cast<size_t>(-1);
    uint64_t dropped_ = 0;
};
}

#include "timestamp_collector.h"
#include <limits>

namespace timestamp11 {
Result validate(const Sample& sample, bool disjoint) {
    if (disjoint) return Result::Disjoint;
    if (!sample.frequency || (sample.key.view != View::Main && sample.key.view != View::Pip)) return Result::Invalid;
    for (size_t i = 1; i < sample.ticks.size(); ++i) {
        if (sample.ticks[i] < sample.ticks[i - 1]) return Result::Invalid;
    }
    if (sample.hasGap) {
        uint64_t previous = sample.ticks[2];
        for (uint64_t tick : sample.gap) {
            if (tick < previous) return Result::Invalid;
            previous = tick;
        }
        if (previous > sample.ticks[3]) return Result::Invalid;
    }
    if (sample.hasSun) {
        if (!sample.hasGap) return Result::Invalid;
        uint64_t previous = sample.gap[4];
        for (uint64_t tick : sample.sun) {
            if (tick < previous) return Result::Invalid;
            previous = tick;
        }
        if (previous > sample.gap[5]) return Result::Invalid;
    }
    // Gbuffer, gap, lights, and combine must each have positive duration.
    for (size_t start : {1u, 2u, 3u, 5u}) {
        if (sample.ticks[start] == sample.ticks[start + 1]) return Result::Invalid;
    }
    return Result::Ready;
}
Result validate(const FrameSample& sample, bool disjoint) {
    if (disjoint) return Result::Disjoint;
    if (sample.count < 1 || sample.count > 2) return Result::Invalid;
    for (unsigned i = 0; i < sample.count; ++i) {
        if (validate(sample.views[i], false) != Result::Ready) return Result::Invalid;
        if (i && (sample.views[i].key.frame != sample.views[0].key.frame ||
                  sample.views[i].key.view == sample.views[0].key.view ||
                  sample.views[i].frequency != sample.views[0].frequency ||
                  sample.views[i].ticks[0] < sample.views[0].ticks[7])) return Result::Invalid;
    }
    return Result::Ready;
}
HRESULT Collector::initialize(ID3D11Device* device, ID3D11DeviceContext* context, size_t capacity, bool detailed, bool sun) {
    if ((sun && !detailed) || !device || !context || !capacity || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !slots_.empty()) return E_INVALIDARG;
    ComPtr<ID3D11Device> owner; context->GetDevice(&owner);
    if (owner.Get() != device) return E_INVALIDARG;
    std::vector<Slot> slots(capacity);
    D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
    for (auto& slot : slots) {
        HRESULT hr = device->CreateQuery(&desc, &slot.disjoint);
        if (FAILED(hr)) return hr;
        desc.Query = D3D11_QUERY_TIMESTAMP;
        for (unsigned i = 0; i < (sun ? 42u : detailed ? 30u : 16u); ++i) { hr = device->CreateQuery(&desc, &slot.stamps[i]); if (FAILED(hr)) return hr; }
        desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    }
    context_ = context; slots_ = std::move(slots); detailed_ = detailed; sun_ = sun; return S_OK;
}
Result Collector::begin(Key key) { return beginFrame(key, nullptr); }
Result Collector::beginFrame(Key first, const Key* second) {
    if (!context_ || active_ != static_cast<size_t>(-1)) return Result::Misuse;
    if ((first.view != View::Main && first.view != View::Pip) ||
        (second && (second->frame != first.frame || second->view == first.view ||
                    (second->view != View::Main && second->view != View::Pip)))) return Result::Invalid;
    for (size_t i = 0; i < slots_.size(); ++i) {
        size_t index = (cursor_ + i) % slots_.size(); auto& slot = slots_[index];
        if (slot.state != State::Free) continue;
        cursor_ = (index + 1) % slots_.size(); active_ = index;
        slot.keys[0] = first; if (second) slot.keys[1] = *second;
        slot.count = second ? 2 : 1; slot.next = 0; slot.state = State::Recording;
        context_->Begin(slot.disjoint.Get()); return Result::Ready;
    }
    ++dropped_; return Result::Dropped;
}
Result Collector::mark(Marker marker) {
    if (active_ == static_cast<size_t>(-1)) return Result::Misuse;
    auto& slot = slots_[active_];
    const unsigned perView = sun_ ? 21u : detailed_ ? 15u : 8u;
    const unsigned offset = slot.next % perView;
    const unsigned afterGap = sun_ ? 16u : 10u;
    if (slot.next >= slot.count * perView || (detailed_ && offset >= 3 && offset < afterGap) ||
        static_cast<unsigned>(marker) != (detailed_ && offset >= afterGap ? offset - (sun_ ? 13u : 7u) : offset)) return Result::Misuse;
    context_->End(slot.stamps[slot.next++].Get());
    if (slot.next == slot.count * perView) { context_->End(slot.disjoint.Get()); slot.state = State::Pending; active_ = static_cast<size_t>(-1); }
    return Result::Ready;
}
Result Collector::markGap(unsigned index) {
    if (!detailed_ || active_ == static_cast<size_t>(-1) || index >= 7) return Result::Misuse;
    auto& slot = slots_[active_];
    const unsigned perView = sun_ ? 21u : 15u;
    const unsigned expected = index + 3 + (sun_ && index >= 5 ? 6 : 0);
    if (slot.next >= slot.count * perView || slot.next % perView != expected) return Result::Misuse;
    context_->End(slot.stamps[slot.next++].Get());
    return Result::Ready;
}
Result Collector::markSun(unsigned index) {
    if (!sun_ || active_ == static_cast<size_t>(-1) || index >= 6) return Result::Misuse;
    auto& slot = slots_[active_];
    if (slot.next >= slot.count * 21 || slot.next % 21 != index + 8) return Result::Misuse;
    context_->End(slot.stamps[slot.next++].Get());
    return Result::Ready;
}
Result Collector::cancelFrame() {
    if (active_ == static_cast<size_t>(-1)) return Result::Misuse;
    auto& slot = slots_[active_];
    context_->End(slot.disjoint.Get()); slot.state = State::Cancelled; active_ = static_cast<size_t>(-1);
    return Result::Ready;
}
Result Collector::poll(Sample& sample, HRESULT& error) {
    FrameSample frame{};
    Result result = pollImpl(frame, error, true);
    if (result == Result::Ready) sample = frame.views[0];
    return result;
}
Result Collector::pollFrame(FrameSample& sample, HRESULT& error) { return pollImpl(sample, error, false); }
Result Collector::pollImpl(FrameSample& sample, HRESULT& error, bool single) {
    error = S_OK;
    if (!context_) return Result::Misuse;
    for (auto& slot : slots_) {
        if (slot.state != State::Pending && slot.state != State::Cancelled) continue;
        const bool cancelled = slot.state == State::Cancelled;
        if (!cancelled && single && slot.count != 1) return Result::Misuse;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        HRESULT hr = context_->GetData(slot.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hr == S_FALSE) continue;
        if (FAILED(hr)) { error = hr; slot.state = State::Quarantined; return Result::Error; }
        FrameSample candidate{}; candidate.count = slot.count;
        for (unsigned i = 0; i < slot.count; ++i) { candidate.views[i].key = slot.keys[i]; candidate.views[i].frequency = disjoint.Frequency; candidate.views[i].hasGap = detailed_; candidate.views[i].hasSun = sun_; }
        for (unsigned i = 0; i < slot.next; ++i) {
            const unsigned perView = sun_ ? 21u : detailed_ ? 15u : 8u;
            const unsigned offset = i % perView;
            auto& view = candidate.views[i / perView];
            uint64_t* tick;
            if (sun_ && offset >= 8 && offset < 14) tick = &view.sun[offset - 8];
            else {
                const unsigned base = sun_ && offset >= 14 ? offset - 6 : offset;
                tick = detailed_ && base >= 3 && base < 10 ? &view.gap[base - 3] :
                    &view.ticks[detailed_ && base >= 10 ? base - 7 : base];
            }
            hr = context_->GetData(slot.stamps[i].Get(), tick, sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (hr == S_FALSE) break;
            if (FAILED(hr)) { error = hr; slot.state = State::Quarantined; return Result::Error; }
        }
        if (hr == S_FALSE) continue;
        slot.state = State::Free;
        if (cancelled) continue;
        Result result = validate(candidate, disjoint.Disjoint != FALSE);
        if (result == Result::Ready) sample = candidate;
        return result;
    }
    return Result::Pending;
}
}

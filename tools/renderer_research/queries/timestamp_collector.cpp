#include "timestamp_collector.h"
#include <limits>

namespace timestamp11 {
Result validate(const Sample& sample, bool disjoint) {
    if (disjoint) return Result::Disjoint;
    if (!sample.frequency || (sample.key.view != View::Main && sample.key.view != View::Pip)) return Result::Invalid;
    for (size_t i = 1; i < sample.ticks.size(); ++i) {
        if (sample.ticks[i] < sample.ticks[i - 1]) return Result::Invalid;
    }
    // Gbuffer, gap, lights, and combine must each have positive duration.
    for (size_t start : {1u, 2u, 3u, 5u}) {
        if (sample.ticks[start] == sample.ticks[start + 1]) return Result::Invalid;
    }
    return Result::Ready;
}
HRESULT Collector::initialize(ID3D11Device* device, ID3D11DeviceContext* context, size_t capacity) {
    if (!device || !context || !capacity || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !slots_.empty()) return E_INVALIDARG;
    ComPtr<ID3D11Device> owner; context->GetDevice(&owner);
    if (owner.Get() != device) return E_INVALIDARG;
    std::vector<Slot> slots(capacity);
    D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
    for (auto& slot : slots) {
        HRESULT hr = device->CreateQuery(&desc, &slot.disjoint);
        if (FAILED(hr)) return hr;
        desc.Query = D3D11_QUERY_TIMESTAMP;
        for (auto& stamp : slot.stamps) { hr = device->CreateQuery(&desc, &stamp); if (FAILED(hr)) return hr; }
        desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    }
    context_ = context; slots_ = std::move(slots); return S_OK;
}
Result Collector::begin(Key key) {
    if (!context_ || active_ != static_cast<size_t>(-1)) return Result::Misuse;
    for (size_t i = 0; i < slots_.size(); ++i) {
        size_t index = (cursor_ + i) % slots_.size(); auto& slot = slots_[index];
        if (slot.state != State::Free) continue;
        cursor_ = (index + 1) % slots_.size(); active_ = index;
        slot.key = key; slot.next = 0; slot.state = State::Recording;
        context_->Begin(slot.disjoint.Get()); return Result::Ready;
    }
    ++dropped_; return Result::Dropped;
}
Result Collector::mark(Marker marker) {
    if (active_ == static_cast<size_t>(-1)) return Result::Misuse;
    auto& slot = slots_[active_];
    if (static_cast<unsigned>(marker) != slot.next || slot.next >= slot.stamps.size()) return Result::Misuse;
    context_->End(slot.stamps[slot.next++].Get());
    if (slot.next == slot.stamps.size()) { context_->End(slot.disjoint.Get()); slot.state = State::Pending; active_ = static_cast<size_t>(-1); }
    return Result::Ready;
}
Result Collector::poll(Sample& sample, HRESULT& error) {
    error = S_OK;
    for (auto& slot : slots_) {
        if (slot.state != State::Pending) continue;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        HRESULT hr = context_->GetData(slot.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hr == S_FALSE) continue;
        if (FAILED(hr)) { error = hr; slot.state = State::Quarantined; return Result::Error; }
        Sample candidate{}; candidate.key = slot.key; candidate.frequency = disjoint.Frequency;
        // Even after the disjoint query completes, keep the slot pending until every result is available.
        for (size_t i = 0; i < slot.stamps.size(); ++i) {
            hr = context_->GetData(slot.stamps[i].Get(), &candidate.ticks[i], sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (hr == S_FALSE) break;
            if (FAILED(hr)) { error = hr; slot.state = State::Quarantined; return Result::Error; }
        }
        if (hr == S_FALSE) continue;
        slot.state = State::Free; sample = candidate;
        return validate(candidate, disjoint.Disjoint != FALSE);
    }
    return Result::Pending;
}
}

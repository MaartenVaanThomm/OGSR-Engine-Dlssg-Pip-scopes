#pragma once
#include "format.h"
#include <d3d12.h>
#include <wrl/client.h>

namespace frozen
{
struct Transfers;
// One bind per instance. Keep this object and Transfers alive until the caller's
// fence completes. Throws std::runtime_error for unsupported or invalid input.
struct Pipeline
{
    void bind(Transfers&, const Draw&, ID3D12Resource* psOverride = nullptr, UINT psSlot = 0, LONGLONG* psoTicks = nullptr);
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views, samplers;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> constants;
};
}

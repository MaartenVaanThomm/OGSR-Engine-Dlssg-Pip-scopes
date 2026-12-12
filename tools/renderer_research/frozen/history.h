#pragma once

#include "format.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace frozen {
inline void current_as_history(Draw& draw) {
    auto require = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    require(!draw.vs.code.empty() && SUCCEEDED(D3DReflect(draw.vs.code.data(), draw.vs.code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()))), "cannot reflect vertex shader DXBC");
    D3D11_SHADER_DESC shader{};
    require(SUCCEEDED(reflection->GetDesc(&shader)) && D3D11_SHVER_GET_TYPE(shader.Version) == D3D11_SHVER_VERTEX_SHADER, "invalid vertex shader reflection");
    D3D11_SHADER_INPUT_BIND_DESC binding{}; unsigned int bindings = 0;
    for (UINT i = 0; i < shader.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC candidate{};
        require(SUCCEEDED(reflection->GetResourceBindingDesc(i, &candidate)), "cannot inspect shader binding");
        if (candidate.Name && std::strcmp(candidate.Name, "dynamic_transforms") == 0) { binding = candidate; ++bindings; }
    }
    require(bindings == 1 && binding.Type == D3D_SIT_CBUFFER && binding.BindCount == 1, "unsupported dynamic_transforms binding");
    auto* reflected = reflection->GetConstantBufferByName("dynamic_transforms");
    D3D11_SHADER_BUFFER_DESC bufferDesc{};
    require(reflected && SUCCEEDED(reflected->GetDesc(&bufferDesc)) && bufferDesc.Type == D3D_CT_CBUFFER, "cannot reflect dynamic_transforms constant buffer");
    auto offset = [&](const char* name) {
        auto* variable = reflected->GetVariableByName(name);
        D3D11_SHADER_VARIABLE_DESC desc{}; D3D11_SHADER_TYPE_DESC type{};
        require(variable && SUCCEEDED(variable->GetDesc(&desc)) && (desc.uFlags & D3D_SVF_USED) && desc.Size == 64, "missing, unused, or invalid history matrix");
        auto* matrix = variable->GetType();
        require(matrix && SUCCEEDED(matrix->GetDesc(&type)) && type.Class == D3D_SVC_MATRIX_ROWS && type.Type == D3D_SVT_FLOAT && type.Rows == 4 && type.Columns == 4 && type.Elements == 0, "history matrix must be row-major float4x4");
        require(desc.StartOffset <= bufferDesc.Size && 64 <= bufferDesc.Size - desc.StartOffset, "matrix outside reflected constant buffer");
        return desc.StartOffset;
    };
    const UINT current = offset("m_WVP"), previous = offset("m_WVP_old");
    require(current < previous ? previous - current >= 64 : current - previous >= 64, "history matrices overlap");
    Constant* constant = nullptr;
    for (auto& candidate : draw.vs.constants) if (candidate.slot == binding.BindPoint) {
        require(!constant, "duplicate VS constant buffer slot"); constant = &candidate;
    }
    require(constant && constant->data.size() >= bufferDesc.Size && current <= constant->data.size() && 64 <= constant->data.size() - current && previous <= constant->data.size() && 64 <= constant->data.size() - previous, "missing or truncated VS constant buffer");
    auto* data = constant->data.data();
    require(std::memcmp(data + current, data + previous, 64) != 0, "history matrices are already identical");
    std::memcpy(data + previous, data + current, 64);
    std::cout << "current-as-history applied: VS slot " << binding.BindPoint << ", m_WVP offset " << current << ", m_WVP_old offset " << previous << '\n';
}
}

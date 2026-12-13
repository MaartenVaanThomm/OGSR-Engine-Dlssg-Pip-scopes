#pragma once

// r5_native_shader.h — DXBC SM5.0 shader reflection for the R5 native backend.
//
// Standalone backend-local unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. No GPU or device work: D3DReflect decodes the
// bytecode on the CPU. No exceptions escape.
//
// A reflected shader lists every bound resource in reflection order:
// constant buffers, shader-resource views and samplers. The R5 backend
// accepts only the fixed-function-friendly subset below, so the N1 PSO
// cache can key pipelines by exact bindings:
//
// * 14 constant-buffer slots, 128 SRV slots, 16 sampler slots per stage.
// * SRVs must be Texture2D, Texture3D or TextureCube.
// * Constant-buffer sizes must be non-zero multiples of 16 bytes.
// * No typed/structured buffers, UAVs or other resource classes.
// * No two bindings may claim the same register, and no name may repeat.
//
// Failure model: bad pointers, empty input and stage mismatches report
// E_INVALIDARG. Bytes D3DReflect cannot decode report E_FAIL. A shader
// model other than SM5.0, a stage outside VS/PS/GS/HS/DS, or a binding
// the backend cannot represent, reports
// HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED). validateBindings reports
// E_INVALIDARG for any mismatch between the reflected set and the
// caller-provided set. Failed reflectShader calls always clear `out`
// first, so callers never see partial results. validateBindings performs
// no dynamic allocation: it is safe on PSO cache hits.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace r5::native
{
// Shader stages, matching the D3D11_SHVER version-type encoding
// (D3D11_SHVER_GET_TYPE): 0 pixel, 1 vertex, 2 geometry, 3 hull,
// 4 domain. Compute (5) is not accepted.
enum class ShaderStage : UINT
{
    Pixel = 0,
    Vertex = 1,
    Geometry = 2,
    Hull = 3,
    Domain = 4,
};

// Per-stage binding caps enforced by reflectShader.
inline constexpr UINT kMaxCBuffersPerStage = 14;
inline constexpr UINT kMaxSrvsPerStage = 128;
inline constexpr UINT kMaxSamplersPerStage = 16;
inline constexpr UINT kMaxTotalBindingsPerStage =
    kMaxCBuffersPerStage + kMaxSrvsPerStage + kMaxSamplersPerStage;
// Largest constant buffer the backend accepts: 4096 sixteen-byte rows.
inline constexpr UINT kMaxCBufferBytes = 65536;

// One bound resource, in reflection order. `type` is a
// D3D_SHADER_INPUT_TYPE value (0 cbuffer, 2 texture, 3 sampler),
// `dimension` a D3D_SRV_DIMENSION value (0 except for textures),
// `bytes` the constant-buffer size (0 except for cbuffers).
struct ShaderBinding
{
    std::string name;
    UINT type = 0;
    UINT slot = 0;
    UINT count = 0;
    UINT dimension = 0;
    UINT bytes = 0;
};

struct ShaderInfo
{
    UINT stage = 0;
    std::vector<ShaderBinding> bindings;
};

namespace detail
{
// True when [slot, slot + count) fits inside a register file of capacity.
inline bool fits(UINT slot, UINT count, UINT capacity) noexcept
{
    return count > 0 && slot < capacity && count <= capacity - slot;
}

// True when two half-open register ranges share a register.
inline bool overlaps(UINT aSlot, UINT aCount, UINT bSlot, UINT bCount) noexcept
{
    const UINT aEnd = aSlot + aCount;
    const UINT bEnd = bSlot + bCount;
    return aSlot < bEnd && bSlot < aEnd;
}

// Backend-supported SRV shapes: Texture2D, Texture3D, TextureCube.
inline bool supportedSrvDimension(UINT dimension) noexcept
{
    return dimension == D3D_SRV_DIMENSION_TEXTURE2D ||
           dimension == D3D_SRV_DIMENSION_TEXTURE3D ||
           dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
}

// Rejects duplicate names and register overlaps against `bindings`.
// Also rejects empty names and zero counts.
inline HRESULT checkBinding(const std::vector<ShaderBinding>& bindings,
                            const ShaderBinding& candidate) noexcept
{
    if (candidate.name.empty() || candidate.count == 0)
        return E_INVALIDARG;
    for (const ShaderBinding& prior : bindings)
    {
        if (prior.name == candidate.name)
            return E_FAIL;
        if (prior.type == candidate.type &&
            overlaps(prior.slot, prior.count, candidate.slot, candidate.count))
            return E_FAIL;
    }
    return S_OK;
}
} // namespace detail

// Decodes DXBC SM5.0 bytecode and validates the bindings against the
// R5 backend rules. `expectedStage` is a ShaderStage value; the
// reflected stage must equal it. On success `out` holds the stage and
// every binding in reflection order.
inline HRESULT reflectShader(const void* code, size_t size, UINT expectedStage, ShaderInfo& out) noexcept
{
    try
    {
        out = ShaderInfo{};
        ShaderInfo info;
        if (code == nullptr || size == 0 || size > UINT32_MAX)
            return E_INVALIDARG;
        if (expectedStage > static_cast<UINT>(ShaderStage::Domain))
            return E_INVALIDARG;

        Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
        const HRESULT reflect = D3DReflect(code, static_cast<SIZE_T>(size), IID_PPV_ARGS(&reflection));
        if (FAILED(reflect) || !reflection)
            return E_FAIL;

        D3D11_SHADER_DESC desc{};
        if (FAILED(reflection->GetDesc(&desc)))
            return E_FAIL;
        // D3D11_SHVER encoding (see d3d11shader.h: type in bits 16-31,
        // major in bits 4-7, minor in bits 0-3).
        const UINT type = (desc.Version >> 16) & 0xFFFF;
        const UINT major = (desc.Version >> 4) & 0xF;
        const UINT minor = desc.Version & 0xF;
        if (major != 5 || minor != 0)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (type != static_cast<UINT>(ShaderStage::Pixel) && type != static_cast<UINT>(ShaderStage::Vertex) &&
            type != static_cast<UINT>(ShaderStage::Geometry) && type != static_cast<UINT>(ShaderStage::Hull) &&
            type != static_cast<UINT>(ShaderStage::Domain))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (type != expectedStage)
            return E_INVALIDARG;
        info.stage = type;

        for (UINT i = 0; i < desc.BoundResources; ++i)
        {
            D3D11_SHADER_INPUT_BIND_DESC bind{};
            if (FAILED(reflection->GetResourceBindingDesc(i, &bind)) || bind.Name == nullptr)
                return E_FAIL;

            ShaderBinding candidate;
            candidate.name = bind.Name;
            candidate.type = static_cast<UINT>(bind.Type);
            candidate.slot = bind.BindPoint;
            candidate.count = bind.BindCount;

            if (bind.Type == D3D_SIT_CBUFFER)
            {
                ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(bind.Name);
                if (buffer == nullptr)
                    return E_FAIL;
                D3D11_SHADER_BUFFER_DESC bufferDesc{};
                if (FAILED(buffer->GetDesc(&bufferDesc)))
                    return E_FAIL;
                if (bufferDesc.Size == 0 || (bufferDesc.Size % 16) != 0 ||
                    bufferDesc.Size > kMaxCBufferBytes)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                candidate.bytes = bufferDesc.Size;
                candidate.dimension = 0;
                if (!detail::fits(bind.BindPoint, bind.BindCount, kMaxCBuffersPerStage))
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
            else if (bind.Type == D3D_SIT_TEXTURE)
            {
                candidate.dimension = static_cast<UINT>(bind.Dimension);
                candidate.bytes = 0;
                if (!detail::supportedSrvDimension(candidate.dimension))
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                if (!detail::fits(bind.BindPoint, bind.BindCount, kMaxSrvsPerStage))
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
            else if (bind.Type == D3D_SIT_SAMPLER)
            {
                candidate.dimension = 0;
                candidate.bytes = 0;
                if (!detail::fits(bind.BindPoint, bind.BindCount, kMaxSamplersPerStage))
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }

            const HRESULT accepted = detail::checkBinding(info.bindings, candidate);
            if (FAILED(accepted))
                return accepted;
            info.bindings.push_back(candidate);
        }

        out = std::move(info);
        return S_OK;
    }
    catch (...)
    {
        out = ShaderInfo{};
        return E_FAIL;
    }
}

// Checks a caller-provided binding set against a reflected shader. Every
// name, type, register range, SRV dimension and cbuffer size must match
// exactly; missing or excess entries, unknown names and duplicate
// provided names all fail. Order is insignificant. Performs no dynamic
// allocation: the match flags live in a fixed-size stack array sized for
// the largest representable per-stage set (14 CBVs + 128 SRVs +
// 16 samplers), and larger sets are rejected up front, so this is safe
// on PSO cache hits.
inline HRESULT validateBindings(const ShaderInfo& reflected,
                                const std::vector<ShaderBinding>& provided) noexcept
{
    try
    {
        const size_t count = reflected.bindings.size();
        if (count != provided.size() || count > kMaxTotalBindingsPerStage)
            return E_INVALIDARG;
        std::array<bool, kMaxTotalBindingsPerStage> matched{};
        for (const ShaderBinding& want : provided)
        {
            bool found = false;
            for (size_t i = 0; i < count; ++i)
            {
                const ShaderBinding& have = reflected.bindings[i];
                if (have.name != want.name)
                    continue;
                if (matched[i])
                    return E_INVALIDARG; // duplicate provided name
                if (have.type != want.type || have.slot != want.slot || have.count != want.count ||
                    have.dimension != want.dimension || have.bytes != want.bytes)
                    return E_INVALIDARG;
                matched[i] = true;
                found = true;
                break;
            }
            if (!found)
                return E_INVALIDARG; // excess or unknown name
        }
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

} // namespace r5::native

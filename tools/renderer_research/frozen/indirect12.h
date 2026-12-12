#pragma once
// frozen12 --indirect slot manifest (Phase 4 GPU-driven static draws).
//
// ASCII file written by tools/renderer_research/overlap/indirect_slots.py:
// a "R5SLOTS 1 <frame> <count>" header, one row of 16 row-major view floats,
// one row of 16 row-major projection floats, then one
// "<ordinal> <leaf> <minx> <miny> <minz> <maxx> <maxy> <maxz>" row per
// requested static draw. Floats use nine significant decimal digits, which
// round-trip a binary32. The compute kernel in indirect12.cpp tests the
// eight corners of each requested box against this view/projection pair,
// mirroring tools/renderer_research/visibility/cull.hlsl, and emits one
// D3D12_DRAW_INDEXED_ARGUMENTS entry plus a visible count per draw. The
// host requires every requested draw visible and issued exactly once.

#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace frozen
{
// Output row layout shared by the HLSL kernel, the ExecuteIndirect command
// signature and the read-back validator: real indexed arguments first so the
// DRAW_INDEXED node reads bytes [0, 20), then the visible flag, then the
// leaf echo that proves the GPU wrote this row.
inline constexpr std::size_t kIndirectArgsStride = 20;
inline constexpr std::size_t kIndirectLeafStride = 28; // id + six binary32 bounds
inline constexpr std::size_t kIndirectOutStride = 28; // args + visible + id

struct IndirectRow
{
    std::uint32_t ordinal = 0;
    std::uint32_t leaf = 0; // nonzero per-frame object id; echoed by the GPU
    float boxMin[3] = {};
    float boxMax[3] = {};
};

struct IndirectFile
{
    std::uint32_t frame = 0;
    float view[16] = {};
    float proj[16] = {};
    std::vector<IndirectRow> rows; // contiguous archived ordinals, in order
};

// Strict ASCII parse: exact header shape, finite values, ordered bounds,
// contiguous ordinals, no junk. Throws std::runtime_error naming the fault.
IndirectFile parse_indirect(const std::string& text);

// Maps each archived ordinal to its manifest row index (-1 when the draw
// keeps the direct path). Requires manifest frame == archive frame and every
// manifest ordinal present in the archives. Throws std::runtime_error.
std::vector<int> match_indirect(const IndirectFile& file, std::uint32_t frame,
    const std::vector<std::uint32_t>& ordinals);

// Real indexed arguments expected for one requested row. indexCount is zero
// only for the --skip-draw suppressed final draw.
struct IndirectExpect
{
    std::uint32_t ordinal = 0;
    std::uint32_t leaf = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t startIndex = 0;
    std::int32_t baseVertex = 0;
    std::uint32_t startInstance = 0;
};

// Validates one kIndirectOutStride read-back row per expected draw: the id
// echo matches (a surviving 0xFFFFFFFF sentinel fails), every draw is
// visible, and the arguments equal the archived values. Throws.
void check_indirect_rows(const std::vector<IndirectExpect>& expect,
    const unsigned char* bytes, std::size_t size);

// Reads a small ASCII file into memory. Throws std::runtime_error.
std::string read_ascii(const wchar_t* path);

// Compiles the embedded cull kernel (entry CSMain, profile cs_5_0).
// Throws std::runtime_error, echoing compiler output to stderr first.
Microsoft::WRL::ComPtr<ID3DBlob> compile_indirect_cull();

// DRAW_INDEXED command signature over kIndirectOutStride rows, created from
// the first selected draw's graphics root (every draw binds an equivalent
// root; the signature itself carries no root arguments).
Microsoft::WRL::ComPtr<ID3D12CommandSignature> make_indirect_signature(
    ID3D12Device* device, ID3D12RootSignature* root);

// Per-iteration GPU state: uploads the manifest, runs the cull kernel,
// transitions the output buffer to INDIRECT_ARGUMENT, executes one
// ExecuteIndirect per requested draw at its own state boundary, then copies
// the output back for validation. The caller keeps this object alive through
// fence retirement and calls validate() after the fence completes.
class IndirectState
{
public:
    IndirectState(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const IndirectFile& file, const std::vector<IndirectExpect>& expect,
        ID3DBlob* cullCode);
    void execute(ID3D12GraphicsCommandList* list, std::size_t row,
        ID3D12CommandSignature* signature);
    void finish(ID3D12GraphicsCommandList* list);
    void validate() const;
private:
    IndirectFile file_;
    std::vector<IndirectExpect> expect_;
    Microsoft::WRL::ComPtr<ID3D12Resource> out_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> computeRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> keep_;
    std::uint64_t outBytes_ = 0;
};
}

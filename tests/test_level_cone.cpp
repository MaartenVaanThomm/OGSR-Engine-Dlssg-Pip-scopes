#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/level_cone.h"
#include "../ogsr_engine/Include/level_local.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

// Light cones (r2_volumetric_lights): R4's meshes, the slice of a lamp in a later batch, the option-off
// state, and the native shader against R4's own combine_peak on the software rasterizer.
// Author: Claude Opus 5.6 (T3 Code)

namespace
{
using Microsoft::WRL::ComPtr;

struct Matrix
{
    float m[16]{};
};

Matrix multiply(const Matrix& a, const Matrix& b)
{
    Matrix r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += double(a.m[i * 4 + k]) * b.m[k * 4 + j];
            r.m[i * 4 + j] = float(sum);
        }
    return r;
}

Matrix transposed(const Matrix& a)
{
    Matrix r;
    for (int i = 0; i < 16; ++i)
        r.m[i] = a.m[(i % 4) * 4 + i / 4];
    return r;
}

struct Vec
{
    float x, y, z;
};
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec normalized(Vec a)
{
    const float l = std::sqrt(dot(a, a));
    return {a.x / l, a.y / l, a.z / l};
}

struct Frame
{
    Vec right, up, forward;
};
Frame frameOf(Vec direction)
{
    const Vec forward = normalized(direction);
    const Vec right = normalized(cross({0, 1, 0}, forward));
    return {right, cross(forward, right), forward};
}

Matrix viewMatrix(Vec eye, Vec direction)
{
    const Frame f = frameOf(direction);
    return {{f.right.x, f.up.x, f.forward.x, 0, f.right.y, f.up.y, f.forward.y, 0, f.right.z, f.up.z, f.forward.z, 0,
        -dot(eye, f.right), -dot(eye, f.up), -dot(eye, f.forward), 1}};
}

Matrix inverseView(Vec eye, Vec direction)
{
    const Frame f = frameOf(direction);
    return {{f.right.x, f.right.y, f.right.z, 0, f.up.x, f.up.y, f.up.z, 0, f.forward.x, f.forward.y, f.forward.z, 0,
        eye.x, eye.y, eye.z, 1}};
}

Matrix projection(float tanX, float tanY, float zn, float zf)
{
    return {{1 / tanX, 0, 0, 0, 0, 1 / tanY, 0, 0, 0, 0, zf / (zf - zn), 1, 0, 0, -zn * zf / (zf - zn), 0}};
}

// R4's texel adjust: a tile of `edge` texels at (x, y) of a map `size` texels wide.
Matrix tileAdjust(float edge, float x, float y, float size)
{
    const float dim = (edge - 2) / size, texel = .5f / size;
    return {{dim / 2, 0, 0, 0, 0, -dim / 2, 0, 0, 0, 0, 1, 0, dim / 2 + (x + 1) / size + texel,
        dim / 2 + (y + 1) / size + texel, -.00005f, 1}};
}

Vec transform(Vec p, const Matrix& m, float w)
{
    return {p.x * m.m[0] + p.y * m.m[4] + p.z * m.m[8] + w * m.m[12],
        p.x * m.m[1] + p.y * m.m[5] + p.z * m.m[9] + w * m.m[13],
        p.x * m.m[2] + p.y * m.m[6] + p.z * m.m[10] + w * m.m[14]};
}

std::string readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The numbers of one array initializer of an R4 source file.
std::vector<double> numbers(const std::string& text, const std::string& array)
{
    std::vector<double> out;
    const size_t name = text.find(array + "[");
    const size_t open = name == std::string::npos ? name : text.find('=', name);
    const size_t end = open == std::string::npos ? open : text.find(';', open);
    if (end == std::string::npos)
        return out;
    for (size_t i = open + 1; i < end;)
    {
        const char c = text[i];
        if (c == '-' || c == '.' || (c >= '0' && c <= '9'))
        {
            char* stop = nullptr;
            out.push_back(std::strtod(text.c_str() + i, &stop));
            i = size_t(stop - text.c_str());
        }
        else
            ++i;
    }
    return out;
}

template <class T, size_t N>
bool same(const std::vector<double>& expected, const T (&actual)[N])
{
    if (expected.size() != N)
        return false;
    for (size_t i = 0; i < N; ++i)
        if (static_cast<T>(expected[i]) != actual[i])
            return false;
    return true;
}

// Opens the includes of R4's shaders.
struct Includes : ID3DInclude
{
    std::string root;
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        const std::string text = readFile(root + name);
        if (text.empty())
            return E_FAIL;
        char* copy = new char[text.size()];
        std::memcpy(copy, text.data(), text.size());
        *data = copy;
        *bytes = UINT(text.size());
        return S_OK;
    }
    HRESULT __stdcall Close(LPCVOID data) override
    {
        delete[] static_cast<const char*>(data);
        return S_OK;
    }
};

constexpr UINT kWidth = 96, kHeight = 54;
constexpr UINT kAtlas = 512, kEdge = 256, kTileX = 130, kTileY = 60, kArrayEdge = 384, kSlices = 3, kSlice = 1;

struct Gpu
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;

    ComPtr<ID3D11ShaderResourceView> texture(const std::vector<float>& texels, UINT width, UINT height, UINT slices, UINT channels)
    {
        D3D11_TEXTURE2D_DESC desc{width, height, 1, slices, channels == 1 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT,
            {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
        for (UINT i = 0; i < slices; ++i)
            data[i] = {texels.data() + size_t(i) * width * height * channels, width * channels * 4, 0};
        ComPtr<ID3D11Texture2D> resource;
        ComPtr<ID3D11ShaderResourceView> view;
        device->CreateTexture2D(&desc, data.data(), &resource);
        if (resource)
            device->CreateShaderResourceView(resource.Get(), nullptr, &view);
        return view;
    }

    // Draws one mesh with one shader pair into a cleared target and returns its texels.
    std::vector<float> draw(ID3DBlob* vs, ID3DBlob* ps, const std::vector<std::vector<BYTE>>& vsConstants,
        const std::vector<std::vector<BYTE>>& psConstants, const std::vector<ID3D11ShaderResourceView*>& views,
        const std::vector<UINT>& comparisonSlots, const float* vertices, UINT floats, const uint16_t* indices, UINT count)
    {
        std::vector<float> out;
        D3D11_TEXTURE2D_DESC desc{kWidth, kHeight, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
            D3D11_BIND_RENDER_TARGET, 0, 0};
        ComPtr<ID3D11Texture2D> target, copy;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11VertexShader> vertexShader;
        ComPtr<ID3D11PixelShader> pixelShader;
        ComPtr<ID3D11InputLayout> layout;
        ComPtr<ID3D11Buffer> vertexBuffer, indexBuffer;
        ComPtr<ID3D11SamplerState> compare, point;
        ComPtr<ID3D11RasterizerState> raster;
        device->CreateTexture2D(&desc, nullptr, &target);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        device->CreateTexture2D(&desc, nullptr, &copy);
        device->CreateRenderTargetView(target.Get(), nullptr, &rtv);
        device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertexShader);
        device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixelShader);
        const D3D11_INPUT_ELEMENT_DESC element{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
        device->CreateInputLayout(&element, 1, vs->GetBufferPointer(), vs->GetBufferSize(), &layout);
        const auto buffer = [&](const void* bytes, UINT size, UINT bind, ComPtr<ID3D11Buffer>& result) {
            const D3D11_BUFFER_DESC bufferDesc{size, D3D11_USAGE_DEFAULT, bind, 0, 0, 0};
            const D3D11_SUBRESOURCE_DATA data{bytes, 0, 0};
            device->CreateBuffer(&bufferDesc, &data, &result);
        };
        buffer(vertices, floats * 4, D3D11_BIND_VERTEX_BUFFER, vertexBuffer);
        buffer(indices, count * 2, D3D11_BIND_INDEX_BUFFER, indexBuffer);
        D3D11_SAMPLER_DESC sampler{D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP,
            D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_LESS_EQUAL, {}, 0, D3D11_FLOAT32_MAX};
        device->CreateSamplerState(&sampler, &compare);
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        device->CreateSamplerState(&sampler, &point);
        D3D11_RASTERIZER_DESC rasterDesc{D3D11_FILL_SOLID, D3D11_CULL_FRONT, FALSE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE};
        device->CreateRasterizerState(&rasterDesc, &raster);
        if (!copy || !rtv || !vertexShader || !pixelShader || !layout || !vertexBuffer || !indexBuffer || !compare || !point || !raster)
            return out;

        const float black[4]{};
        context->ClearState();
        context->ClearRenderTargetView(rtv.Get(), black);
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        const D3D11_VIEWPORT viewport{0, 0, float(kWidth), float(kHeight), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->RSSetState(raster.Get());
        context->IASetInputLayout(layout.Get());
        const UINT stride = 12, zero = 0;
        context->IASetVertexBuffers(0, 1, vertexBuffer.GetAddressOf(), &stride, &zero);
        context->IASetIndexBuffer(indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertexShader.Get(), nullptr, 0);
        context->PSSetShader(pixelShader.Get(), nullptr, 0);
        context->PSSetShaderResources(0, UINT(views.size()), views.data());
        for (UINT i = 0; i < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++i)
        {
            const bool isCompare = std::find(comparisonSlots.begin(), comparisonSlots.end(), i) != comparisonSlots.end();
            context->PSSetSamplers(i, 1, isCompare ? compare.GetAddressOf() : point.GetAddressOf());
        }
        for (UINT i = 0; i < vsConstants.size(); ++i)
        {
            ComPtr<ID3D11Buffer> constants;
            if (!vsConstants[i].empty())
                buffer(vsConstants[i].data(), UINT(vsConstants[i].size()), D3D11_BIND_CONSTANT_BUFFER, constants);
            context->VSSetConstantBuffers(i, 1, constants.GetAddressOf());
        }
        for (UINT i = 0; i < psConstants.size(); ++i)
        {
            ComPtr<ID3D11Buffer> constants;
            if (!psConstants[i].empty())
                buffer(psConstants[i].data(), UINT(psConstants[i].size()), D3D11_BIND_CONSTANT_BUFFER, constants);
            context->PSSetConstantBuffers(i, 1, constants.GetAddressOf());
        }
        context->DrawIndexed(count, 0, 0);
        context->CopyResource(copy.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            return out;
        out.resize(size_t(kWidth) * kHeight * 4);
        for (UINT y = 0; y < kHeight; ++y)
            std::memcpy(out.data() + size_t(y) * kWidth * 4, static_cast<const BYTE*>(mapped.pData) + size_t(y) * mapped.RowPitch, kWidth * 16);
        context->Unmap(copy.Get(), 0);
        return out;
    }
};

struct Named
{
    std::string name;
    std::vector<float> values;
};

// Fills a shader's constant buffers by R4's constant names; anything else stays zero.
std::vector<std::vector<BYTE>> fill(ID3DBlob* code, const std::vector<Named>& named, std::vector<std::string>& textures,
    std::vector<UINT>& comparisonSlots)
{
    std::vector<std::vector<BYTE>> out;
    ComPtr<ID3D11ShaderReflection> reflection;
    if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&reflection))))
        return out;
    D3D11_SHADER_DESC shader{};
    reflection->GetDesc(&shader);
    for (UINT i = 0; i < shader.BoundResources; ++i)
    {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        reflection->GetResourceBindingDesc(i, &bind);
        if (bind.Type == D3D_SIT_TEXTURE)
        {
            textures.resize(std::max<size_t>(textures.size(), bind.BindPoint + 1));
            textures[bind.BindPoint] = bind.Name;
        }
        else if (bind.Type == D3D_SIT_SAMPLER && (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER))
            comparisonSlots.push_back(bind.BindPoint);
        else if (bind.Type == D3D_SIT_CBUFFER)
        {
            ID3D11ShaderReflectionConstantBuffer* constants = reflection->GetConstantBufferByName(bind.Name);
            D3D11_SHADER_BUFFER_DESC desc{};
            constants->GetDesc(&desc);
            out.resize(std::max<size_t>(out.size(), bind.BindPoint + 1));
            auto& bytes = out[bind.BindPoint];
            bytes.resize((desc.Size + 15) / 16 * 16);
            for (const Named& value : named)
            {
                D3D11_SHADER_VARIABLE_DESC variable{};
                if (SUCCEEDED(constants->GetVariableByName(value.name.c_str())->GetDesc(&variable)))
                    std::memcpy(bytes.data() + variable.StartOffset, value.values.data(),
                        std::min<size_t>(variable.Size, value.values.size() * 4));
            }
        }
    }
    return out;
}

ComPtr<ID3DBlob> build(const std::string& text, const char* name, ID3DInclude* include, const char* entry, const char* target, UINT flags)
{
    static const D3D_SHADER_MACRO defines[] = {{"SMAP_size", "512"}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(text.data(), text.size(), name, include ? defines : nullptr, include, entry, target, flags, 0, &code, &errors)))
        std::printf("    %s: %s\n", name, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no text");
    return code;
}

std::vector<float> list(const Matrix& m) { return {std::begin(m.m), std::end(m.m)}; }

// One cone drawn by R4's shaders from an atlas tile and by the native ones from an array slice.
void compareWithR4(bool face, bool occluded)
{
    Gpu gpu;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &gpu.device, nullptr, &gpu.context)))
    {
        std::printf("    no software rasterizer (WARP): shader comparison NOT run\n");
        CHECK(false);
        return;
    }
    const Vec eye{12.f, 3.f, -7.f}, look{.3f, -.1f, 1.f};
    const Vec lamp{13.5f, 4.f, -2.f}, aim{.2f, -.5f, .6f};
    const float range = 9.f, cone = face ? 1.5707963f + .5f : 1.2f, distance = .7f, intensity = .35f;
    const float color[3] = {1.2f, .9f, .4f};
    const float tanY = std::tan(.55f), tanX = tanY / (float(kHeight) / kWidth);
    const Matrix view = viewMatrix(eye, look), project = projection(tanX, tanY, .1f, 300.f);
    const Matrix invView = inverseView(eye, look);

    // light::xform_calc
    const Frame f = frameOf(aim);
    const float scale = face ? 2 * range : 2 * range * std::tan(cone / 2), depth = face ? 2 * range : range;
    const Matrix world{{f.right.x * scale, f.right.y * scale, f.right.z * scale, 0, f.up.x * scale, f.up.y * scale, f.up.z * scale, 0,
        f.forward.x * depth, f.forward.y * depth, f.forward.z * depth, 0, lamp.x, lamp.y, lamp.z, 1}};
    const Matrix wvp = multiply(multiply(world, view), project);
    const float lampTan = std::tan(cone / 2 + .05f);
    const Matrix lampClip = multiply(viewMatrix(lamp, aim), projection(lampTan, lampTan, .1f, range));
    const Matrix atlasShadow = multiply(lampClip, tileAdjust(float(kEdge), float(kTileX), float(kTileY), float(kAtlas)));
    const Matrix tileShadow = multiply(multiply(invView, lampClip), tileAdjust(float(kEdge), 0, 0, float(kEdge)));

    // A bumpy occluder: one tile, in the atlas and in slice kSlice. Everything else blocks all light, so a
    // wrong slice or tile shows.
    std::vector<float> atlas(size_t(kAtlas) * kAtlas), slices(size_t(kArrayEdge) * kArrayEdge * kSlices);
    for (UINT y = 0; y < kEdge; ++y)
        for (UINT x = 0; x < kEdge; ++x)
        {
            const float value = occluded && (x / 24 + y / 24) % 3 == 0 ? .96f : 1.f;
            atlas[size_t(y + kTileY) * kAtlas + x + kTileX] = value;
            slices[size_t(kSlice) * kArrayEdge * kArrayEdge + size_t(y) * kArrayEdge + x] = value;
        }
    std::vector<float> positions(size_t(kWidth) * kHeight * 4);
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x)
            positions[(size_t(y) * kWidth + x) * 4 + 2] = x < kWidth / 4 ? 0.f : 3.f + .11f * float((x * 7 + y * 13) % 71);
    const auto positionView = gpu.texture(positions, kWidth, kHeight, 1, 4);
    const auto atlasView = gpu.texture(atlas, kAtlas, kAtlas, 1, 1);
    const auto sliceView = gpu.texture(slices, kArrayEdge, kArrayEdge, kSlices, 1);
    CHECK(positionView && atlasView && sliceView);

    const std::string root = g_repoRoot + "/Game/Resources_SoC_1.0006/gamedata/shaders/r3/";
    Includes includes;
    includes.root = root;
    const UINT r4Flags = D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
    const auto r4Vs = build(readFile(root + "combine_peak.vs"), "combine_peak.vs", &includes, "main", "vs_5_0", r4Flags);
    const auto r4Ps = build(readFile(root + "combine_peak.ps"), "combine_peak.ps", &includes, "main", "ps_5_0", r4Flags);
    const auto vs = build(level_cone::source, "r5_cones", nullptr, "VSMain", "vs_5_0", D3DCOMPILE_ENABLE_STRICTNESS);
    const auto ps = build(level_cone::source, "r5_cones", nullptr, "PSMain", "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS);
    CHECK(r4Vs && r4Ps && vs && ps);
    if (!r4Vs || !r4Ps || !vs || !ps)
        return;

    // CRenderTarget::accum_volumetric and cl_pos_decompress_params
    const float reach = distance * range, vertical = -tanY, horizontal = tanX;
    const std::vector<Named> named = {
        {"m_WVP", list(transposed(wvp))},
        {"m_shadow", list(transposed(atlasShadow))},
        {"m_inv_V", list(transposed(invView))},
        {"Ldynamic_pos", {lamp.x, lamp.y, lamp.z, 1 / (reach * reach)}},
        {"Ldynamic_dir", {f.forward.x, f.forward.y, f.forward.z, -std::cos(cone * .5f)}},
        {"Ldynamic_color", {color[0] * intensity, color[1] * intensity, color[2] * intensity, 1}},
        {"eye_position", {eye.x, eye.y, eye.z}},
        {"screen_res", {float(kWidth), float(kHeight), 1.f / kWidth, 1.f / kHeight}},
        {"pos_decompression_params", {horizontal, vertical, 2 * horizontal / kWidth, 2 * vertical / kHeight}},
    };
    std::vector<std::string> textures, unused;
    std::vector<UINT> compareSlots, noSlots;
    const auto r4VsConstants = fill(r4Vs.Get(), named, unused, noSlots);
    const auto r4PsConstants = fill(r4Ps.Get(), named, textures, compareSlots);
    std::vector<ID3D11ShaderResourceView*> r4Views;
    unsigned bound = 0;
    for (const std::string& name : textures)
    {
        r4Views.push_back(name == "s_position" ? positionView.Get() : name == "s_smap" ? atlasView.Get() : nullptr);
        bound += r4Views.back() ? 1 : 0;
    }
    CHECK_EQ(bound, 2u);
    CHECK_EQ(compareSlots.size(), size_t(1));

    level_local::Stream stream;
    stream.sizes.array = kArrayEdge;
    stream.cones = true;
    stream.coneTan[0] = tanX;
    stream.coneTan[1] = tanY;
    stream.volumes.resize(8);
    level_local::Volume& volume = stream.volumes[7];
    volume.edge = kEdge;
    std::memcpy(volume.shadow, tileShadow.m, sizeof(volume.shadow));
    volume.cone.active = true;
    std::memcpy(volume.cone.wvp, wvp.m, sizeof(wvp.m));
    for (int i = 0; i < 3; ++i)
        volume.cone.color[i] = color[i] * intensity;
    volume.cone.invDistance2 = 1 / (reach * reach);
    level_lighting::Light light;
    const Vec lampView = transform(lamp, view, 1), aimView = transform(f.forward, view, 0);
    light.position[0] = lampView.x, light.position[1] = lampView.y, light.position[2] = lampView.z;
    light.direction[0] = aimView.x, light.direction[1] = aimView.y, light.direction[2] = aimView.z;
    light.cosHalf = std::cos(cone * .5f);
    const level_cone::Constants row = level_local::coneRow(stream, light, 7, 7 - kSlice);
    CHECK_EQ(row.slice, kSlice);
    std::vector<std::vector<BYTE>> constants(1, std::vector<BYTE>(sizeof(row)));
    std::memcpy(constants[0].data(), &row, sizeof(row));

    const float* vertices = face ? level_cone::kFaceVertices : level_cone::kSpotVertices;
    const uint16_t* indices = face ? level_cone::kFaceIndices : level_cone::kSpotIndices;
    const UINT floats = UINT(face ? std::size(level_cone::kFaceVertices) : std::size(level_cone::kSpotVertices));
    const UINT count = UINT(face ? std::size(level_cone::kFaceIndices) : std::size(level_cone::kSpotIndices));
    const auto r4 = gpu.draw(r4Vs.Get(), r4Ps.Get(), r4VsConstants, r4PsConstants, r4Views, compareSlots, vertices, floats, indices, count);
    const auto native = gpu.draw(vs.Get(), ps.Get(), constants, constants, {positionView.Get(), sliceView.Get()}, {0}, vertices, floats, indices, count);
    CHECK_EQ(r4.size(), size_t(kWidth) * kHeight * 4);
    CHECK_EQ(native.size(), r4.size());
    if (r4.size() != native.size() || r4.empty())
        return;
    size_t lit = 0, notFinite = 0;
    float brightest = 0, worst = 0;
    for (size_t i = 0; i < r4.size(); ++i)
    {
        // std::max drops a NaN, so count those apart.
        notFinite += std::isfinite(r4[i]) && std::isfinite(native[i]) ? 0 : 1;
        lit += r4[i] > 0 ? 1 : 0;
        brightest = std::max(brightest, r4[i]);
        worst = std::max(worst, std::fabs(r4[i] - native[i]));
    }
    std::printf("    ran on WARP, %s%s: lit values %zu, brightest %.5f, largest difference %.7f\n", face ? "face" : "spot", occluded ? " with shadows" : "", lit, brightest, worst);
    CHECK_EQ(notFinite, size_t(0));
    CHECK(lit > 500);
    CHECK(brightest > .02f);
    // The shadow filter's weights have 8 bits and the two maps differ in size, so at a shadow edge a sample
    // may round one weight apart. An 8 bit image step is .0039.
    CHECK(worst < (occluded ? 2e-4f : 1e-6f));
}
} // namespace

TEST(LevelCone, MeshesAreR4s)
{
    const std::string spot = readFile(g_repoRoot + "/ogsr_engine/Layers/xrRender/du_cone.cpp");
    const std::string face = readFile(g_repoRoot + "/ogsr_engine/Layers/xrRender/du_sphere_part.cpp");
    CHECK(same(numbers(spot, "du_cone_vertices"), level_cone::kSpotVertices));
    CHECK(same(numbers(spot, "du_cone_faces"), level_cone::kSpotIndices));
    CHECK(same(numbers(face, "du_sphere_part_vertices"), level_cone::kFaceVertices));
    CHECK(same(numbers(face, "du_sphere_part_faces"), level_cone::kFaceIndices));
}

TEST(LevelCone, ShaderMatchesR4)
{
    for (const bool face : {false, true})
        for (const bool occluded : {false, true})
            compareWithR4(face, occluded);
}

// The lamps of a view are drawn into the slices batch by batch; each cone must read its own lamp.
TEST(LevelCone, ConesOfLaterBatchesReadTheirOwnSlice)
{
    for (const uint32_t lamps : {1u, 80u, 81u, 209u, 640u})
    {
        level_local::Stream stream;
        stream.volumes.resize(lamps);
        for (uint32_t i = 0; i < lamps; ++i)
        {
            stream.volumes[i].ordinal = i;
            stream.volumes[i].edge = 1024;
            stream.volumes[i].cone.active = i % 3 != 1;
        }
        level_local::Batches batches;
        CHECK(level_local::planBatches(stream.volumes, batches));
        CHECK_EQ(batches.count, (lamps + 79) / 80);
        uint32_t slices[level_local::kMaxVolumes];
        std::fill(std::begin(slices), std::end(slices), ~0u);
        uint32_t cones = 0, wrong = 0;
        for (uint32_t batch = 0; batch < batches.count; ++batch)
        {
            for (uint32_t i = batches.first(batch); i < batches.end[batch]; ++i)
                slices[i - batches.first(batch)] = i; // LevelLive's renderBatch
            for (uint32_t i = batches.first(batch); i < batches.end[batch]; ++i)
            {
                if (!stream.volumes[i].cone.active)
                    continue;
                const auto row = level_local::coneRow(stream, {}, i, batches.first(batch));
                ++cones;
                wrong += row.slice >= level_local::kMaxVolumes || slices[row.slice] != i ? 1 : 0;
            }
        }
        CHECK_EQ(wrong, 0u);
        CHECK_EQ(cones, lamps - (lamps + 1) / 3);
    }
}

TEST(LevelCone, OffByDefaultAndRefusesBadNumbers)
{
    const level_local::Stream stream;
    CHECK(!stream.cones);
    CHECK(!level_local::Volume{}.cone.active);
    level_cone::Cone cone;
    CHECK(!level_cone::usable(cone)); // reach of zero
    cone.invDistance2 = .1f;
    CHECK(level_cone::usable(cone));
    cone.color[1] = std::numeric_limits<float>::infinity();
    CHECK(!level_cone::usable(cone));
    cone.color[1] = -1.f;
    CHECK(!level_cone::usable(cone));
    cone.color[1] = 0.f;
    cone.wvp[5] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_cone::usable(cone));
}

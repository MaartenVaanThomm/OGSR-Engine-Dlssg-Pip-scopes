// Read back the shipped lens math on the Direct3D software rasterizer.
// The source image and mesh are analytical fixtures. No game install or GPU.
#if defined(_WIN32)
#include "mini_test.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <cstring>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace
{
using Microsoft::WRL::ComPtr;
constexpr unsigned side = 128;
struct Pixel { float r, g, b, a; };
struct Packet { Pixel eye, axis, track, meta; };
static_assert(sizeof(Packet)==64);
using Frame = std::vector<Pixel>;

void RequireHR(HRESULT hr)
{
    if (FAILED(hr)) throw std::runtime_error("D3D11 WARP HRESULT "+std::to_string(hr));
}

ComPtr<ID3DBlob> CompileLens(const std::string& code, const char* profile)
{
    ComPtr<ID3DBlob> result, errors;
    const HRESULT hr = D3DCompile(code.data(),code.size(),"ADS probe",nullptr,nullptr,"main",
        profile,D3DCOMPILE_ENABLE_STRICTNESS,0,result.GetAddressOf(),errors.GetAddressOf());
    if (FAILED(hr) && errors)
        throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    RequireHR(hr);
    return result;
}

const char* vertexSource = R"(
float4 main(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
)";

const char* setupSource = R"(
static const float4 screen_res = float4(128,128,1./128,1./128);
float2 lg_pixels(float2 v,float2 a,float2 b,float det)
{
    return float2(v.x*b.y-v.y*b.x,v.y*a.x-v.x*a.y)/det;
}
float4 pip_prev_sample0(float2 uv);
)";
const char* pixelSource = R"(
float4 pip_prev_sample0(float2 uv)
{
    // axis.w selects a grey ramp, a white field or a coloured emitter.
    float mode = pip_ads_axis.w;
    if (mode < .5) return float4(uv.xxx,1);
    if (mode < 1.5) return 1;
    if (mode == 4) return 0;
    float x = mode == 3 ? .33 : .67;
    return float4(.04,.34,1,1)*(1-smoothstep(.018,.028,distance(uv,float2(x,.5))));
}
float4 main(float4 pixel : SV_Position) : SV_Target
{
    float2 tc = pixel.xy*screen_res.zw;
    // Mirroring the mesh must not mirror the world.
    float2 uv = pip_ads_axis.w == 5 ? float2(1-tc.x,tc.y) : tc;
    float2 a = ddx(uv), b = ddy(uv);
    float det = a.x*b.y-b.x*a.y;
    float3 pos = float3((tc-.5)*float2(.024,-.024),.105);
    AdsLens lens = ads_lens(uv,pixel.xy,pos,a,b,det,true,1.);
    if (!lens.pupil) return float4(-1,-1,-1,-1);
    AdsImage optics = ads_image(lens,uv,tc,1.,a,b,det);
    // White mode includes the equivalent of an opaque lit aiming mark.
    float3 field = pip_ads_axis.w == 1 ? float3(1,1,1) : optics.scene;
    return float4(ads_compose(lens,optics,field),lens.transmission.g);
}
)";

class OpticsProbe
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> output, staging;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
public:
    OpticsProbe()
    {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        RequireHR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,&level,1,D3D11_SDK_VERSION,
            device.GetAddressOf(),nullptr,context.GetAddressOf()));
        const auto header = std::filesystem::path(__FILE__).parent_path().parent_path() /
            "Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h";
        std::ifstream input(header);
        if (!input) throw std::runtime_error("Missing HUD shader: "+header.string());
        std::ostringstream body;
        body << setupSource << input.rdbuf() << pixelSource;
        const auto v = CompileLens(vertexSource,"vs_5_0");
        const auto p = CompileLens(body.str(),"ps_5_0");
        RequireHR(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,vs.GetAddressOf()));
        RequireHR(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,ps.GetAddressOf()));
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = desc.Height = side;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        RequireHR(device->CreateTexture2D(&desc,nullptr,output.GetAddressOf()));
        RequireHR(device->CreateRenderTargetView(output.Get(),nullptr,view.GetAddressOf()));
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        RequireHR(device->CreateTexture2D(&desc,nullptr,staging.GetAddressOf()));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Packet);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        RequireHR(device->CreateBuffer(&cb,nullptr,constants.GetAddressOf()));
        const D3D11_VIEWPORT viewport{0,0,float(side),float(side),0,1};
        context->RSSetViewports(1,&viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(),nullptr,0);
        context->PSSetShader(ps.Get(),nullptr,0);
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
    }

    Frame Render(float mode, float x=0.f, float z=0.f, float phase=1.f, float opticalPower=4.f)
    {
        const Packet c{{0,0,0,phase},{0,0,0,mode},{x,0,z,.010f},{0,0,0,opticalPower}};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        context->Draw(3,0);
        context->OMSetRenderTargets(0,nullptr,nullptr);
        context->CopyResource(staging.Get(),output.Get());
        Frame pixels(side*side);
        D3D11_MAPPED_SUBRESOURCE map{};
        RequireHR(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
        for (unsigned row=0; row<side; ++row)
            std::memcpy(&pixels[row*side],static_cast<const unsigned char*>(map.pData)+row*map.RowPitch,side*sizeof(Pixel));
        context->Unmap(staging.Get(),0);
        for (const auto& px : pixels)
            if (!std::isfinite(px.r+px.g+px.b+px.a)) throw std::runtime_error("Non-finite optical result");
        return pixels;
    }
};
}

TEST(PipOptics, RenderLensWithWarp)
{
    OpticsProbe probe;
    const auto at = [](const Frame& data,unsigned x,unsigned y=64u){ return data[y*side+x]; };
    const auto clear = probe.Render(0);
    const auto middle = at(clear,64);
    CHECK_NEAR(middle.g,64.5f/128.f,.00001f);
    CHECK_NEAR(middle.r,middle.b,.00001f);
    CHECK_NEAR(middle.a,1.f,.00001f);
    CHECK(at(clear,106).r > at(clear,106).b);
    CHECK(at(clear,123).g < at(clear,110).g);
    const auto native1 = probe.Render(0,0,0,1,1);
    const auto native7 = probe.Render(0,0,0,1,7);
    CHECK_NEAR(at(native1,64).g,at(native7,64).g,.00001f);
    const auto spread = [&](const Frame& data) {return at(data,106).r-at(data,106).b;};
    CHECK(spread(native7) > spread(native1));
    const auto wide = probe.Render(1,.006f,0,1,1);
    const auto narrow = probe.Render(1,.006f,0,1,7);
    CHECK(at(narrow,64).a < at(wide,64).a);
    std::printf("[PipPower] fixed digital=1 capture=1/7 pupil=%.4f/%.4f split=%.6f/%.6f\n",
        at(wide,64).a,at(narrow,64).a,spread(native1),spread(native7));
    const auto right = probe.Render(1,.006f);
    const auto left = probe.Render(1,-.006f);
    CHECK(at(right,96).a > at(right,31).a);
    CHECK_NEAR(at(right,96).a,at(left,31).a,.001f);
    const auto entering = probe.Render(1,0,0,.60f);
    CHECK(at(entering,64).a > 0.f && at(entering,64).a < 1.f);
    CHECK(at(entering,64).a > at(entering,115).a);
    const auto closed = [](const Frame& image)
    {
        for (const auto& p : image)
            if (std::abs(p.r)+std::abs(p.g)+std::abs(p.b)+std::abs(p.a) > .00001f) return false;
        return true;
    };
    CHECK(closed(probe.Render(1,.022f)));
    CHECK(closed(probe.Render(1,0,-.045f)));
    CHECK(closed(probe.Render(1,0,.060f)));
    CHECK(closed(probe.Render(1,0,0,.18f)));
    CHECK_EQ(at(probe.Render(1,0,0,-1),64).a,-1.f);
    const auto blueR = probe.Render(2);
    const auto blueL = probe.Render(3);
    const auto sector = [&](const Frame& image,bool positive)
    {
        unsigned lit = 0;
        for (unsigned y=48;y<80;++y)
            for (unsigned x=117;x<126;++x)
            {
                const auto p = at(image,positive ? x : side-1-x,y);
                if (p.b > .04f && p.b > p.r*2.f) ++lit;
            }
        return lit;
    };
    const unsigned r = sector(blueR,true), l = sector(blueL,false);
    CHECK(r > 0u && l > 0u);
    CHECK_EQ(sector(blueR,false),0u);
    CHECK_EQ(sector(blueL,true),0u);
    const auto mirrored = probe.Render(5);
    CHECK(sector(mirrored,true) > 0u);
    CHECK_EQ(sector(mirrored,false),0u);
    const auto unlit = probe.Render(4);
    CHECK_EQ(sector(unlit,true),0u);
    CHECK_EQ(sector(unlit,false),0u);
    // Verify the source itself inside the field, well away from the rim.
    CHECK(at(blueR,84).b > .5f && at(blueR,43).b < .001f);
    CHECK(at(blueL,43).b > .5f && at(blueL,84).b < .001f);
    std::printf("[PipOptics] WARP centre=%.5f rimRGB=%.5f/%.5f/%.5f pupilLR=%.4f/%.4f arcLR=%u/%u\n",
        middle.g,at(clear,106).r,at(clear,106).g,at(clear,106).b,at(right,31).a,at(right,96).a,l,r);
}
#endif

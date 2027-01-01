// Read back the shipped lens math on the Direct3D software rasterizer.
// The source image and mesh are analytical fixtures. No game install or GPU.
#if defined(_WIN32)
#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_pupil.h"
#include "../ogsr_engine/Include/pip_ads_follow.h"
#include "../ogsr_engine/Include/pip_ads_profile.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <algorithm>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <cstring>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

namespace
{
using Microsoft::WRL::ComPtr;
constexpr unsigned side = 128;
struct Pixel { float r, g, b, a; };
struct Packet
{
    Pixel eye, axis, track, meta, stage;
    Pixel warp{0,0,0,3}, motion{1,0,0,0}, capture{.5f,.5f,1,1}, objective{}, pupilExtra{}, lightLoss{};
};
static_assert(sizeof(Packet)==176);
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
    if (pip_ads_stage.x > 1.5) return float4(uv,0,1);
    // axis.w selects a grey ramp, a white field or a coloured emitter.
    float mode = pip_ads_axis.w;
    if (mode < .5) return float4(uv.xxx,1);
    if (mode < 1.5) return 1;
    if (mode == 4) return 0;
    if (mode >= 6)
    {
        float2 test = sin(uv*128.*3.14159265);
        float gray = mode == 7 ? .5 : .5+.45*test.x*test.y;
        return float4(gray.xxx,1);
    }
    float x = mode == 3 ? .33 : .67;
    return float4(.04,.34,1,1)*(1-smoothstep(.018,.028,distance(uv,float2(x,.5))));
}
float4 main(float4 pixel : SV_Position) : SV_Target
{
    float2 tc = pixel.xy*screen_res.zw;
    // Mirroring the mesh must not mirror the world.
    float2 uv = pip_ads_axis.w == 5 ? float2(1-tc.x,tc.y) : tc;
    if (pip_ads_stage.x > 1.5) uv = tc - pip_ads_eye.xy;
    float3 pos = float3((tc-.5)*float2(.024,-.024),.105);
    if (pip_ads_stage.x > 3.5) pos = float3(0,0,0);
    else if (pip_ads_stage.x > 2.5)
    {
        // Intersect a screen ray with a tilted lens through (0,0,.105).
        float slope = pip_ads_eye.z;
        pos /= 1+slope*pos.x/.105;
        uv = .5+float2(pos.x*sqrt(1+slope*slope),-pos.y)/.024;
    }
    float2 a = ddx(uv), b = ddy(uv);
    float det = a.x*b.y-b.x*a.y;
    AdsLens lens = ads_lens(uv,pixel.xy,pos,a,b,det,true,1.);
    if (!lens.pupil) return float4(-1,-1,-1,-1);
    if (pip_ads_axis.w == 9)
        return float4(lens.mark,lens.ink,lens.transmission.g);
    if (pip_ads_stage.x > 2.5) return float4(lens.mark,lens.screen);
    if (pip_ads_stage.x > 1.5)
    {
        // Encode the centre of the mark and the actual sampled scene UV independently.
        float zoom = pip_ads_stage.y > 1.5 ? 1.0 : pip_ads_stage.y;
        float2 src = .5+pip_ads_meta.z*(pip_ads_axis.zw+(tc-lens.screen)/max(zoom,.01));
        AdsImage projectedImage = ads_image(lens,uv,src,pip_ads_meta.z/zoom,a,b,det);
        float2 sampled = ads_sample(projectedImage.primary).rg;
        if (pip_ads_meta.x == 1) return float4(sampled,ads_source_uv(projectedImage.dispersed));
        if (pip_ads_meta.x == 2)
        {
            float3 halo = ads_transmitted(0,pip_ads_meta.w.xxx,length(uv-.5),1);
            return float4(halo*lens.transmission,lens.transmission.g);
        }
        return float4(lens.mark,sampled);
    }
    AdsImage optics = ads_image(lens,uv,tc,1.,a,b,det);
    // White mode includes the equivalent of an opaque lit aiming mark.
    float3 field = pip_ads_axis.w == 1 ? float3(1,1,1) : optics.scene;
    if (pip_ads_axis.w == 8 && abs(pixel.x-64.5) < .25) field = float3(.8,.1,.2);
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

    Frame Render(float mode, float x=0.f, float z=0.f, float phase=1.f, float opticalPower=4.f, float opening=1.f, float radius=.010f, float y=0.f)
    {
        const Packet c{{0,0,0,phase},{0,0,0,mode},{x,y,z,radius},{0,opening,0,opticalPower},{}};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Focus(float mode,float blur,float offset=0.f,int transmission=100)
    {
        Packet c{{0,0,0,1},{0,0,0,mode},{offset,0,0,.012f},{0,1,0,4},
            {0,3,2,.18f},{.2f,.2f,0,8},{1,0,0,blur}};
        c.lightLoss.r = (100-transmission)/100.f;
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Direct(float power, float x, float y=0.f, float z=0.f, bool fit=true, bool mirror=false, float opening=1.f,
                 pipads::PupilTravel extra={}, float turnDistance=0.f)
    {
        Packet c{{-x,y,z,1},{0,0,0,mirror ? 5.f : 1.f},
            {mirror ? -x : x,y,z,fit ? .012f : 0.f},{0,opening,0,4},{0,3,power,.18f}};
        c.pupilExtra = {extra.x,extra.y,extra.closing,turnDistance};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Objective(float lensX,float lensY,float scale,float power,float front,float stage,float slope=0.f,bool missingPlane=false,Pixel fitted={})
    {
        // Deliberately offset the fallback axis. A valid fit must override it.
        const Packet c{{lensX,lensY,slope,stage>2.5f ? 1.f : .55f},
            {.5f/128.f,-.5f/128.f,0,0},{0,0,0,.012f},{0,1,scale,4},
            {missingPlane ? 4.f : (slope==0.f ? 2.f : 3.f),stage,power,front},{},{1,0,0,0},{.5f,.5f,1,1},fitted};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Turn(float x,float y,float z,float mx,float my,int level=2)
    {
        Packet c{{-x,y,z,1},{0,0,0,9},{x,y,z,.015f},{0,1,1,4},{0,3,pipads::PupilPower(level),.18f}};
        c.objective = {.5f+.5f*mx,.5f+.5f*my,.08426f+z,1};
        c.pupilExtra.a = std::hypot(x,y);
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Walk(Pixel warp,Pixel motion,float scale=1.f)
    {
        // Put the glass centre at a pixel centre for an independent readback.
        const Packet c{{.5f/side,.5f/side,0,1},{.5f/side,.5f/side,0,0},{0,0,0,.012f},{0,1,scale,4},
                       {2,3,1,0},warp,motion};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Paths(float mode=1.f,float radiance=1.f,float eye=0.f)
    {
        const Packet c{{.5f/side,.5f/side,0,1},{.5f/side,.5f/side,0,0},{eye,0,0,.012f},{mode,1,1,radiance},
                       {2,3,6,0},{.2f,.2f,0,8},{1,0,0,0}};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    Frame Registration(float lensX,float lensY,float walkX,float walkY,float scale,float zoom)
    {
        // Put the control ray on a pixel centre, with a different UV in the PiP.
        const Packet c{{lensX,lensY,0,1},{.5f/128.f,-.5f/128.f,.03125f,-.03125f},
            {0,0,0,.012f},{0,1,scale,6.85f},{2,zoom,walkX,walkY}};
        context->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
        return Draw();
    }

    // Exercise the real pixel entry points, including code above and below ads_lens.
    // The test triangle supplies a planar ocular. No changes to the shaders on disk.
    void CheckIsolation(const char* name)
    {
        const auto file = std::filesystem::path(__FILE__).parent_path().parent_path() /
            "Game/Resources_SoC_1.0006/gamedata/shaders/r3" / name;
        ComPtr<ID3DBlob> code, diag;
        const HRESULT hr = D3DCompileFromFile(file.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "main","ps_5_0",0,0,code.GetAddressOf(),diag.GetAddressOf());
        if (FAILED(hr) && diag) throw std::runtime_error(static_cast<const char*>(diag->GetBufferPointer()));
        RequireHR(hr);
        ComPtr<ID3D11ShaderReflection> reflection;
        RequireHR(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_ID3D11ShaderReflection,
            reinterpret_cast<void**>(reflection.GetAddressOf())));
        const auto vertex = CompileLens(R"(
struct Out {
    float4 h : SV_Position; float2 uv : TEXCOORD0;
    float3 wp : POSITION0; float3 wt : TANGENT0; float3 wb : BINORMAL0; float3 wn : NORMAL0;
    float3 vp : POSITION1; float3 vt : TANGENT1; float3 vb : BINORMAL1; float3 vn : NORMAL1;
};
Out main(uint id : SV_VertexID)
{
    Out o;
    float2 uv = float2((id<<1)&2,id&2);
    o.uv = uv;
    o.h = float4(uv*float2(2,-2)+float2(-1,1),0,1);
    o.wp = o.vp = float3((uv-.5)*float2(.03,-.03),.105);
    o.wt = o.vt = float3(1,0,0);
    o.wb = o.vb = float3(0,-1,0);
    o.wn = o.vn = float3(0,0,-1);
    return o;
}
)","vs_5_0");
        RequireHR(device->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,vs.ReleaseAndGetAddressOf()));
        RequireHR(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,ps.ReleaseAndGetAddressOf()));
        context->VSSetShader(vs.Get(),nullptr,0);
        context->PSSetShader(ps.Get(),nullptr,0);
        const auto slot = [&](const char* key) {
            D3D11_SHADER_INPUT_BIND_DESC d{};
            RequireHR(reflection->GetResourceBindingDescByName(key,&d));
            return d.BindPoint;
        };
        Frame scene(side*side);
        for (unsigned y=0;y<side;++y)
            for (unsigned x=0;x<side;++x)
                scene[y*side+x] = {.15f+.8f*float(x)/side,(x&1) ? 0.f : .85f,.2f+.6f*float(y)/side,1.f};
        D3D11_TEXTURE2D_DESC desc{};
        output->GetDesc(&desc);
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const D3D11_SUBRESOURCE_DATA data{scene.data(),side*UINT(sizeof(Pixel)),0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> source;
        RequireHR(device->CreateTexture2D(&desc,&data,texture.GetAddressOf()));
        RequireHR(device->CreateShaderResourceView(texture.Get(),nullptr,source.GetAddressOf()));
        context->PSSetShaderResources(slot("s_prev_frame"),1,source.GetAddressOf());
        context->PSSetShaderResources(slot("s_tonemap"),1,source.GetAddressOf());
        auto* shared = reflection->GetConstantBufferByName("static_globals");
        D3D11_SHADER_BUFFER_DESC sharedLayout{};
        RequireHR(shared->GetDesc(&sharedLayout));
        std::vector<unsigned char> camera(sharedLayout.Size);
        const auto configure = [&](const char* key,Pixel value) {
            D3D11_SHADER_VARIABLE_DESC d{};
            RequireHR(shared->GetVariableByName(key)->GetDesc(&d));
            if (d.Size > sizeof(value) || d.StartOffset+d.Size > sharedLayout.Size) throw std::runtime_error(key);
            std::memcpy(camera.data()+d.StartOffset,&value,d.Size);
        };
        configure("screen_res",{128,128,1.f/128.f,1.f/128.f});
        configure("ogse_c_screen",{35,1,1,0});
        configure("L_sun_dir_w",{0,-1,0,0});
        D3D11_BUFFER_DESC scb{};
        scb.ByteWidth = sharedLayout.Size;
        scb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        const D3D11_SUBRESOURCE_DATA init{camera.data(),0,0};
        ComPtr<ID3D11Buffer> sharedBuffer;
        RequireHR(device->CreateBuffer(&scb,&init,sharedBuffer.GetAddressOf()));
        context->PSSetConstantBuffers(slot("static_globals"),1,sharedBuffer.GetAddressOf());
        auto* globals = reflection->GetConstantBufferByName("$Globals");
        D3D11_SHADER_BUFFER_DESC layout{};
        RequireHR(globals->GetDesc(&layout));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = layout.Size;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> buffer;
        RequireHR(device->CreateBuffer(&cb,nullptr,buffer.GetAddressOf()));
        context->PSSetConstantBuffers(slot("$Globals"),1,buffer.GetAddressOf());
        const auto render = [&](float phase,float decentre,bool legacy,float walkX=0.f,bool direct=false,float extent=1.f,
                                int level=4,pipads::PupilTravel travel={},bool turning=false,int transmission=100) {
            std::vector<unsigned char> bytes(layout.Size);
            const auto put = [&](const char* key,Pixel value) {
                D3D11_SHADER_VARIABLE_DESC d{};
                RequireHR(globals->GetVariableByName(key)->GetDesc(&d));
                if (d.Size != sizeof(value) || d.StartOffset+d.Size > layout.Size) throw std::runtime_error(key);
                std::memcpy(bytes.data()+d.StartOffset,&value,sizeof(value));
            };
            put("m_hud_params",{1,85,0,30});
            put("s3ds_param_1",{2,4,legacy ? .2f : 1.f,0});
            put("s3ds_param_2",{0,0,0,direct ? 4.f : 1.f});
            using pipdlssg::PipLensSlot;
            const auto material = [&](const char* key, PipLensSlot slotId, Pixel value) {
                pipdlssg::PipAdsMaterial(slotId,phase>0,value.r,value.g,value.b);
                put(key,value);
            };
            material("s3ds_param_3",PipLensSlot::Surface,{0,0,legacy ? 1.f : 0.f,legacy ? .3f : .005f});
            material("s3ds_param_4",PipLensSlot::Tint,{legacy ? .1f : 1.f,1,legacy ? .2f : 1.f,legacy ? 18.f : 0.f});
            material("s3ds_pip_params",PipLensSlot::Projection,{1,direct ? 1.f : 2.f,1,1.5f});
            put("pip_ads_capture",{.5f*extent,.5f*extent,1,1});
            put("mark_number",{0,legacy ? 2.f : 0.f,.2f,0});
            put("pip_lens_clamp_rect",turning ? Pixel{0,0,-1,-1} : Pixel{0,0,1,1});
            put("pip_ads_meta",{0,1,0,4});
            put("pip_ads_warp",{.2f,.2f,0,8});
            put("pip_ads_motion",{1,0,0,turning ? 8.f : 0.f});
            put("pip_ads_stage",direct ? Pixel{0,3,pipads::PupilPower(level),.18f} : Pixel{0,1,walkX,0});
            const auto overflow = travel.ForPreset(level);
            put("pip_ads_pupil_extra",{overflow.x,overflow.y,overflow.closing,turning ? std::abs(decentre) : 0.f});
            put("pip_scope_light_loss",{(100-transmission)/100.f,0,0,0});
            put("pip_ads_eye",{0,0,0,phase});
            put("pip_ads_track",{decentre,0,0,.01f});
            put("pip_ads_objective",direct ? Pixel{.5f+(turning ? 25*decentre : 0.f),.5f,.105f,1} : Pixel{});
            if (std::strcmp(name,"3dss_reticle.ps")!=0)
            {
                put("pip_eyecup_c",{0,0,0,1.5f});
                put("pip_eyecup_p",legacy ? Pixel{2.4f,0,1,.1f} : Pixel{0,0,0,.3f});
            }
            ID3D11ShaderResourceView* inside = legacy ? source.Get() : nullptr;
            context->PSSetShaderResources(slot("s_inside"),1,&inside);
            context->PSSetShaderResources(slot("s_dirt"),1,&inside);
            context->UpdateSubresource(buffer.Get(),0,nullptr,bytes.data(),0,0);
            return Draw();
        };
        const auto change = [](const Frame& a,const Frame& b) {
            float peak = 0.f;
            for (size_t i=0;i<a.size();++i)
                peak = std::max({peak,std::abs(a[i].r-b[i].r),std::abs(a[i].g-b[i].g),
                    std::abs(a[i].b-b[i].b),std::abs(a[i].a-b[i].a)});
            return peak;
        };
        const auto directOpen = render(1,0,false,0,true);
        const auto directBlack = render(1,.005f,false,0,true);
        const auto previous = render(1,0,false,0,true,1,4,{},false,90);
        CHECK_NEAR(previous[64*side+64].g,.90f*directOpen[64*side+64].g,.0001f);
        // Alternating one-texel columns, all three production shaders.
        // Also sample a smaller unscaled rectangle inside the same texture.
        const auto sub = render(1,0,false,0,true,.5f);
        for (int level : {1,2,3,4})
        {
            const float x = level <= 2 ? .006f : .002f;
            const auto before = render(1,x,false,0,true,1,level);
            const auto after = render(1,x,false,0,true,1,level,{.020f,0});
            CHECK(change(before,directBlack) > .001f);
            CHECK_EQ(change(after,level <= 2 ? directBlack : before),0.f);
        }
        for (unsigned x=61; x<=66; ++x)
        {
            const float g = directOpen[64*side+x].g;
            CHECK((x&1) ? g < .03f : g > .55f);
            CHECK_NEAR(g,sub[64*side+x].g,.03f);
        }
        std::printf("[PipNative] %s green=%.5f/%.5f crop=%.5f/%.5f\n",name,
            directOpen[64*side+64].g,directOpen[64*side+65].g,sub[64*side+64].g,sub[64*side+65].g);
        CHECK(directBlack[64*side+64].g < .001f);
        CHECK_NEAR(change(directOpen,render(1,0,true,0,true)),0.f,.000001f);
        CHECK_NEAR(change(directBlack,render(1,.005f,true,0,true)),0.f,.000001f);
        const auto open = render(1,0,false);
        const auto closed = render(1,.03f,true);
        const float aligned = change(open,render(1,0,true));
        const float partial = change(render(.72f,.004f,false),render(.72f,.004f,true));
        const float blackout = change(closed,render(1,.03f,false));
        // Positive control: the same switches must affect the previous optical path.
        const float control = change(render(-1,0,false),render(-1,0,true));
        std::printf("[PipIsolation] %s aligned=%g partial=%g closed=%g legacy=%g\n",name,aligned,partial,blackout,control);
        CHECK(open[64*side+64].g > .4f);
        CHECK(closed[64*side+64].g < .001f);
        CHECK(control > .01f);
        const float travel = change(open,render(1,0,false,.015625f));
        CHECK(travel > .001f);
        CHECK_NEAR(change(closed,render(1,.03f,false,.015625f)),0.f,.000001f);
        std::printf("[PipRegistration] %s open_delta=%g\n",name,travel);
        CHECK_NEAR(aligned,0.f,.000001f);
        CHECK_NEAR(partial,0.f,.000001f);
        CHECK_NEAR(blackout,0.f,.000001f);

        // Moving objective, linear sampler and the actual ADS sentinel.
        // Poison only texels outside the valid top-left quarter. Keep the
        // exposure texture independent of the test capture.
        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        ComPtr<ID3D11SamplerState> linear;
        RequireHR(device->CreateSamplerState(&sampler,linear.GetAddressOf()));
        context->PSSetSamplers(slot("smp_rtlinear"),1,linear.GetAddressOf());
        context->PSSetSamplers(slot("smp_base"),1,linear.GetAddressOf());
        const auto bind = [&](const char* key,const Frame& pixels) {
            const D3D11_SUBRESOURCE_DATA content{pixels.data(),side*UINT(sizeof(Pixel)),0};
            ComPtr<ID3D11Texture2D> tex;
            ComPtr<ID3D11ShaderResourceView> srv;
            RequireHR(device->CreateTexture2D(&desc,&content,tex.GetAddressOf()));
            RequireHR(device->CreateShaderResourceView(tex.Get(),nullptr,srv.GetAddressOf()));
            context->PSSetShaderResources(slot(key),1,srv.GetAddressOf());
        };
        Frame mark(side*side);
        for (unsigned y=16;y<112;++y)
            for (unsigned x=16;x<112;++x)
                if (x==63 || x==64 || y==63 || y==64)
                    mark[y*side+x] = {1,.1f,.1f,1};
        const auto turn = [&](float x) { return render(1,x,false,0,true,.5f,2,{},true); };
        const auto blank = turn(.003f);
        bind("s_base",mark);
        CHECK(change(blank,turn(.003f)) > .01f);
        Frame crop(side*side,Pixel{.6f,.6f,.6f,1});
        Frame poison = crop;
        for (unsigned y=0;y<side;++y)
            for (unsigned x=0;x<side;++x)
                if (x >= side/2 || y >= side/2) poison[y*side+x] = {20,0,18,1};
        for (float x : {-.005f,-.003f,0.f,.003f,.005f,.03f})
        {
            bind("s_prev_frame",crop);
            const auto clean = turn(x);
            bind("s_prev_frame",poison);
            CHECK_NEAR(change(clean,turn(x)),0.f,.00001f);
            if (x==.003f) CHECK(change(clean,blank) > .01f);
        }
    }

    void CheckSmaaDiscard()
    {
        const auto file = std::filesystem::path(__FILE__).parent_path().parent_path() /
            "Game/Resources_SoC_1.0006/gamedata/shaders/common/smaa.h";
        std::ifstream input(file);
        if (!input) throw std::runtime_error("Missing SMAA header");
        std::ostringstream body;
        body << R"(
#define SMAA_HLSL_4
#define SMAA_PRESET_ULTRA
#define SMAA_RT_METRICS float4(1./128,1./128,128,128)
Texture2D scene : register(t0);
)" << input.rdbuf() << R"(
float4 main(float4 pixel : SV_Position) : SV_Target
{
    float2 uv = pixel.xy/128.;
    float4 offsets[3];
    offsets[0] = uv.xyxy - float4(1,0,0,1)/128.;
    offsets[1] = uv.xyxy + float4(1,0,0,1)/128.;
    offsets[2] = uv.xyxy - float4(2,0,0,2)/128.;
    return float4(SMAAColorEdgeDetectionPS(uv,offsets,scene),0,0);
}
)";
        const auto code = CompileLens(body.str(),"ps_5_0");
        RequireHR(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,ps.ReleaseAndGetAddressOf()));
        context->PSSetShader(ps.Get(),nullptr,0);
        D3D11_TEXTURE2D_DESC desc{};
        output->GetDesc(&desc);
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Frame scene(side*side);
        for (unsigned y=0;y<side;++y)
            for (unsigned x=side/2;x<side;++x) scene[y*side+x] = {1,1,1,1};
        const D3D11_SUBRESOURCE_DATA data{scene.data(),side*UINT(sizeof(Pixel)),0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> source;
        RequireHR(device->CreateTexture2D(&desc,&data,texture.GetAddressOf()));
        RequireHR(device->CreateShaderResourceView(texture.Get(),nullptr,source.GetAddressOf()));
        context->PSSetShaderResources(0,1,source.GetAddressOf());
        const unsigned edge = (side/2)*side+side/2;
        const float first = Draw()[edge].r;
        std::fill(scene.begin(),scene.end(),Pixel{});
        context->UpdateSubresource(texture.Get(),0,nullptr,scene.data(),side*UINT(sizeof(Pixel)),0);
        const float stale = Draw(false)[edge].r;
        const float clean = Draw(true)[edge].r;
        std::printf("[PipSmaa] edge=%.1f stale=%.1f cleared=%.1f\n",first,stale,clean);
        CHECK_EQ(first,1.f);
        CHECK_EQ(stale,1.f);
        CHECK_EQ(clean,0.f);
    }

    Frame Draw(bool erase=true)
    {
        const float clear[4]{};
        if (erase) context->ClearRenderTargetView(view.Get(),clear);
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

TEST(PipOptics, SmaaDiscardNeedsPerViewClear)
{
    OpticsProbe probe;
    probe.CheckSmaaDiscard();
}

TEST(PipOptics, FocusCoversTheGlassWithoutFilteringInkOrStops)
{
    OpticsProbe probe;
    const auto sharp = probe.Focus(6,0);
    const auto tail = probe.Focus(6,.05f);
    const auto motion = probe.Focus(6,3);
    const auto blurred = probe.Focus(6,8);
    const auto flat = probe.Focus(7,0);
    const auto flatBlur = probe.Focus(7,8);
    const auto ink = probe.Focus(8,8);
    const auto black = probe.Focus(8,8,.03f);
    const auto recovered = probe.Focus(6,0);
    float base[4]{}, normal[4]{}, soft[4]{};
    for (unsigned y=0;y<side;++y)
        for (unsigned x=0;x<side;++x)
        {
            const unsigned i = y*side+x;
            const float dx = float(x)-63.5f, dy = float(y)-63.5f;
            const float r = std::sqrt(dx*dx+dy*dy)/64.f;
            const int band = r < .30f ? 0 : r < .65f ? 1 : r < .85f ? 2 : 3;
            if (r < .95f)
            {
                base[band] += std::abs(sharp[i].g-flat[i].g);
                normal[band] += std::abs(motion[i].g-flat[i].g);
                soft[band] += std::abs(blurred[i].g-flatBlur[i].g);
            }
            CHECK_NEAR(flat[i].g,flatBlur[i].g,.0001f);
            CHECK_EQ(blurred[i].a,sharp[i].a);
            CHECK_EQ(tail[i].g,sharp[i].g);
            CHECK_EQ(recovered[i].g,sharp[i].g);
            CHECK_EQ(black[i].r,0.f);
            if (x==64 && r<.9f) CHECK_NEAR(ink[i].r,.8f,.00001f);
        }
    for (int band=0;band<4;++band)
    {
        CHECK(base[band] > 1.f);
        CHECK(normal[band] < base[band]);
        CHECK(soft[band] < normal[band]);
        CHECK(soft[band] < base[band]*.9f);
        std::printf("[PipMotion] band=%d contrast %.3f -> %.3f\n",band,base[band],normal[band]);
        std::printf("[PipFocus] band=%d contrast %.3f -> %.3f\n",band,base[band],soft[band]);
    }
}

TEST(PipOptics, TransmissionScalesTheSceneIndependentlyOfPupilAndInk)
{
    OpticsProbe probe;
    constexpr unsigned centre = 64*side+64;
    const auto reference = probe.Focus(8,0,.002f);
    for (int percent : {100,90,50,0})
    {
        const auto flat = probe.Focus(7,0,0,percent);
        CHECK_NEAR(flat[centre].g,.5f*percent/100.f,.00001f);
        const auto ink = probe.Focus(8,0,.002f,percent);
        CHECK_NEAR(ink[centre].r,.8f,.00001f);
        for (size_t i=0;i<ink.size();++i)
            CHECK_EQ(ink[i].a,reference[i].a);
    }
}

TEST(PipOptics, RenderLensWithWarp)
{
    OpticsProbe probe;
    const auto at = [](const Frame& data,unsigned x,unsigned y=64u){ return data[y*side+x]; };
    const auto clear = probe.Render(0);
    const auto middle = at(clear,64);
    CHECK_NEAR(middle.g,64.5f/side,.0001f);
    CHECK_NEAR(middle.r,middle.g,.00001f);
    CHECK_NEAR(middle.b,middle.g,.00001f);
    CHECK_NEAR(middle.a,1.f,.00001f);
    CHECK(at(clear,123).g < at(clear,118).g);
    const auto native1 = probe.Render(0,0,0,1,1);
    const auto native7 = probe.Render(0,0,0,1,7);
    CHECK_NEAR(at(native1,64).g,at(native7,64).g,.00001f);
    // Changing the pupil model must not introduce another colour split.
    const auto spread = [&](const Frame& data) {return at(data,106).r-at(data,106).b;};
    CHECK_NEAR(spread(native7),spread(native1),.00001f);
    const auto wide = probe.Render(1,.006f,0,1,1);
    const auto narrow = probe.Render(1,.006f,0,1,7);
    CHECK(at(narrow,64).a < at(wide,64).a);
    std::printf("[PipPower] fixed digital=1 capture=1/7 pupil=%.4f/%.4f split=%.6f/%.6f\n",
        at(wide,64).a,at(narrow,64).a,spread(native1),spread(native7));
    const auto right = probe.Render(1,.006f);
    const auto left = probe.Render(1,-.006f);
    CHECK(at(right,96).a > at(right,31).a);
    CHECK_NEAR(at(right,96).a,at(left,31).a,.001f);
    const auto entering = probe.Render(1,0,0,.60f,4,.5f);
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
    CHECK(closed(probe.Render(1,0,0,.18f,4,0)));
    CHECK(closed(probe.Render(1,0,0,.90f,4,0)));
    CHECK_NEAR(at(probe.Render(1,0,0,.60f,4,1),64).a,1.f,.00001f);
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
    // The old 16-tap fold fabricated a second bright blue arc from this
    // isolated emitter. Neither sector should receive it through the new rays.
    CHECK_EQ(r,0u);
    CHECK_EQ(l,0u);
    CHECK_EQ(sector(blueR,false),0u);
    CHECK_EQ(sector(blueL,true),0u);
    const auto mirrored = probe.Render(5);
    CHECK_EQ(sector(mirrored,true),0u);
    CHECK(at(mirrored,84).b > .5f && at(mirrored,43).b < .001f);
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
TEST(PipOptics, ReferenceCaptureCoordinates)
{
    OpticsProbe probe;
    const auto f = probe.Paths();
    // Independent evaluation of the active reference optical instructions
    // (neutral eye, radius 64 px). Coordinates relative to the aiming mark.
    const auto expect = [&](int x,int y,Pixel ref) {
        const auto p=f[(64+y)*side+64+x];
        CHECK_NEAR(p.r,ref.r,.00002f);
        CHECK_NEAR(p.g,ref.g,.00002f);
        CHECK_NEAR(p.b,ref.b,.00002f);
        CHECK_NEAR(p.a,ref.a,.00002f);
    };
    expect(0,0,{.5f,.5f,.5f,.5f});
    expect(16,0,{.62642974f,.50000107f,.62642974f,.50000107f});
    expect(32,0,{.75809479f,.50001800f,.75809479f,.50001800f});
    expect(48,0,{.88084656f,.50010574f,.88084656f,.50010574f});
    expect(52,0,{.90577859f,.50014257f,.90576297f,.50014257f});
    expect(56,0,{.91835451f,.50020200f,.91652185f,.50020605f});
    expect(60,0,{.87173367f,.50036371f,.85716498f,.50039226f});
    expect(62,0,{.82868361f,.50046343f,.80445004f,.50050819f});
    expect(-58,0,{.09174502f,.50056475f,.09803155f,.50059402f});
    expect(36,44,{.76378936f,.82292169f,.76170635f,.82039249f});
    expect(0,59,{.49976271f,.89431214f,.49974656f,.88434577f});
}

TEST(PipOptics, InnerLightFollowsScene)
{
    OpticsProbe probe;
    const auto lit=probe.Paths(2,1);
    const auto dim=probe.Paths(2,.2f);
    const auto dark=probe.Paths(2,0);
    const auto black=probe.Paths(2,1,.012f);
    const unsigned edge=64*side+122;
    const auto p=lit[edge];
    CHECK(p.b > p.r && p.b > p.g && p.b < .12f);
    CHECK(p.b > 3*lit[64*side+64].b);
    CHECK(p.b > dim[edge].b && dim[edge].b > 0);
    CHECK_EQ(dark[edge].b,0.f);
    CHECK_EQ(black[edge].b,0.f);
    std::printf("[PipCoating] lit=%.6f/%.6f/%.6f dim=%.6f dark=%.6f black=%.6f\n",
        p.r,p.g,p.b,dim[edge].b,dark[edge].b,black[edge].b);
}

TEST(PipOptics, SoftPupilAtSmallDecentre)
{
    OpticsProbe probe;
    const auto area = [&](float offset, float radius, float power)
    {
        const auto clear = probe.Render(1,0,0,1,power,1,radius);
        const auto dim = probe.Render(1,offset,0,1,power,1,radius);
        int visible = 0, dark = 0, gradient = 0;
        for (size_t i=0;i<clear.size();++i)
        {
            if (clear[i].a < .05f) continue;
            const float light = dim[i].a/clear[i].a;
            ++visible;
            if (light <= .50f) ++dark;
            if (light > .10f && light < .90f) ++gradient;
        }
        CHECK(visible > 0);
        const float fraction = float(dark)/float(visible);
        const float centre = dim[64*side+64].a;
        std::printf("[PipCoverage] R=%.2f offset=%.2f loss50=%.3f soft=%.3f centre=%.3f\n",
            radius*1000.f,offset*1000.f,fraction,float(gradient)/float(visible),centre);
        if (offset == .0035f)
        {
            CHECK(centre > .5f);
            CHECK(gradient > visible/3);
        }
        return fraction;
    };
    for (float radius : {.01001f,.01207f})
    {
        const float power = radius < .011f ? 3.39f : 6.85f;
        const float slightOffset = area(.001f,radius,power);
        const float correction = area(.0035f,radius,power);
        const float stride = area(.0065f,radius,power);
        CHECK(slightOffset < correction && correction < stride);
        CHECK(correction > .35f && correction < .60f);
    }
}

TEST(PipOptics, SoftStopOnTurningSide)
{
    OpticsProbe probe;
    const pipads::StockGeometry g{};
    for (bool vertical : {false,true})
        for (int sign : {-1,1})
            for (bool mirror : {false,true})
            {
                pipads::Pose p{};
                if (vertical) p.stockPitch = .032f*float(sign);
                else p.stockYaw = .032f*float(sign);
                const auto swing = pipads::RifleMotion(p,g,1.f,1.f).swing;
                const auto follow = pipads::EyeFromStock(p,g,1.f,1.f);
                const auto optics = pipads::RegisterTurn(swing,follow*(-1.f),follow,1.f,1.f);
                const auto u = swing.i*(mirror ? -1.f : 1.f);
                const auto v = swing.j*(-1.f);
                const auto centre = swing.Move({0.f,0.f,.167f})-follow;
                const auto biased = centre+optics.correction;
                const auto virtualEye = swing.c-follow+optics.correction;
                pipads::PupilTracker state{};
                state.Update({0.f,0.f,.167f},{},1.f,1.f/60.f);
                const auto eye = state.Update({biased.Dot(u),biased.Dot(v),centre.Dot(swing.k)},
                    {virtualEye.Dot(u),virtualEye.Dot(v),virtualEye.Dot(swing.k)},1.f,1.f/60.f);
                const auto f = probe.Render(mirror ? 5.f : 1.f,eye.u,eye.depth,1.f,6.85f,1.f,.01207f,eye.v);
                const auto alpha = [&](int distance) {
                    const size_t index = size_t(64+sign*distance);
                    return f[vertical ? index*side+64 : 64*side+index].a;
                };
                int soft = 0, hard = 0;
                for (int i=1;i<=63;++i)
                {
                    if (alpha(i) > .05f && alpha(i) < .95f) ++soft;
                    if (alpha(-i) > .05f && alpha(-i) < .95f) ++hard;
                }
                std::printf("[PipStops] axis=%s sign=%d mirror=%d gradient_px=%d opposite_px=%d\n",
                    vertical ? "pitch" : "yaw",sign,int(mirror),soft,hard);
                CHECK(soft > hard);
                CHECK(alpha(32) < alpha(-32));
                CHECK(alpha(-50) > alpha(-63));
                CHECK_EQ(optics.image.x,0.f);
                CHECK_EQ(optics.image.y,0.f);
            }
}

TEST(PipOptics, RegisteredImageAndInk)
{
    OpticsProbe probe;
    for (float mesh : {-.13f,.13f})
        for (int shift : {-2,0,2})
            for (float scale : {.625f,1.f})
                for (float zoom : {1.f,1.5f})
                {
                    const float x = float(shift)/float(side);
                    const auto f = probe.Registration(mesh,-mesh*.25f,x,-x,scale,zoom);
                    const auto& px = f[size_t(63-shift)*side+size_t(64+shift)];
                    CHECK_NEAR(px.r,.5f,.00002f);
                    CHECK_NEAR(px.g,.5f,.00002f);
                    CHECK_NEAR(px.b,.5f+scale*.03125f,.00002f);
                    CHECK_NEAR(px.a,.5f-scale*.03125f,.00002f);
                    if (shift)
                    {
                        const auto& prior = f[63*side+64];
                        CHECK((px.b-prior.b)*x > 0.f && (px.a-prior.a)*x < 0.f);
                    }
                }
}

TEST(PipOptics, DirectPupilIsIndependentOfHistory)
{
    const pipads::LensSample first{.010f,-.020f,.097f}, shift{-.003f,.002f,.004f};
    pipads::PupilTracker state{};
    state.Update(first,{},1.f,1.f/60.f);
    state.Update(first,shift,1.f,1.f/60.f);
    for (bool seated : {false,true})
    {
        const auto eye = state.Direct(first,shift,seated ? 1.f : .41f,seated);
        CHECK_EQ(state.seated,seated);
        CHECK_NEAR(eye.u,.003f,.000001f);
        CHECK_NEAR(eye.v,-.002f,.000001f);
        CHECK_NEAR(eye.depth,.004f,.000001f);
        CHECK_EQ(state.vx,0.f);
        CHECK_EQ(state.vy,0.f);
    }
    const auto rest = state.Direct({.021f,.005f,.099f},{},1.f,true);
    CHECK_EQ(rest.u,0.f);
    CHECK_EQ(rest.v,0.f);
    CHECK_EQ(rest.depth,0.f);
    pipads::PupilTracker reacquired{};
    const auto now = reacquired.Direct({.021f,.005f,.099f},shift,1.f,true);
    CHECK_NEAR(now.u,.003f,.000001f);
    CHECK_NEAR(now.v,-.002f,.000001f);
    const auto legacy = state.Update(first,{},1.f,1.f/60.f);
    CHECK_EQ(legacy.u,0.f);
    CHECK_EQ(legacy.v,0.f);
    CHECK_NEAR(legacy.depth,0.f,.000001f);
}

TEST(PipOptics, DirectStopsAndSensitivity)
{
    OpticsProbe probe;
    const auto at = [](const Frame& data,unsigned x) { return data[64*side+x]; };
    const auto black = [](const Frame& data) {
        for (const auto& px : data)
            if (std::abs(px.r)+std::abs(px.g)+std::abs(px.b)+std::abs(px.a) > .00001f)
                return false;
        return true;
    };
    const float mm = .001f*.105f/.1016f;
    float previous = 2.f;
    for (float power : {1.f,1.81712f,3.30193f,6.f})
    {
        const auto image = probe.Direct(power,3.f*mm);
        const auto centre = at(image,64);
        CHECK(centre.a < previous);
        if (centre.a > .001f) CHECK_NEAR(centre.g,1.f,.00001f); // lit ink
        previous = centre.a;
        CHECK_NEAR(at(probe.Direct(power,0.f),64).a,1.f,.00001f);
    }
    CHECK_NEAR(previous,0.f,.00001f);
    CHECK(!black(probe.Direct(1.f,4.5f*mm)));
    CHECK(black(probe.Direct(3.30193f,4.5f*mm)));
    CHECK(black(probe.Direct(6.f,4.5f*mm)));
    CHECK(black(probe.Direct(1.f,0.f,0.f,.06f)));
    CHECK(black(probe.Direct(1.f,0.f,0.f,-.045f)));
    CHECK(black(probe.Direct(1.f,0.f,0.f,0.f,true,false,0.f)));

    for (bool mirror : {false,true})
    {
        const auto right = probe.Direct(1.f,6.f*mm,0,0,true,mirror);
        const auto left = probe.Direct(1.f,-6.f*mm,0,0,true,mirror);
        const auto fallback = probe.Direct(1.f,6.f*mm,0,0,false,mirror);
        CHECK(at(right,92).a < at(right,35).a);
        float soft = 0.f, sharp = 0.f;
        for (unsigned d=29;d<=51;++d)
        {
            soft = (std::max)(soft,at(right,64+d).a-at(right,70+d).a);
            sharp = (std::max)(sharp,at(right,63-d).a-at(right,57-d).a);
        }
        CHECK(sharp > soft);
        for (unsigned x=0;x<side;++x)
        {
            CHECK_NEAR(at(right,x).a,at(left,127-x).a,.001f);
            CHECK_NEAR(at(right,x).a,at(fallback,x).a,.001f);
        }
    }
}

TEST(PipOptics, ReferencePupilAndMovingObjective)
{
    OpticsProbe probe;
    // Slop-Ray 51b9a3a4, selected_cb.bin, Razor 1.817x, reference ocular
    // alpha read back on WARP at row 193/384. Samples 3*x+1 match row
    // 64 in this probe. Eye relative to the carried frame estimated from
    // SRADS 20261231_113021, objective from SVP-AIM. Normalize by the
    // centre for shape, then check absolute alpha and green after the
    // 1/2.2 transfer. OGSR retains its 2.76 mm eye vs 2.50 in the log.
    struct Sample { float x,y,z,mx,my,alpha,green,light[6]; };
    const Sample samples[] = {
        {-.003485216f,-.00001842f,-.00019506f,-.16361f,-.0079f,.43369f,.65602f,
            {.1546f,.4288f,.6569f,1.0300f,.5383f,.2134f}}, // 21253
        {-.004246186f,-.00001573f,-.00027259f,-.19834f,-.00773f,.16203f,.41306f,
            {.0070f,.1793f,.4955f,.7765f,.0781f,0}},       // 21297
        {-.002032531f,.00001158f,-.00008173f,-.09708f,-.0066f,.83270f,.90207f,
            {.5590f,.7520f,.8599f,1.0869f,1.0165f,.8420f}} // 21330
    };
    for (const auto& s : samples)
    {
        const auto frame = probe.Turn(s.x,s.y,s.z,s.mx,s.my);
        const Pixel* row = frame.data()+64*side;
        CHECK_NEAR(row[64].r,.5f+.5f/side-.5f*s.mx,.00001f);
        CHECK_NEAR(row[64].g,.5f+.5f/side-.5f*s.my,.00001f);
        CHECK_NEAR(row[64].b,s.alpha,.012f);
        CHECK_NEAR(row[64].a,s.green,.012f);
        unsigned i=0;
        for (unsigned x : {31u,43u,51u,78u,94u,105u})
            CHECK_NEAR(row[x].b/row[64].b,s.light[i++],.018f);
    }
}

TEST(PipOptics, TurnClosureAndReturn)
{
    OpticsProbe probe;
    for (int level : {1,2,3,4})
    {
        const float unit = .0105f*.08426f/.1016f*(24.f/pipads::PupilPower(level)+2.76f)/26.76f;
        const float oldCutoff = (.59f+.285f)*unit;
        const float sweep = 1.5f*unit;
        for (int direction=0;direction<8;++direction)
        {
            const float theta = float(direction)*.7853981634f;
            const float dx = std::cos(theta), dy = std::sin(theta);
            double sums[11]{};
            for (int step=0;step<=20;++step)
            {
                const int i = step<=10 ? step : 20-step;
                const float t = .1f*float(i);
                const auto f = probe.Turn(dx*t*sweep,dy*t*sweep,0,.2f*dx*t,.2f*dy*t,level);
                double sum = 0;
                for (const auto& px : f)
                {
                    if (px.a < 0 || px.a > 1 || px.b < 0 || px.b > 1)
                        throw std::runtime_error("Turn outside transmission range");
                    sum += px.a+px.b;
                }
                if (step <= 10)
                {
                    sums[i] = sum;
                    if (i) CHECK(sum <= sums[i-1]);
                    if (i == 10) CHECK_EQ(sum,0.);
                }
                else CHECK_EQ(sum,sums[i]);
            }
        }
        // The reference still transmits light beyond the old disc cutoff.
        const auto partial = probe.Turn(oldCutoff,0,0,0,0,level);
        CHECK(partial[64*side+64].a > .1f);
    }
}

TEST(PipOptics, ClassicTurnsCanCloseBothLowPresets)
{
    OpticsProbe probe;
    const auto lit = [](const Frame& data) {
        unsigned count = 0;
        for (const auto& px : data)
            if (px.a > .00001f || px.r > 0.f || px.g > 0.f || px.b > 0.f) ++count;
        return count;
    };
    for (int fps : {30,60,120,240})
        for (bool vertical : {false,true})
            for (float sign : {-1.f,1.f})
            {
                const int steps = 3*fps/10;
                const float dt = 1.f/float(fps);
                pipads::FollowView view;
                for (int i=0; i<=steps; ++i)
                {
                    const float t = sign*1.25f*float(i)/float(steps);
                    view.Update(vertical ? 0.f : t,vertical ? t : 0.f,dt);
                }
                for (int level : {1,2})
                {
                    const int global = pipads::EffectiveProfile(level,0);
                    const int local = pipads::EffectiveProfile(4,level);
                    const auto travel = view.extra.ForPreset(global);
                    CHECK_EQ(travel.x,view.extra.ForPreset(local).x);
                    CHECK_EQ(travel.y,view.extra.ForPreset(local).y);
                    CHECK_EQ(view.extra.ForPreset(pipads::EffectiveProfile(level,3)).x,0.f);
                    CHECK_EQ(view.extra.ForPreset(pipads::EffectiveProfile(level,4)).y,0.f);
                    const float power = pipads::PupilPower(global);
                    const float turn = std::hypot(view.x+travel.x,view.y+travel.y);
                    const auto before = lit(probe.Direct(power,view.x,-view.y,0,true,false,1,{},std::hypot(view.x,view.y)));
                    const auto after = lit(probe.Direct(power,view.x,-view.y,0,true,false,1,travel,turn));
                    CHECK(before > 0u);
                    CHECK_EQ(after,0u);
                    if (sign > 0)
                        std::printf("[PipCap] fps=%d axis=%c preset=%d lit=%u -> %u\n",
                                    fps,vertical ? 'Y' : 'X',level,before,after);
                    if (fps == 120)
                        CHECK_EQ(lit(probe.Direct(power,view.x,-view.y,0,false,true,1,travel,turn)),0u);
                }
            }
}

TEST(PipOptics, FittedPlaneKeepsOneProjectionForAllFragments)
{
    OpticsProbe probe;
    const Pixel mark{.513f,.494f,.105f,1.f};
    for (float slope : {-.024f,.024f})
    {
        const auto frame = probe.Objective(0,0,1,1,.18f,3.f,slope,false,mark);
        for (unsigned y=16; y<112; ++y)
            for (unsigned x=16; x<112; ++x)
            {
                const auto p = frame[y*side+x];
                CHECK_NEAR(p.b,mark.r,.000001f);
                CHECK_NEAR(p.a,mark.g,.000001f);
            }
    }
}

TEST(PipOptics, DirectObjectiveRegistration)
{
    OpticsProbe probe;
    const float reach = (.105f+.18f)/.105f;
    for (float stage : {2.f,3.f})
        for (float power : {1.f,1.81712f,3.30193f,6.f})
            for (float scale : {.625f,1.f})
            {
                const auto f = probe.Objective(reach*4.5f/side,-reach*2.5f/side,scale,power,.18f,stage);
                const auto& p = f[61*side+68];
                CHECK_NEAR(p.r,.5f,.00005f);
                CHECK_NEAR(p.g,.5f,.00005f);
                CHECK_NEAR(p.b,.5f,.00005f);
                CHECK_NEAR(p.a,.5f,.00005f);
                CHECK_NEAR(f[61*side+69].b,.5f+scale/side,.00005f);
            }
    const auto fallback = probe.Objective(.1f,0.f,1.f,6.f,0.f,3.f);
    CHECK_NEAR(fallback[63*side+64].r,.5f,.00005f);
    CHECK_NEAR(fallback[63*side+64].g,.5f,.00005f);
    const auto missing = probe.Objective(.1f,0.f,1.f,6.f,.18f,3.f,0.f,true);
    const auto& centre = missing[63*side+64];
    CHECK_NEAR(centre.r,.5f,.00005f);
    CHECK_NEAR(centre.g,.5f,.00005f);
    CHECK_NEAR(centre.b,.5f+.5f/side,.00005f);
    CHECK_NEAR(centre.a,.5f-.5f/side,.00005f);
    for (float slope : {-.024f,.024f})
    {
        const auto f = probe.Objective(0,0,1,1,.18f,3.f,slope);
        const float dz = .18f/std::sqrt(1.f+slope*slope);
        const float target = .5f+(.105f/.024f)*dz*slope/(.105f+dz);
        for (unsigned x : {46u,64u,81u})
        {
            CHECK_NEAR(f[64*side+x].b,target,.0003f);
            CHECK_NEAR(f[64*side+x].a,.5f,.0003f);
        }
    }
}

TEST(PipOptics, WalkAndSceneStayRegisteredWithDistortion)
{
    OpticsProbe probe;
    for (float scale : {.625f,1.f})
        for (int step : {-48,-35,-22,0,22,35,48})
            for (float master : {0.f,1.f})
            {
                const auto f = probe.Walk({.2f,.2f,0,8},{master,0,step/64.f,0},scale);
                const Pixel p = f[(64+step)*side+64];
                CHECK_NEAR(p.r,.5f,.00005f);
                CHECK_NEAR(p.g,.5f,.00005f);
                CHECK_NEAR(p.b,.5f,.00005f);
                CHECK_NEAR(p.a,.5f,.00005f);
            }
}

TEST(PipOptics, SceneControlsAreSignedAndRespectTheStartRadius)
{
    OpticsProbe probe;
    const auto sample = [&](Pixel settings,float master,int x) {
        const auto f = probe.Walk(settings,{master,0,0,0});
        return f[64*side+64+x].b;
    };
    const auto base = sample({0,0,0,3},1,32);
    CHECK_NEAR(sample({.2f,.2f,0,8},0,32),.75f,.00005f);
    CHECK_NEAR(sample({0,.2f,.6f,1},1,32),base,.00005f);
    CHECK_NEAR(sample({.2f,0,.9f,8},1,32)-base,.25f*.75f*.2f*.25f,.00005f);
    CHECK_NEAR(sample({0,-.2f,0,1},1,32)-base,-.25f*.75f*.2f*.25f,.00005f);
    CHECK(sample({0,.2f,.25f,1},1,32)>sample({0,.2f,.25f,8},1,32));
}

TEST(PipOptics, LegacyLayersDoNotLeakIntoAds)
{
    for (const char* name : {"3dss_reticle.ps","3dss_reticle_pso.ps","3dss_reticle_susat.ps"})
    {
        OpticsProbe fixture;
        fixture.CheckIsolation(name);
    }
}
#endif

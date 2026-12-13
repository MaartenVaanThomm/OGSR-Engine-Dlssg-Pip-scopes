#include "vkwsi.h"
#include "vkwsi_context.h"
#include "draw.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace vkwsi;
using Log = void (__cdecl*)(const char*, ...);
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
bool done;
unsigned gained, lost;
LRESULT CALLBACK yardProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE || (m == WM_KEYDOWN && w == VK_ESCAPE)) { done = true; return 0; }
    if (m == WM_ACTIVATE) {
        if (LOWORD(w) == WA_INACTIVE) ++lost;
        else ++gained;
    }
    if (m == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {240, 180};
        return 0;
    }
    return DefWindowProcA(h,m,w,l);
}
void pump() {
    MSG msg{};
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) done = true;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}
struct Window {
    HWND h;
    LONG_PTR old;
    explicit Window(HWND hwnd): h(hwnd), old(SetWindowLongPtr(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(yardProc))) {
        check(old != 0, "window procedure");
        SetWindowLongPtr(h,GWL_STYLE,WS_OVERLAPPEDWINDOW);
        SetWindowTextA(h,"OGSR   /   R5 Vulkan   /   Rail yard");
        resize(1280,720);
        ShowWindow(h,SW_SHOWNORMAL);
        SetForegroundWindow(h);
        SetActiveWindow(h); SetFocus(h);
        pump();
    }
    void resize(int w, int height) {
        RECT rect{0,0,w,height};
        AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW,FALSE,0);
        check(SetWindowPos(h,HWND_NOTOPMOST,48,48,rect.right-rect.left,rect.bottom-rect.top,
                           SWP_FRAMECHANGED | SWP_NOACTIVATE)!=0,"resize");
        pump();
    }
    ~Window() {
        ShowWindow(h, SW_HIDE);
        SetWindowLongPtr(h,GWLP_WNDPROC,old);
    }
};

struct Capture {
    VkDevice d;
    VkBuffer b{};
    VkDeviceMemory memory{};
    VkDeviceSize bytes{};
    explicit Capture(VkDevice device): d(device) {}
    void record(VkPhysicalDevice gpu, const Frame& f) {
        check(f.format == VK_FORMAT_B8G8R8A8_UNORM, "expected BGRA8");
        bytes=VkDeviceSize(f.extent.width)*f.extent.height*4;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size=bytes;
        bi.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(d,&bi,nullptr,&b)==VK_SUCCESS,"capture buffer");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(d,b,&req);
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(gpu,&props);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize=req.size;
        constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        unsigned i=0;
        while(i<props.memoryTypeCount && (!(req.memoryTypeBits&(1u<<i)) ||
              (props.memoryTypes[i].propertyFlags&flags)!=flags)) ++i;
        check(i<props.memoryTypeCount,"capture memory type");
        ai.memoryTypeIndex=i;
        check(vkAllocateMemory(d,&ai,nullptr,&memory)==VK_SUCCESS && vkBindBufferMemory(d,b,memory,0)==VK_SUCCESS,"capture memory");
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.image=f.image;
        barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        barrier.oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        auto transition=[&] {
            vkCmdPipelineBarrier(f.cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,
                                 0,nullptr,0,nullptr,1,&barrier);
        };
        transition();
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={f.extent.width,f.extent.height,1};
        vkCmdCopyImageToBuffer(f.cmd,f.image,barrier.newLayout,b,1,&copy);
        std::swap(barrier.oldLayout,barrier.newLayout);
        std::swap(barrier.srcAccessMask,barrier.dstAccessMask);
        transition();
    }
    void save(const std::filesystem::path& path) {
        check(vkDeviceWaitIdle(d)==VK_SUCCESS,"readback wait");
        std::ofstream out(path,std::ios::binary);
        void* data=nullptr;
        check(vkMapMemory(d,memory,0,bytes,0,&data)==VK_SUCCESS,"map");
        out.write(static_cast<const char*>(data),static_cast<std::streamsize>(bytes));
        vkUnmapMemory(d,memory);
        out.close();
        check(bool(out),"write capture");
    }
    ~Capture() {
        if (b) { vkDeviceWaitIdle(d); vkDestroyBuffer(d,b,nullptr); }
        if (memory) vkFreeMemory(d,memory,nullptr);
    }
};
}

extern "C" __declspec(dllexport) int __cdecl RunYard(HWND h, const char* command, Log log) noexcept {
    try {
        using namespace vkwsi;
        using Clock = std::chrono::steady_clock;
        const std::string_view args(command);
        const bool test=(args.find("-vk_test")!=std::string_view::npos), bench=(args.find("-vk_bench")!=std::string_view::npos);
        const bool inset=!(args.find("-vk_no_pip")!=std::string_view::npos);
        std::filesystem::path out;
        if (test || bench) {
            wchar_t path[1024]{};
            const auto n=GetEnvironmentVariableW(L"OGSR_VK_OUTPUT",path,1024);
            check(n && n<1024 && !(test && bench),"test configuration");
            out=path;
            check(out.is_absolute() && std::filesystem::is_directory(out) && std::filesystem::is_empty(out),"fresh output required");
        }
        done=false;
        lost=gained=0;
        Window window(h);
        Context ctx;
        Context::Options co;
        co.gpu=(args.find("-vk_amd")!=std::string_view::npos)?1:-1;
        co.validation=test;
        co.log=[&](const std::string& s){log("R5VK %s",s.c_str());};
        if(!ctx.create(co)) throw std::runtime_error(ctx.error());
        Presenter p;
        CreateInfo ci;
        ci.instance=ctx.instance;
        ci.physical=ctx.physical;
        ci.device=ctx.device;
        ci.queue=ctx.queue;
        ci.queueFamily=ctx.family;
        ci.hwnd=h;
        ci.readback=test;
        ci.presentMode=args.find("-vk_fifo")!=std::string_view::npos ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_MAILBOX_KHR;
        ci.log=co.log;
        if(p.create(ci).fatal()) throw std::runtime_error(p.lastError());
        std::unique_ptr<yardvk::Draw> draw;
        struct Drain { VkDevice d; ~Drain(){vkDeviceWaitIdle(d);} };
        VkExtent2D extent{};
        VkFormat format{};
        unsigned i=0;
        const auto start=Clock::now();
        auto last=start;
        std::vector<double> times;
        times.reserve(600);
        const char* names[]={"main.bgra","pip.bgra","repeat.bgra","moved.bgra"};
        {
            Drain drain{ctx.device};
            while(!done) {
                pump();
                if(done) break;
                if(test||bench) check(Clock::now()-start<std::chrono::seconds(100),"timeout");
                Frame f;
                auto result=p.beginFrame(f);
                if(result.fatal()) throw std::runtime_error(p.lastError());
                if(bench) check(result.status==Status::Ok,"benchmark acquire interrupted");
                if(result.status!=Status::Ok && result.status!=Status::Suboptimal) { Sleep(10); continue; }
                if(format!=f.format || extent.width!=f.extent.width || extent.height!=f.extent.height) {
                    check(vkDeviceWaitIdle(ctx.device)==VK_SUCCESS,"resize wait");
                    extent=f.extent;
                    format=f.format;
                    log("R5VK extent %u %u",extent.width,extent.height);
                    draw=std::make_unique<yardvk::Draw>(ctx.physical,ctx.device,format,extent);
                }
                const bool capture=test && i<4;
                if(capture || bench) check(extent.width==1280 && extent.height==720,"unexpected resolution");
                draw->record(f.cmd,f.view,capture?(i==3?120:0):i%600,capture?(i==1||i==2):inset);
                Capture read(ctx.device);
                if(capture) read.record(ctx.physical,f);
                result=p.endFrame(f);
                if(result.fatal()) throw std::runtime_error(p.lastError());
                if(bench) check(result.status==Status::Ok,"benchmark present interrupted");
                if(result.status==Status::OutOfDate) { check(!bench,"benchmark interrupted"); continue; }
                if(capture) read.save(out/names[i]);
                const auto now=Clock::now();
                if(bench && i>=600) times.push_back(std::chrono::duration<double,std::milli>(now-last).count());
                last=now;
                ++i;
                if(test && i==20) window.resize(960,540);
                if(test && i==40) {
                    auto activate=[](HWND target) {
                        ShowWindow(target,SW_SHOW);
                        SetForegroundWindow(target);
                        SetActiveWindow(target);
                        SetFocus(target);
                        for(int retry=0;retry<15;++retry) { pump(); Sleep(10); }
                        return GetActiveWindow()==target && GetFocus()==target;
                    };
                    check(activate(h),"main activation");
                    const unsigned before=lost;
                    HWND peer=CreateWindowExA(0,"STATIC","R5 focus control",WS_OVERLAPPEDWINDOW,
                                              80,80,360,240,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
                    check(peer!=nullptr,"peer");
                    const bool away=activate(peer);
                    const bool foreground=GetForegroundWindow()==peer;
                    const bool back=activate(h);
                    DestroyWindow(peer);
                    log("R5VK peer focus %d main focus %d foreground %d/%d",away,back,foreground,GetForegroundWindow()==h);
                    check(away && back && lost>before,"focus round trip");
                    ShowWindow(h,SW_MINIMIZE);
                    pump();
                    Frame skip;
                    check(p.beginFrame(skip).status==Status::Minimized,"minimize");
                    ShowWindow(h,SW_RESTORE);
                    SetForegroundWindow(h);
                    pump();
                    log("R5VK restored at frame %u",i);
                }
                if(test && i==60) window.resize(1280,720);
                if((test && i==120)||(bench && i==1200)) break;
            }
        }
        draw.reset();
        const auto stats=p.stats();
        p.destroy();
        ctx.destroy();
        log("R5VK presented %llu resized %llu focus %u/%u errors %u warnings %u",
            stats.framesPresented,stats.extentRecreate,lost,gained,ctx.validationErrors.load(),ctx.validationWarnings.load());
        check(!ctx.validationErrors && !ctx.validationWarnings,"validation");
        if(test) check(stats.framesPresented==120 && stats.extentRecreate>=2 && lost && gained,"lifecycle");
        if(bench) {
            check(times.size()==600 && stats.framesPresented==1200,"incomplete benchmark");
            std::ofstream csv(out/"present.csv");
            csv<<"frame,interval_ms\n";
            for(unsigned k=0;k<times.size();++k) csv<<k<<','<<times[k]<<'\n';
            csv.close();
            check(bool(csv),"benchmark output");
        }
        log("R5VK PASS");
        return 0;
    } catch(const std::exception& e) { log("R5VK FAIL %s",e.what()); }
    catch(...) { log("R5VK FAIL unknown"); }
    return 1;
}

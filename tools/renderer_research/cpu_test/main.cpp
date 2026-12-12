#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
long long test_tick = 0;
struct { const char* Params; } Core;
std::vector<std::string> lines;
void Msg(const char* fmt, ...) { char b[512]; va_list a; va_start(a, fmt); std::vsnprintf(b, sizeof b, fmt, a); va_end(a); lines.emplace_back(b); }
#include "../../../ogsr_engine/Layers/xrRenderPC_R4/r4_cpu.h"
using namespace r4cpu;
void span(Span s) { start(s); stop(s); }
void detailSpan(Detail d) { detailStart(d); detailStop(d); }
void view(unsigned f, bool pip, bool detailed, const std::string& test) {
    begin(f,pip); if (pip && test == "swap_early") detailSpan(Detail::SwapWait); span(Span::Static); span(Span::Dynamic); span(Span::Light);
    start(pip ? Span::RainSync : Span::RainApply);
    detailSpan(Detail::CalcWait); detailSpan(Detail::DrawWait); detailSpan(Detail::Flush);
    stop(pip ? Span::RainSync : Span::RainApply);
    if (detailed && pip) {
        start(Span::SunSync);
        if (test == "detail_overlap") { detailStart(Detail::CalcWait); detailStart(Detail::DrawWait); }
        else if (test == "detail_mismatch") { detailStart(Detail::CalcWait); detailStop(Detail::Inline); }
        else if (test == "detail_order") detailSpan(Detail::Flush);
        else if (test == "detail_duplicate") { detailSpan(Detail::Inline); detailSpan(Detail::DrawWait); }
        else if (test == "detail_missing_work") detailSpan(Detail::CalcWait);
        else {
            if (f % 2 == 0) detailSpan(Detail::CalcWait);
            detailSpan(f % 2 == 0 ? Detail::DrawWait : Detail::Inline);
            if (test != "detail_missing_flush") detailSpan(Detail::Flush);
        }
        stop(Span::SunSync);
    } else if (!pip) span(Span::SunApply);
    finish();
}
int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::string test = argv[1];
    const bool detailed = test == "detail" || test == "--export" || test.find("detail_") == 0 || test.find("swap_") == 0;
    Core.Params = test == "conflict" ? "-r4_cpu -r4_stationary -r4_capture" : test == "exact" ? "-r4_cpu_extra -r4_stationary" : detailed ? "-r4_cpu -r4_stationary -r4_cpu_detail" : "-r4_cpu -r4_stationary";
    r4_stationary::startFrame = 36;
    for (unsigned f=99; f<=366; ++f) {
        if (f >= 100 && f <= 355) {
            if (test == "skipped" && f == 101) continue;
            if (test == "missing" && f == 100) { endFrame(f); continue; }
            if (test == "order" && f == 100) { begin(f,false); }
            else if (test == "unfinished" && f == 100) { begin(f,true); span(Span::Static); }
            else {
                view(f,true,detailed,test); if (test == "cancel" && f == 100) cancel(); view(f,false,detailed,test);
                if (test != "swap_missing" && test != "swap_unclosed") detailSpan(Detail::SwapWait);
                if (test == "swap_duplicate") detailSpan(Detail::SwapWait);
                if (test == "swap_unclosed") detailStart(Detail::SwapWait);
                start(Span::Present); stop(Span::Present);
            }
        }
        endFrame(f);
        if (f <= 355 && !lines.empty()) return 2;
    }
    shutdown();
    if (test == "exact") return lines.empty() ? 0 : 3;
    if (test != "success" && test != "detail" && test != "--export") return lines.size() == 1 && lines[0].find("R4CPU error ") == 0 ? 0 : 4;
    if (lines.size() != (detailed ? 1538u : 770u) || lines[0] != "R4CPU begin 100 1000000" || lines.back() != "R4CPU end 355 256") return 5;
    if (lines[1].find("R4CPU view 100 pip ") != 0) return 6;
    if (detailed) {
        if (lines[2].find("R4CPU sun 100 pip ") != 0 || lines[2].find(" draw ") == std::string::npos || lines[4] != "R4CPU sun 100 main 0 0 none 0 0 0 0" || lines[5].find("R4CPU swap 100 ") != 0 || lines[6].find("R4CPU present 100 ") != 0 || lines[8].find(" 0 0 inline ") == std::string::npos) return 7;
    } else if (lines[1].find(" off 0 0 ") == std::string::npos || lines[2].find("R4CPU view 100 main ") != 0 || lines[3].find("R4CPU present 100 ") != 0) return 8;
    if (test == "--export") for (const auto& line : lines) std::puts(line.c_str());
    return 0;
}

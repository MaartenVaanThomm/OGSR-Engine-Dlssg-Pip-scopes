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
void view(unsigned f, bool pip, bool sun) { begin(f,pip); span(Span::Static); span(Span::Dynamic); span(Span::Light); span(pip ? Span::RainSync : Span::RainApply); if (sun) span(Span::SunApply); finish(); }
int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::string test = argv[1];
    Core.Params = test == "conflict" ? "-r4_cpu -r4_stationary -r4_capture" : test == "exact" ? "-r4_cpu_extra -r4_stationary" : "-r4_cpu -r4_stationary";
    r4_stationary::startFrame = 36;
    for (unsigned f=99; f<=366; ++f) {
        if (f >= 100 && f <= 355) {
            if (test == "skipped" && f == 101) continue;
            if (test == "missing" && f == 100) { endFrame(f); continue; }
            if (test == "order" && f == 100) { begin(f,false); }
            else if (test == "unfinished" && f == 100) { begin(f,true); span(Span::Static); }
            else { view(f,true,false); if (test == "cancel" && f == 100) cancel(); view(f,false,true); start(Span::Present); stop(Span::Present); }
        }
        endFrame(f);
        if (f <= 355 && !lines.empty()) return 2;
    }
    shutdown();
    if (test == "exact") return lines.empty() ? 0 : 3;
    if (test != "success") return lines.size() == 1 && lines[0].find("R4CPU error ") == 0 ? 0 : 4;
    if (lines.size() != 770 || lines[0] != "R4CPU begin 100 1000000" || lines.back() != "R4CPU end 355 256") return 5;
    if (lines[1].find("R4CPU view 100 pip ") != 0 || lines[1].find(" off 0 0 ") == std::string::npos || lines[2].find("R4CPU view 100 main ") != 0 || lines[3].find("R4CPU present 100 ") != 0) return 6;
    return 0;
}

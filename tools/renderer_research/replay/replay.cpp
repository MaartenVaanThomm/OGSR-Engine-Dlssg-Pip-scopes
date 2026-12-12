#include "replay.h"
#include <charconv>
#include <cmath>
#include <locale>
#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>

namespace renderer_replay {
namespace {
[[noreturn]] void fail(const std::string& s) { throw std::runtime_error("replay: " + s); }
int integer(const std::string& s) {
    int n = 0; auto r = std::from_chars(s.data(), s.data() + s.size(), n);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) fail("invalid integer " + s);
    return n;
}
unsigned natural(const std::string& s) { int n = integer(s); if (n < 0) fail("negative value " + s); return static_cast<unsigned>(n); }
float real(const std::string& s) {
    std::istringstream in(s); in.imbue(std::locale::classic()); float n; char extra;
    if (!(in >> n) || (in >> extra) || !std::isfinite(n)) fail("invalid float " + s); return n;
}
template<std::size_t N> std::array<float, N> floats(const std::vector<std::string>& f, size_t offset) {
    std::array<float, N> a{}; for (size_t i = 0; i < N; ++i) a[i] = real(f.at(offset+i)); return a;
}
renderer_validation::Color color(const std::vector<std::string>& f, size_t offset) {
    renderer_validation::Color c{}; for (size_t i=0;i<4;++i) { auto n=natural(f.at(offset+i)); if(n>255) fail("color out of range"); c[i]=static_cast<std::uint8_t>(n); } return c;
}
}
Scene decode(const renderer_fixture::Fixture& fixture) {
    renderer_fixture::validate(fixture);
    size_t pos=0;
    auto take=[&](const char* kind) -> const std::vector<std::string>& {
        if(pos>=fixture.records.size() || fixture.records[pos].kind!=kind) fail(std::string("expected ")+kind);
        return fixture.records[pos++].fields;
    };
    take("fixture"); const auto& viewport=take("viewport");
    Scene scene{}; scene.width=natural(viewport[0]); scene.height=natural(viewport[1]);
    if(scene.width!=64 || scene.height!=64) fail("unsupported viewport");
    auto resources=natural(take("resources")[0]);
    for(unsigned i=0;i<resources;++i) {
        const auto& r=take("resource");
        if(r[2]!="1" || (r[1]=="shader" && r[3]!="synthetic-flat-v1")) fail("unsupported resource version or shader");
    }
    const auto& mesh=take("mesh"); scene.mesh=mesh[0]; auto nv=natural(mesh[1]), ni=natural(mesh[2]);
    for(unsigned i=0;i<nv;++i) scene.vertices.push_back(floats<3>(take("vertex"),0));
    for(unsigned i=0;i<ni;++i) scene.indices.push_back(natural(take("index")[0]));
    auto materials=natural(take("materials")[0]);
    if(materials!=2) fail("unsupported materials");
    bool opaque=false, exotic=false;
    for(unsigned i=0;i<materials;++i) { const auto& m=take("material");
        if(m[0]=="opaque" && m[1]=="opaque" && m[2]=="none") opaque=true;
        else if(m[0]=="exotic" && m[1]=="unsupported" && m[2]=="unsupported_material") exotic=true;
        else fail("unsupported material " + m[0]);
    }
    if(!opaque || !exotic) fail("missing profile material");
    auto frames=natural(take("frames")[0]); if(frames!=2) fail("unsupported frame count");
    for(unsigned fi=0;fi<frames;++fi) {
        const auto& fr=take("frame"); Frame frame{}; frame.number=natural(fr[0]);
        if(frame.number!=fi || natural(fr[1])!=3) fail("unsupported frame profile");
        for(unsigned pi=0;pi<3;++pi) {
            const auto& p=take("pass"); Pass pass{};
            pass.kind=pi==0 ? renderer_validation::Pass::shadow : pi==1 ? renderer_validation::Pass::main : renderer_validation::Pass::pip;
            if(p[2]!="none") pass.history=natural(p[2]);
            pass.color_target=p[3]; pass.id_target=p[4]; pass.depth_target=p[5];
            pass.clear_color=color(p,9); pass.clear_id=natural(p[13]); pass.clear_depth=real(p[14]);
            auto draws=natural(p[17]); const auto& view=take("view"); pass.view=floats<16>(view,0); pass.previous_view=floats<16>(view,16);
            for(unsigned di=0;di<draws;++di) {
                const auto& d=take("draw"); Draw draw{};
                draw.mesh=d[0]; draw.material=d[1]; draw.shader=d[2];
                if(d[1]=="opaque") draw.identity=1; else if(d[1]=="exotic") draw.identity=2; else fail("unsupported draw material");
                draw.first_index=natural(d[3]); draw.index_count=natural(d[4]); draw.base_vertex=integer(d[5]);
                draw.color=color(d,6); draw.object_id=natural(d[10]); draw.skipped=d[11]=="skip"; draw.fallback_reason=d[12];
                const auto& t=take("transform"); draw.current=floats<16>(t,0); draw.previous=floats<16>(t,16);
                const auto& b=take("bounds"); draw.bounds_min=floats<3>(b,0); draw.bounds_max=floats<3>(b,3);
                pass.draws.push_back(std::move(draw));
            }
            std::set<unsigned> identities;
            for (const auto& draw : pass.draws)
                if (!identities.insert(draw.identity).second) fail("ambiguous draw identity");
            if (pass.history) {
                auto prior_frame = std::find_if(scene.frames.begin(), scene.frames.end(), [&](const Frame& f) { return f.number == *pass.history; });
                if (prior_frame == scene.frames.end()) fail("missing history frame");
                auto prior_pass = std::find_if(prior_frame->passes.begin(), prior_frame->passes.end(), [&](const Pass& p) { return p.kind == pass.kind; });
                if (prior_pass == prior_frame->passes.end()) fail("missing history pass");
                if (pass.previous_view != prior_pass->view) fail("stale previous view");
                for (const auto& draw : pass.draws) {
                    auto previous = std::find_if(prior_pass->draws.begin(), prior_pass->draws.end(), [&](const Draw& d) { return d.identity == draw.identity; });
                    if (previous == prior_pass->draws.end()) fail("missing history draw");
                    if (draw.previous != previous->current) fail("stale previous world");
                }
            }
            frame.passes.push_back(std::move(pass));
        }
        scene.frames.push_back(std::move(frame));
    }
    take("end"); return scene;
}
renderer_validation::FrameResult metadata(const Frame& frame) {
    renderer_validation::FrameResult result{}; result.frame=frame.number;
    for(const auto& pass:frame.passes) {
        renderer_validation::PassResult p{}; p.pass=pass.kind;
        if(pass.kind==renderer_validation::Pass::main) result.main_history=pass.history;
        if(pass.kind==renderer_validation::Pass::pip) result.pip_history=pass.history;
        result.passes.push_back(std::move(p));
    }
    return result;
}
}

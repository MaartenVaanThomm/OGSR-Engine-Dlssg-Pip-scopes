#include "fixture.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace renderer_fixture {
namespace {
[[noreturn]] void fail(const std::string& s) { throw std::runtime_error("fixture: " + s); }
bool token(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}
int integer(const std::string& s) {
    std::istringstream in(s); in.imbue(std::locale::classic()); int x; char c;
    if (!(in >> x) || (in >> c)) fail("invalid integer: " + s); return x;
}
float number(const std::string& s) {
    std::istringstream in(s); in.imbue(std::locale::classic()); float x; char c;
    if (!(in >> x) || (in >> c) || !std::isfinite(x)) fail("invalid number: " + s); return x;
}
void count(const Record& r, size_t n) { if (r.fields.size() != n) fail("wrong field count in " + r.kind); }
void numeric(const Record& r, size_t first, size_t last) { for (size_t i = first; i < last; ++i) number(r.fields[i]); }
}
void validate(const Fixture& f) {
    if (f.records.empty() || f.records.size() > 4096) fail("invalid record count");
    size_t pos = 0;
    auto take = [&](const char* kind, size_t fields) -> const Record& {
        if (pos == f.records.size() || f.records[pos].kind != kind) fail(std::string("expected ") + kind);
        const auto& r = f.records[pos++]; count(r, fields);
        for (const auto& t : r.fields) if (!token(t)) fail("invalid token in " + r.kind);
        return r;
    };
    const auto& header = take("fixture", 1); if (header.fields[0] != "1") fail("unsupported version");
    const auto& viewport = take("viewport", 2);
    if (integer(viewport.fields[0]) <= 0 || integer(viewport.fields[1]) <= 0) fail("invalid viewport");
    std::map<std::string, std::string> resources;
    const auto& rc = take("resources", 1); int nr = integer(rc.fields[0]);
    if (nr < 1 || nr > 4096) fail("invalid resource count");
    for (int i=0; i<nr; ++i) {
        const auto& r = take("resource", 4); const auto& a = r.fields;
        if (a[0] == "none" || (a[1] != "mesh" && a[1] != "shader" && a[1] != "target") || integer(a[2]) < 1 ||
            !resources.emplace(a[0], a[1]).second || (a[1] == "shader" ? a[3] == "none" : a[3] != "none")) fail("invalid resource " + a[0]);
    }
    auto ref = [&](const std::string& id, const char* type) {
        auto it=resources.find(id); if (it==resources.end() || it->second != type) fail("missing or wrong resource " + id);
    };
    const auto& mesh = take("mesh", 3); ref(mesh.fields[0], "mesh");
    int nv=integer(mesh.fields[1]), ni=integer(mesh.fields[2]);
    if (nv<1 || nv>4096 || ni<3 || ni>4096) fail("invalid mesh size");
    for (int i=0;i<nv;++i) { const auto& r=take("vertex",3); numeric(r,0,3); }
    std::vector<int> indices;
    for (int i=0;i<ni;++i) { const auto& r=take("index",1); int n=integer(r.fields[0]); if(n<0 || n>=nv) fail("invalid index"); indices.push_back(n); }
    const auto& mc=take("materials",1); int nm=integer(mc.fields[0]); if(nm<1 || nm>4096) fail("invalid material count");
    std::map<std::string,std::pair<std::string,std::string>> materials;
    for(int i=0;i<nm;++i) { const auto& a=take("material",3).fields;
        if(a[0]=="none" || !materials.emplace(a[0],std::make_pair(a[1],a[2])).second ||
          !((a[1]=="opaque" && a[2]=="none") || (a[1]=="unsupported" && a[2]!="none"))) fail("invalid material " + a[0]); }
    const auto& fc=take("frames",1); int nf=integer(fc.fields[0]); if(nf<1 || nf>4096) fail("invalid frame count");
    std::map<int,std::set<std::string>> seen;
    int last=-1;
    for(int fi=0;fi<nf;++fi) {
        const auto& fr=take("frame",2).fields; int frame=integer(fr[0]), np=integer(fr[1]);
        if(frame<=last || np<1 || np>4096) fail("invalid frame order or pass count"); last=frame;
        for(int pi=0;pi<np;++pi) {
            const auto& a=take("pass",18).fields;
            const auto& view=a[0]; if(!seen[frame].insert(view).second) fail("duplicate view in frame");
            if (np != 3 || a[1] != (pi == 0 ? "shadow" : pi == 1 ? "main" : "pip") || view != a[1]) fail("invalid pass order");
            if ((fi == 0) != (a[2] == "none")) fail("missing or unexpected history");
            if(a[2]!="none") { int h=integer(a[2]); if(h!=frame-1 || !seen.count(h) || !seen[h].count(view)) fail("stale or missing history for " + view); }
            if (a[3] != (pi == 0 ? "none" : pi == 1 ? "main_color" : "pip_color") ||
                a[4] != (pi == 0 ? "none" : "main_id") || a[5] != "depth") fail("invalid target bindings");
            if (pi != 0) { ref(a[3],"target"); ref(a[4],"target"); }
            ref(a[5],"target");
            if(a[6]!="rgba8_unorm" || a[7]!="r32_uint" || a[8]!="d32_float" || a[15]!="less" || a[16]!="none") fail("unsupported pass state");
            for(int j=9;j<=13;++j) {int n=integer(a[j]); if(n<0 || (j<13 && n>255)) fail("invalid clear");}
            if(number(a[14])<0 || number(a[14])>1) fail("invalid depth clear");
            int nd=integer(a[17]); if(nd<1 || nd>4096) fail("invalid draw count");
            const auto& v=take("view",32); numeric(v,0,32);
            bool skipped = false;
            for(int di=0;di<nd;++di) {
                const auto& d=take("draw",14).fields;
                ref(d[0],"mesh"); if(d[0]!=mesh.fields[0]) fail("missing mesh geometry");
                auto m=materials.find(d[1]); if(m==materials.end()) fail("missing material " + d[1]);
                ref(d[2],"shader");
                int start=integer(d[3]), n=integer(d[4]), base=integer(d[5]);
                if(start<0 || n<1 || start>ni || n>ni-start) fail("invalid draw range");
                for(int k=start;k<start+n;++k) if(static_cast<long long>(indices[k])+base<0 || static_cast<long long>(indices[k])+base>=nv) fail("invalid base vertex");
                for(int j=6;j<10;++j) { int c=integer(d[j]); if(c<0 || c>255) fail("invalid draw color"); }
                if(integer(d[10])<0) fail("invalid object ID");
                if((m->second.first=="unsupported" && (d[11]!="skip" || d[12]!=m->second.second)) ||
                   (m->second.first=="opaque" && (d[11]!="draw" || d[12]!="none")) || d[13]!="triangles") fail("invalid fallback or topology");
                if (d[11] == "skip") skipped = true; else if (skipped) fail("draw order changed after fallback");
                const auto& transforms=take("transform",32); numeric(transforms,0,32);
                const auto& bounds=take("bounds",6); numeric(bounds,0,6);
                for(int j=0;j<3;++j) if(number(bounds.fields[j])>number(bounds.fields[j+3])) fail("invalid bounds");
            }
        }
    }
    take("end",0); if(pos!=f.records.size()) fail("trailing records");
}
Fixture read(std::istream& input) {
    Fixture f; std::string line; size_t bytes=0;
    while(std::getline(input,line)) {
        bytes += line.size()+1; if(bytes>16*1024*1024 || f.records.size()>=4096) fail("input limit exceeded");
        std::istringstream in(line); in.imbue(std::locale::classic()); Record r;
        if(!(in>>r.kind)) fail("empty record"); std::string t; while(in>>t) r.fields.push_back(t);
        f.records.push_back(std::move(r));
    }
    if(input.bad()) fail("input failure"); validate(f); return f;
}
void write(std::ostream& output, const Fixture& f) {
    validate(f);
    for(const auto& r:f.records) { output<<r.kind; for(const auto& t:r.fields) output<<' '<<t; output<<'\n'; }
    if(!output) fail("output failure");
}
}

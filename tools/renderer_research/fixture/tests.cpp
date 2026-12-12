#include "fixture.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
using namespace renderer_fixture;
void require(bool b, const char* msg) { if(!b) throw std::runtime_error(msg); }
void rejects(const std::string& data, const char* label) {
    try { std::istringstream in(data); read(in); } catch(const std::runtime_error&) { return; }
    throw std::runtime_error(std::string("accepted ")+label);
}
std::string replace_one(std::string s,const std::string& from,const std::string& to) {
    auto p=s.find(from); require(p!=std::string::npos,"test mutation missing"); s.replace(p,from.size(),to); return s;
}
int main() {
 try {
    std::ifstream file(FIXTURE_EXAMPLE, std::ios::binary); require(bool(file),"example not found");
    std::ostringstream bytes; bytes<<file.rdbuf(); auto original=bytes.str();
    for (size_t pos=0; (pos=original.find("\r\n",pos))!=std::string::npos;) original.erase(pos,1);
    std::istringstream input(original); auto fixture=read(input); std::ostringstream output; write(output,fixture);
    require(output.str()==original,"round trip differs");
    rejects(replace_one(original,"fixture 1","fixture 2"),"version");
    rejects(replace_one(original,"resource flat shader","resource lost shader"),"missing shader");
    rejects(replace_one(original,"pass main main","pass pip main"),"pass order");
    rejects(replace_one(original,"pass main main 0","pass main main 1"),"stale history");
    rejects(replace_one(original,"skip unsupported_material","draw unsupported_material"),"unsupported fallback");
    rejects(replace_one(original,"draw quad opaque flat 0 6","draw quad opaque flat 0 7"),"geometry range");
    rejects(replace_one(original,"vertex -0.75","vertex NaN"),"nonfinite number");
    rejects(replace_one(original,"main_color main_id depth", "main_id main_color depth"),"swapped targets");
    rejects(replace_one(original,"main_color main_id depth", "main_color main_color depth"),"aliased targets");
    rejects(replace_one(original,"pip_color main_id depth", "main_color main_id depth"),"pip target swap");
    rejects(replace_one(original,"none none depth rgba8", "none none main_id rgba8"),"shadow depth swap");
    rejects(original+"extra\n","trailing record");
    rejects(original.substr(0,original.size()-4),"truncation");
    int frame=-1, pass=0, draws=0, skips=0;
    for(size_t i=0;i<fixture.records.size();++i) {
        const auto& r=fixture.records[i];
        if(r.kind=="frame") { frame=std::stoi(r.fields[0]); pass=0; }
        if(r.kind=="pass") {
            require(frame>=0,"pass before frame");
            require(r.fields[0]==(pass==0?"shadow":pass==1?"main":"pip"),"pass ordering");
            require(r.fields[2]==(frame==0?"none":"0"),"history"); ++pass;
        }
        if(r.kind=="draw") {
            if(r.fields[11]=="skip") {
                ++skips;
                const auto& t=fixture.records.at(i+1).fields;
                const auto& b=fixture.records.at(i+2).fields;
                const auto& prior=fixture.records.at(i-1).fields;
                require(r.fields[6]=="0" && r.fields[7]=="0" && r.fields[8]=="255" && r.fields[9]=="255" && r.fields[10]=="99", "fallback color and ID");
                require(std::stof(t[14])==-0.125f && std::stof(t[30])==-0.125f, "fallback current and previous z");
                require(std::stof(b[2])==0.125f && std::stof(b[5])==0.125f && std::stof(b[2]) < std::stof(prior[2]), "fallback passes LESS");
                require(b[0]==prior[0] && b[1]==prior[1] && b[3]==prior[3] && b[4]==prior[4], "fallback overlaps opaque geometry");
                continue;
            }
            ++draws;
            const auto& b=fixture.records.at(i+2).fields;
            float left=(std::stof(b[0])+1)*32, right=(std::stof(b[3])+1)*32;
            float expectedLeft=pass==3?(frame==0?32.f:24.f):(frame==0?8.f:16.f);
            require(std::fabs(left-expectedLeft)<1e-6f && std::fabs(right-(expectedLeft+24))<1e-6f,"rectangle");
            require(std::stof(b[1])==-0.5f && std::stof(b[4])==0.5f && std::stof(b[2])==0.25f && std::stof(b[5])==0.25f,"bounds/depth");
            require(r.fields[10]==(pass==3?"22":"11"),"object ID");
            require(r.fields[6]==(pass==3?"0":"255") && r.fields[7]==(pass==3?"255":"0") && r.fields[9]=="255","color");
        }
    }
    require(draws==6 && skips==6,"draw or skip count");
    std::cout<<"fixture tests passed\n"; return 0;
 } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}

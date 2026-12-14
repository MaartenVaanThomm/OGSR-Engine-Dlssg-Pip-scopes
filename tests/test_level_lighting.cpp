#include "mini_test.h"

#include "../ogsr_engine/Include/level_lighting.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// CPU-only tests for level_lighting.h: Light kinds/layout, Stream validation,
// light ordering, attenuation/range precision, receipt (58+16*n words) and FNV-1a64 digest.
// All recomputed independently. No engine/D3D/device/game state.
// Author: Nemotron 3 Ultra (free)

namespace
{
using level_lighting::Kind;
using level_lighting::Light;
using level_lighting::Stream;
using level_lighting::validate;
using level_lighting::receipt;
using level_lighting::digest;

constexpr uint64_t kRefOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kRefPrime       = 1099511628211ULL;

uint64_t RefFnv1a64(const void* data, size_t size)
{
    uint64_t state = kRefOffsetBasis;
    if (!data || size == 0) return state;
    for (const uint8_t* b = (const uint8_t*)data; size--; ++b) { state ^= *b; state *= kRefPrime; }
    return state;
}
inline void RefWord(uint64_t& s, uint32_t w) { for (int i=0;i<4;++i){ s ^= (w>>(8*i))&0xFFu; s *= kRefPrime; } }
uint64_t RefDigest(const std::vector<uint32_t>& w) { uint64_t s=kRefOffsetBasis; for(auto x:w)RefWord(s,x); return s; }
inline uint32_t FB(float v){ return std::bit_cast<uint32_t>(v); }
inline float BF(uint32_t b){ return std::bit_cast<float>(b); }

void MIdentity(float m[16]){ for(int i=0;i<16;++i)m[i]=0; m[0]=m[5]=m[10]=m[15]=1; }
void MProj(float m[16]){ for(int i=0;i<16;++i)m[i]=0; m[0]=m[5]=1; m[10]=101.f/99.f; m[11]=1; m[14]=-200.f/99.f; m[15]=0; }

Light LPoint(float p[3], float r, uint32_t sh=0){
    Light L{}; std::memcpy(L.position,p,12); L.range=r;
    L.invRange2=1.f/((0.95f*r)*(0.95f*r)); L.kind=Kind::Point; L.shadow=sh; L.lod=1;
    L.color[0]=L.color[1]=L.color[2]=L.specular=1; return L;
}
Light LSpot(float p[3], float d[3], float r, float ch, uint32_t sh=0){
    Light L{}; std::memcpy(L.position,p,12); std::memcpy(L.direction,d,12);
    float len=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]); if(len>0){L.direction[0]/=len;L.direction[1]/=len;L.direction[2]/=len;}
    L.range=r; L.invRange2=1.f/((0.95f*r)*(0.95f*r)); L.cosHalf=ch; L.kind=Kind::Spot; L.shadow=sh; L.lod=0.5f;
    L.color[0]=L.color[1]=L.color[2]=L.specular=1; return L;
}
Light LOmni(float p[3], float d[3], float r, float ch){
    Light L{}; std::memcpy(L.position,p,12); std::memcpy(L.direction,d,12);
    float len=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]); if(len>0){L.direction[0]/=len;L.direction[1]/=len;L.direction[2]/=len;}
    L.range=r; L.invRange2=1.f/((0.95f*r)*(0.95f*r)); L.cosHalf=ch; L.kind=Kind::OmniFace; L.shadow=1; L.lod=0.5f;
    L.color[0]=L.color[1]=L.color[2]=L.specular=1; return L;
}

Stream Base(bool act=true, uint32_t gen=1){
    Stream s{}; s.active=act; s.generation=gen; MIdentity(s.view); MProj(s.projection);
    for(int i=0;i<4;++i){s.ambient[i]=0.1f; s.environment[i]=0.5f; s.sunColor[i]=1; s.sunDirection[i]=i==1?-1:0; s.fog[i]=0;}
    s.rain=s.wetness=s.fogDensity=0; s.sunActive=1; return s;
}

template<class F> void ExpectBad(F f, const char* d){
    Stream s=Base(); f(s); CHECK(!validate(s)) << d;
}

std::vector<uint32_t> ExpRec(const Stream& s){
    std::vector<uint32_t> w; w.push_back(s.generation); w.push_back((uint32_t)s.lights.size());
    for(int i=0;i<16;++i)w.push_back(FB(s.view[i]));
    for(int i=0;i<16;++i)w.push_back(FB(s.projection[i]));
    for(int i=0;i<4;++i){w.push_back(FB(s.ambient[i]));w.push_back(FB(s.environment[i]));w.push_back(FB(s.sunColor[i]));w.push_back(FB(s.sunDirection[i]));w.push_back(FB(s.fog[i]));}
    w.push_back(FB(s.rain)); w.push_back(FB(s.wetness)); w.push_back(FB(s.fogDensity)); w.push_back(s.sunActive);
    for(const Light& L:s.lights){
        for(int i=0;i<3;++i)w.push_back(FB(L.position[i]));
        w.push_back(FB(L.invRange2));
        for(int i=0;i<3;++i)w.push_back(FB(L.direction[i]));
        w.push_back(FB(L.cosHalf));
        for(int i=0;i<3;++i)w.push_back(FB(L.color[i]));
        w.push_back(FB(L.specular));
        w.push_back((uint32_t)L.kind); w.push_back(L.shadow); w.push_back(FB(L.range)); w.push_back(FB(L.lod));
    }
    return w;
}

} // namespace

TEST(LevelLighting, KindValues){ CHECK_EQ((uint32_t)Kind::Point,1u); CHECK_EQ((uint32_t)Kind::Spot,2u); CHECK_EQ((uint32_t)Kind::OmniFace,3u); }
TEST(LevelLighting, LightSize){ CHECK_EQ(sizeof(Light),64u); }
TEST(LevelLighting, StreamDefaults){
    Stream s{}; CHECK(!s.active); CHECK_EQ(s.generation,0u); CHECK(s.lights.empty());
    for(int i=0;i<16;++i)CHECK_EQ(s.view[i],0); for(int i=0;i<16;++i)CHECK_EQ(s.projection[i],0);
    for(int i=0;i<4;++i){CHECK_EQ(s.ambient[i],0);CHECK_EQ(s.environment[i],0);CHECK_EQ(s.sunColor[i],0);CHECK_EQ(s.sunDirection[i],0);CHECK_EQ(s.fog[i],0);}
    CHECK_EQ(s.rain,0);CHECK_EQ(s.wetness,0);CHECK_EQ(s.fogDensity,0);CHECK_EQ(s.sunActive,0u);
}
TEST(LevelLighting, InactiveGen0EmptyValid){
    Stream s{}; s.active=false; s.generation=0; CHECK(validate(s)); CHECK_EQ(receipt(s).size(),0u); CHECK_EQ(digest(s),kRefOffsetBasis);
}
TEST(LevelLighting, InactiveNonZeroGenInvalid){ Stream s=Base(false,1); CHECK(!validate(s)); }
TEST(LevelLighting, InactiveWithLightsInvalid){ Stream s=Base(false,0); float p[3]={0,0,0}; s.lights.push_back(LPoint(p,10)); CHECK(!validate(s)); }
TEST(LevelLighting, ActiveGen0Invalid){ Stream s=Base(true,0); CHECK(!validate(s)); }
TEST(LevelLighting, ActiveEmptyValid){ Stream s=Base(true,1); CHECK(validate(s)); }
TEST(LevelLighting, ActiveMaxLights){ Stream s=Base(true,1); float p[3]={0,0,0}; for(uint32_t i=0;i<1024;++i)s.lights.push_back(LPoint(p,10)); CHECK(validate(s)); }
TEST(LevelLighting, ActiveTooManyLights){ Stream s=Base(true,1); float p[3]={0,0,0}; for(uint32_t i=0;i<1025;++i)s.lights.push_back(LPoint(p,10)); CHECK(!validate(s)); }
TEST(LevelLighting, ViewMatrixRules){
    ExpectBad([](auto&s){s.view[0]=NAN;},"view NaN");
    ExpectBad([](auto&s){s.view[3]=1;},"view not affine");
    ExpectBad([](auto&s){s.view[15]=0;},"view[15]!=1");
    ExpectBad([](auto&s){s.view[0]=2;},"view scaled");
    CHECK(validate(Base()));
}
TEST(LevelLighting, ProjectionRules){
    ExpectBad([](auto&s){s.projection[0]=0;},"proj[0]<=0"); ExpectBad([](auto&s){s.projection[0]=-1;},"proj[0]neg");
    ExpectBad([](auto&s){s.projection[5]=0;},"proj[5]<=0"); ExpectBad([](auto&s){s.projection[11]=0;},"proj[11]<=0");
    ExpectBad([](auto&s){s.projection[10]=.5f;},"proj[10]!=1"); ExpectBad([](auto&s){s.projection[10]=2;},"proj[10]!=1");
    ExpectBad([](auto&s){s.projection[14]=0;},"proj[14]>=0"); ExpectBad([](auto&s){s.projection[14]=1;},"proj[14]pos");
    ExpectBad([](auto&s){s.projection[15]=1;},"proj[15]!=0");
    CHECK(validate(Base()));
}
TEST(LevelLighting, SunActiveUnitDir){
    ExpectBad([](auto&s){s.sunActive=1;s.sunDirection[0]=s.sunDirection[1]=s.sunDirection[2]=1;},"sunActive=1 non-unit");
    ExpectBad([](auto&s){s.sunActive=1;s.sunDirection[0]=s.sunDirection[1]=s.sunDirection[2]=0;},"sunActive=1 zero");
    ExpectBad([](auto&s){s.sunActive=1;s.sunDirection[0]=NAN;},"sunActive=1 NaN");
    Stream s=Base(); s.sunActive=0; s.sunDirection[0]=s.sunDirection[1]=s.sunDirection[2]=0; CHECK(validate(s));
    CHECK(validate(Base()));
}
TEST(LevelLighting, FiniteAllFields){
    auto chk=[](auto f){Stream s=Base();f(s);CHECK(!validate(s));};
    chk([](auto&s){s.view[0]=INFINITY;}); chk([](auto&s){s.projection[0]=-INFINITY;});
    chk([](auto&s){s.ambient[0]=NAN;}); chk([](auto&s){s.environment[0]=NAN;}); chk([](auto&s){s.sunColor[0]=NAN;});
    chk([](auto&s){s.sunDirection[0]=NAN;}); chk([](auto&s){s.fog[0]=NAN;}); chk([](auto&s){s.rain=NAN;});
    chk([](auto&s){s.wetness=NAN;}); chk([](auto&s){s.fogDensity=NAN;});
    float p[3]={0,0,0}; Stream s=Base(); s.lights.push_back(LPoint(p,10));
    chk([&](auto&s){s.lights[0].position[0]=NAN;}); chk([&](auto&s){s.lights[0].invRange2=NAN;});
    chk([&](auto&s){s.lights[0].direction[0]=NAN;}); chk([&](auto&s){s.lights[0].cosHalf=NAN;});
    chk([&](auto&s){s.lights[0].color[0]=NAN;}); chk([&](auto&s){s.lights[0].specular=NAN;});
    chk([&](auto&s){s.lights[0].range=NAN;}); chk([&](auto&s){s.lights[0].lod=NAN;});
}
TEST(LevelLighting, KindValid){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base(); s.lights={LPoint(p,10),LSpot(p,d,10,.5),LOmni(p,d,10,.5)}; CHECK(validate(s)); }
TEST(LevelLighting, KindInvalid){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.kind=(Kind)0; s.lights.push_back(L); CHECK(!validate(s)); L.kind=(Kind)4; s.lights[0]=L; CHECK(!validate(s)); L.kind=(Kind)99; s.lights[0]=L; CHECK(!validate(s)); }
TEST(LevelLighting, ShadowFlags){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base();
    Light L=LPoint(p,10,1); s.lights.push_back(L); CHECK(!validate(s)); L.shadow=0; s.lights[0]=L; CHECK(validate(s));
    L=LSpot(p,d,10,.5,0); s.lights[0]=L; CHECK(validate(s)); L.shadow=1; s.lights[0]=L; CHECK(validate(s));
    L=LOmni(p,d,10,.5); L.shadow=0; s.lights[0]=L; CHECK(!validate(s)); L.shadow=1; s.lights[0]=L; CHECK(validate(s));
}
TEST(LevelLighting, RangePositive){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,-1); s.lights.push_back(L); CHECK(!validate(s)); L=LPoint(p,0); s.lights[0]=L; CHECK(!validate(s)); L=LPoint(p,10); s.lights[0]=L; CHECK(validate(s)); }
TEST(LevelLighting, InvRange2Precision){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); float exp=1.f/((0.95f*10)*(0.95f*10)); CHECK(std::fabs(L.invRange2-exp)<=1e-5f*std::fabs(exp)); L.invRange2=exp*1.0001f; s.lights.push_back(L); CHECK(!validate(s)); L.invRange2=exp; s.lights[0]=L; CHECK(validate(s)); }
TEST(LevelLighting, LodRange){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.lod=-.1f; s.lights.push_back(L); CHECK(!validate(s)); L.lod=1.1f; s.lights[0]=L; CHECK(!validate(s)); for(float v: {0.f,.5f,1.f}){L.lod=v; s.lights[0]=L; CHECK(validate(s));} }
TEST(LevelLighting, ColorSpecularNonNeg){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.color[0]=-.1f; s.lights.push_back(L); CHECK(!validate(s)); L.color[0]=0; L.color[1]=5; s.lights[0]=L; CHECK(validate(s)); L.specular=-.1f; s.lights[0]=L; CHECK(!validate(s)); L.specular=2; s.lights[0]=L; CHECK(validate(s)); }
TEST(LevelLighting, PointDirCosHalfZero){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.direction[0]=1; s.lights.push_back(L); CHECK(!validate(s)); L.direction[0]=L.direction[1]=L.direction[2]=0; L.cosHalf=.5f; s.lights[0]=L; CHECK(!validate(s)); L.cosHalf=0; s.lights[0]=L; CHECK(validate(s)); }
TEST(LevelLighting, SpotOmniDirNormalized){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base(); Light L=LSpot(p,d,10,.5); CHECK(validate(s)); L.direction[0]=2; s.lights[0]=L; CHECK(!validate(s)); L=LOmni(p,d,10,.5); L.direction[0]=2; s.lights[0]=L; CHECK(!validate(s)); }
TEST(LevelLighting, SpotCosHalfRange){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base(); Light L=LSpot(p,d,10,1.1f); s.lights.push_back(L); CHECK(!validate(s)); L=LSpot(p,d,10,-1.1f); s.lights[0]=L; CHECK(!validate(s)); for(float v:{-1.f,-.5f,0.f,.5f,1.f}){L=LSpot(p,d,10,v); s.lights[0]=L; CHECK(validate(s));} L=LOmni(p,d,10,1.1f); s.lights[0]=L; CHECK(!validate(s)); }
TEST(LevelLighting, LightOrderGroups){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base();
    s.lights={LSpot(p,d,50,.5,1),LOmni(p,d,40,.5),LPoint(p,30),LPoint(p,20),LSpot(p,d,10,.5,0),LSpot(p,d,5,.5,0)}; CHECK(validate(s)); }
TEST(LevelLighting, LightOrderWrongGroup){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base(); s.lights={LPoint(p,30),LSpot(p,d,50,.5,1)}; CHECK(!validate(s)); }
TEST(LevelLighting, LightOrderNonIncreasing){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream s=Base();
    s.lights={LSpot(p,d,40,.5,1),LSpot(p,d,50,.5,1)}; CHECK(!validate(s));
    s.lights={LPoint(p,20),LPoint(p,30)}; CHECK(!validate(s));
    s.lights={LSpot(p,d,5,.5,0),LSpot(p,d,10,.5,0)}; CHECK(!validate(s)); }
TEST(LevelLighting, ReceiptEmptyActive){ Stream s=Base(true,42); s.lights.clear(); auto r=receipt(s), e=ExpRec(s); CHECK_EQ(r.size(),e.size()); CHECK_EQ(e.size(),58u); for(size_t i=0;i<e.size();++i)CHECK_EQ(r[i],e[i]); CHECK_EQ(r[0],42u); CHECK_EQ(r[1],0u); CHECK_EQ(r[57],1u); }
TEST(LevelLighting, ReceiptOneLight){ float p[3]={1,2,3},d[3]={0,0,-1}; Stream s=Base(true,7); s.lights.push_back(LSpot(p,d,25,.7071f,1)); auto r=receipt(s), e=ExpRec(s); CHECK_EQ(r.size(),e.size()); CHECK_EQ(e.size(),74u); CHECK_EQ(r[58],FB(p[0])); CHECK_EQ(r[59],FB(p[1])); CHECK_EQ(r[60],FB(p[2])); CHECK_EQ(r[70],(uint32_t)Kind::Spot); CHECK_EQ(r[71],1u); }
TEST(LevelLighting, ReceiptSignedZeroOrder){ Stream s=Base(true,1); float p[3]={-0.f,0.f,1},d[3]={0,-0.f,-1}; s.lights.push_back(LSpot(p,d,10,.5,0)); auto r=receipt(s), e=ExpRec(s); CHECK_EQ(r.size(),e.size()); for(size_t i=0;i<e.size();++i)CHECK_EQ(r[i],e[i]); CHECK_EQ(r[58],FB(-0.f)); CHECK_EQ(r[59],FB(0.f)); CHECK_EQ(r[62],FB(0.f)); CHECK_EQ(r[63],FB(-0.f)); Stream s2=Base(true,1); s2.lights={LPoint(p,20),LPoint(p,10)}; CHECK(receipt(s2)!=r); }
TEST(LevelLighting, DigestMatchesRef){ float p[3]={1,-2,3},d[3]={0,0,-1}; Stream s=Base(true,5); s.lights={LPoint(p,15),LSpot(p,d,25,.7071f,1),LOmni(p,d,35,.5)}; CHECK(validate(s)); auto r=receipt(s); CHECK_EQ(digest(s),RefDigest(r)); CHECK_EQ(digest(s),RefDigest(ExpRec(s))); Stream e=Base(true,9); e.lights.clear(); CHECK_EQ(digest(e),RefDigest(ExpRec(e))); CHECK_EQ(receipt(e).size(),58u); }
TEST(LevelLighting, DigestOrderSensitive){ float p[3]={0,0,0},d[3]={0,0,-1}; Stream a=Base(true,1), b=Base(true,1); a.lights={LPoint(p,20),LPoint(p,10)}; b.lights={LPoint(p,10),LPoint(p,20)}; CHECK(validate(a)); CHECK(validate(b)); CHECK(digest(a)!=digest(b)); }
TEST(LevelLighting, NegColorRejected){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.color[1]=-.5f; s.lights.push_back(L); CHECK(!validate(s)); }
TEST(LevelLighting, NegSpecularRejected){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.specular=-.5f; s.lights.push_back(L); CHECK(!validate(s)); }
TEST(LevelLighting, ColorAboveOnePreserved){ float p[3]={0,0,0}; Stream s=Base(); Light L=LPoint(p,10); L.color[0]=5; L.color[1]=10; L.color[2]=0; L.specular=3.14f; s.lights.push_back(L); CHECK(validate(s)); }
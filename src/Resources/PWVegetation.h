// PW terrain-aware render-only vegetation policy. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <stdexcept>

namespace pw {
inline constexpr std::array<unsigned,8> kVegetationMeshes{591,594,595,573,574,575,360,361};
inline constexpr std::array<const char*,8> kLocalVegetationFiles{"grass_01","grass_02","weed_01","flower_yellow","flower_red","flower_white","flower_blue","bush_01"};
inline constexpr std::array<const char*,16> kVegetationNames{"Rice / reeds (legacy)","Wheat / long grass (legacy)","Wheat field (legacy)","Bush (legacy)","Bush A (legacy)","Bush B (legacy)","Flower bed 1 (legacy)","Flower bed 2 (legacy)","Local: Grass tuft","Local: Fine grass / reeds","Local: Weed","Local: Yellow flowers","Local: Red flowers","Local: White flowers","Local: Blue flowers","Local: Shrub"};
inline bool IsLocalVegetation(int mesh){return mesh>=int(kVegetationMeshes.size())&&mesh<int(kVegetationNames.size());}
inline const char* LocalVegetationFile(int mesh){return IsLocalVegetation(mesh)?kLocalVegetationFiles[mesh-kVegetationMeshes.size()]:nullptr;}
struct VegetationSettings {
    bool enabled=false;
    int mesh=0;
    float density=0.65f, minCoverage=0.7f, minSlope=0, maxSlope=40, range=140;
    float minHeight=0.35f,maxHeight=0.8f,alignment=0,wind=0.15f,width=1;
    float minAltitude=0.5f,maxAltitude=171;
    float clumpStrength=0.65f,clumpSize=7.0f,groundTint=0.85f;
    std::array<bool,256> layers{};
};
inline float Coverage(const VegetationSettings& s,const std::array<uint8_t,3>& a,const std::array<uint8_t,3>& b,
                      const std::array<uint8_t,3>& blend,const std::array<float,3>& w) {
    float c=0;
    for(unsigned i=0;i<3;++i) {
        const float t=blend[i]/255.0f;
        c+=w[i]*((s.layers[a[i]]?1.0f:0.0f)*(1-t)+(s.layers[b[i]]?1.0f:0.0f)*t);
    }
    return std::clamp(c,0.0f,1.0f);
}
inline float Suitability(const VegetationSettings& s,float coverage,float slope,float altitude,bool dry) {
    if(s.density<=0||!dry||coverage<s.minCoverage||coverage<=0||slope<s.minSlope||slope>=s.maxSlope||
       altitude<s.minAltitude||altitude>s.maxAltitude) return 0;
    return std::clamp(coverage*std::clamp((s.maxSlope-slope)/10.0f,0.0f,1.0f),0.0f,1.0f);
}
inline uint32_t GrassHash(uint32_t v) {
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
inline float GrassRandom(uint32_t v) {return float(GrassHash(v)>>8)/16777216.0f;}
inline unsigned GrassCandidateCount(float area,float density,uint32_t seed) {
    if(!std::isfinite(area)||!std::isfinite(density)||area<=0||density<=0)return 0;
    const float target=std::clamp(area*density,0.0f,2048.0f);
    const unsigned whole=static_cast<unsigned>(target);
    return whole+(GrassRandom(seed)<target-whole?1u:0u);
}
// Continuous, seeded value noise in world space; no block-edge seams.
inline float GrassNoise(float x,float z) {
    const int ix=int(std::floor(x)),iz=int(std::floor(z));
    const float fx=x-ix,fz=z-iz;
    const float u=fx*fx*(3-2*fx),v=fz*fz*(3-2*fz);
    const auto at=[](int a,int b){return GrassRandom(uint32_t(a)*73856093u^uint32_t(b)*19349663u^0xa73f2b1du);};
    return std::lerp(std::lerp(at(ix,iz),at(ix+1,iz),u),std::lerp(at(ix,iz+1),at(ix+1,iz+1),u),v);
}
inline float GrassClump(float x,float z,float size,float strength) {
    const float n=0.75f*GrassNoise(x/size,z/size)+0.25f*GrassNoise(x/size*2.3f+17,z/size*2.3f-11);
    // Retain a background carpet even in valleys. Dense ridges form coherent patches.
    const float t=std::clamp((n-0.23f)/0.54f,0.0f,1.0f);
    return std::lerp(1.0f,0.20f+0.80f*t*t*(3-2*t),strength);
}
inline float GrassDistanceDensity(float distance,float range) {
    const float near=std::min(32.0f,range*0.40f);
    const float t=std::clamp((distance-near)/std::max(range-near,1.0f),0.0f,1.0f);
    return std::lerp(1.0f,0.06f,t*t*(3-2*t));
}
// Sample the small CPU albedo proxy using the same repeat/clamp UV conventions as terrain.
inline std::array<float,3> SampleGrassAlbedo(const uint8_t* rgba,unsigned size,float u,float v,bool repeat) {
    if(!rgba||!size)return {0.5f,0.5f,0.5f};
    if(repeat){u-=std::floor(u);v-=std::floor(v);}else{u=std::clamp(u,0.0f,1.0f);v=std::clamp(v,0.0f,1.0f);}
    const float x=u*size-0.5f,y=v*size-0.5f;
    const int ix=int(std::floor(x)),iy=int(std::floor(y));
    const float tx=x-ix,ty=y-iy;
    auto coord=[&](int q){return repeat?unsigned((q+int(size))%int(size)):unsigned(std::clamp(q,0,int(size)-1));};
    auto pixel=[&](int a,int b,unsigned k){return float(rgba[(size_t(coord(b))*size+coord(a))*4+k])/255.0f;};
    std::array<float,3> rgb{};
    for(unsigned k=0;k<3;++k)rgb[k]=std::lerp(std::lerp(pixel(ix,iy,k),pixel(ix+1,iy,k),tx),std::lerp(pixel(ix,iy+1,k),pixel(ix+1,iy+1,k),tx),ty);
    return rgb;
}
inline std::array<float,3> GrassWeights(uint32_t seed) {
    float u=GrassRandom(seed),v=GrassRandom(seed+1);
    if(u+v>1){u=1-u;v=1-v;}
    return {1-u-v,u,v};
}
inline float GrassFade(float distance,float range) {
    return std::clamp((range-distance)/std::max(range*0.2f,1.0f),0.0f,1.0f);
}
inline bool ValidVegetation(const VegetationSettings& s) {
    const auto between=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
    return s.mesh>=0&&s.mesh<int(kVegetationNames.size())&&between(s.density,0,32)&&between(s.width,0.25f,2.5f)&&between(s.clumpStrength,0,1)&&between(s.clumpSize,1,40)&&between(s.groundTint,0,1)&&
      between(s.minCoverage,0.1f,1)&&between(s.minSlope,0,60)&&between(s.maxSlope,1,65)&&s.minSlope<s.maxSlope&&
      between(s.range,30,240)&&between(s.minHeight,0.05f,5)&&between(s.maxHeight,0.05f,5)&&s.minHeight<=s.maxHeight&&
      between(s.alignment,0,1)&&between(s.wind,0,0.5f)&&between(s.minAltitude,0,171)&&
      between(s.maxAltitude,0,171)&&s.minAltitude<=s.maxAltitude;
}
inline bool SaveVegetation(const std::filesystem::path& p,const VegetationSettings& s,std::string& error) {
    auto tmp=p;tmp+=".tmp";
    try {
        if(p.empty()||!ValidVegetation(s)) throw std::runtime_error("Invalid vegetation settings or unavailable editor state");
        std::filesystem::create_directories(p.parent_path());
        std::ofstream out(tmp,std::ios::trunc);
        out<<std::setprecision(9)<<"PW_VEGETATION_3\n"<<s.enabled<<' '<<s.mesh<<' '<<s.density<<' '<<s.minCoverage<<' '
           <<s.minSlope<<' '<<s.maxSlope<<' '<<s.range<<' '<<s.minHeight<<' '<<s.maxHeight<<' '<<s.alignment<<' '
           <<s.wind<<' '<<s.minAltitude<<' '<<s.maxAltitude<<' '<<s.width<<' '<<s.clumpStrength<<' '<<s.clumpSize<<' '<<s.groundTint<<'\n';
        for(bool enabled:s.layers)out<<(enabled?'1':'0');
        out<<'\n';out.close();
        if(!out)throw std::runtime_error("Vegetation settings write failed");
        std::filesystem::rename(tmp,p);error.clear();return true;
    }catch(const std::exception& e){std::error_code ec;if(!p.empty())std::filesystem::remove(tmp,ec);error=e.what();return false;}
}
inline bool LoadVegetation(const std::filesystem::path& p,VegetationSettings& s) {
    try {
        if(p.empty()||!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>4096)return false;
        std::ifstream in(p);std::string version,bits,extra;VegetationSettings c;
        if(!(in>>version>>c.enabled>>c.mesh>>c.density>>c.minCoverage>>c.minSlope>>c.maxSlope>>c.range
             >>c.minHeight>>c.maxHeight>>c.alignment>>c.wind>>c.minAltitude>>c.maxAltitude))return false;
        if(version=="PW_VEGETATION_3"){if(!(in>>c.width>>c.clumpStrength>>c.clumpSize>>c.groundTint))return false;}
        else if(version=="PW_VEGETATION_2"){if(!(in>>c.width))return false;}
        else if(version!="PW_VEGETATION_1")return false;
        if(!(in>>bits)||bits.size()!=256||!ValidVegetation(c)||(in>>extra))return false;
        for(unsigned i=0;i<256;++i){if(bits[i]!='0'&&bits[i]!='1')return false;c.layers[i]=bits[i]=='1';}
        s=c;return true;
    }catch(...){return false;}
}
}

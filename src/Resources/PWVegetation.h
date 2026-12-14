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
inline constexpr std::array<const char*,8> kVegetationNames{"Rice / reeds","Wheat / long grass","Wheat field","Bush","Bush A","Bush B","Flower bed 1","Flower bed 2"};
struct VegetationSettings {
    bool enabled=false;
    int mesh=0;
    float density=0.65f, minCoverage=0.7f, minSlope=0, maxSlope=40, range=140;
    float minHeight=0.35f,maxHeight=0.8f,alignment=0,wind=0.15f;
    float minAltitude=0.5f,maxAltitude=171;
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
    if(!dry||coverage<s.minCoverage||coverage<=0||slope<s.minSlope||slope>=s.maxSlope||
       altitude<s.minAltitude||altitude>s.maxAltitude) return 0;
    return std::clamp(s.density*coverage*std::clamp((s.maxSlope-slope)/10.0f,0.0f,1.0f),0.0f,1.0f);
}
inline uint32_t GrassHash(uint32_t v) {
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
inline float GrassRandom(uint32_t v) {return float(GrassHash(v)>>8)/16777216.0f;}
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
    return s.mesh>=0&&s.mesh<int(kVegetationMeshes.size())&&between(s.density,0,1)&&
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
        out<<std::setprecision(9)<<"PW_VEGETATION_1\n"<<s.enabled<<' '<<s.mesh<<' '<<s.density<<' '<<s.minCoverage<<' '
           <<s.minSlope<<' '<<s.maxSlope<<' '<<s.range<<' '<<s.minHeight<<' '<<s.maxHeight<<' '<<s.alignment<<' '
           <<s.wind<<' '<<s.minAltitude<<' '<<s.maxAltitude<<'\n';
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
             >>c.minHeight>>c.maxHeight>>c.alignment>>c.wind>>c.minAltitude>>c.maxAltitude>>bits)||
             version!="PW_VEGETATION_1"||bits.size()!=256||!ValidVegetation(c)||(in>>extra))return false;
        for(unsigned i=0;i<256;++i){if(bits[i]!='0'&&bits[i]!='1')return false;c.layers[i]=bits[i]=='1';}
        s=c;return true;
    }catch(...){return false;}
}
}

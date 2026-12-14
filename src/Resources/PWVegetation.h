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
#include <vector>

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
    int mixMesh2=9,mixMesh3=10;
    float mixWeight2=0,mixWeight3=0;
    float bleedMargin=0,bleedStrength=0.16f,bleedPatchSize=3;
    unsigned instanceLimit=131072;
    std::array<bool,256> bleedLayers{};
    float surfaceDetail=0.75f;
    std::string presetName;
    bool operator==(const VegetationSettings&) const = default;
};
inline float LayerCoverage(const std::array<bool,256>& allowed,const std::array<uint8_t,3>& a,const std::array<uint8_t,3>& b,
                      const std::array<uint8_t,3>& blend,const std::array<float,3>& w) {
    float c=0;
    for(unsigned i=0;i<3;++i) {
        const float t=blend[i]/255.0f;
        c+=w[i]*((allowed[a[i]]?1.0f:0.0f)*(1-t)+(allowed[b[i]]?1.0f:0.0f)*t);
    }
    return std::clamp(c,0.0f,1.0f);
}
inline float Coverage(const VegetationSettings& s,const std::array<uint8_t,3>& a,const std::array<uint8_t,3>& b,
                      const std::array<uint8_t,3>& blend,const std::array<float,3>& w) {
    return LayerCoverage(s.layers,a,b,blend,w);
}
inline unsigned ChooseGrassVariant(const std::array<float,3>& weights,float random) {
    const float sum=weights[0]+weights[1]+weights[2];
    if(sum<=0)return 0;
    float target=random*sum;
    for(unsigned i=0;i<3;++i){if(weights[i]>0&&target<weights[i])return i;target-=weights[i];}
    for(unsigned i=3;i>0;--i)if(weights[i-1]>0)return i-1;
    return 0;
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
// Bleed is a sparse, broken band, never a second full-density terrain rule.
inline float GrassBleedChance(float distance,float margin,float strength,float noise,float targetCoverage) {
    if(margin<=0||strength<=0||distance>=margin||targetCoverage<0.5f||noise<0.52f)return 0;
    const float t=std::clamp(1-distance/margin,0.0f,1.0f);
    const float patch=std::clamp((noise-0.52f)/0.33f,0.0f,1.0f);
    return strength*t*t*patch*targetCoverage;
}
using GrassPoint=std::array<float,2>;
struct GrassSegment{GrassPoint a,b;};
inline float GrassSegmentDistance2(GrassPoint p,const GrassSegment& s) {
    const float dx=s.b[0]-s.a[0],dz=s.b[1]-s.a[1];
    const float len=dx*dx+dz*dz;
    const float t=len>1e-8f?std::clamp(((p[0]-s.a[0])*dx+(p[1]-s.a[1])*dz)/len,0.0f,1.0f):0;
    const float x=p[0]-s.a[0]-dx*t,z=p[1]-s.a[1]-dz*t;
    return x*x+z*z;
}
// Exact contour of the linearly blended coverage inside one terrain triangle.
inline bool GrassContour(const std::array<GrassPoint,3>& p,const std::array<float,3>& coverage,float threshold,GrassSegment& result) {
    std::array<GrassPoint,3> hits{};unsigned count=0;
    for(unsigned i=0;i<3;++i){const unsigned j=(i+1)%3;
        if((coverage[i]>=threshold)==(coverage[j]>=threshold))continue;
        const float t=(threshold-coverage[i])/(coverage[j]-coverage[i]);
        hits[count++]={std::lerp(p[i][0],p[j][0],t),std::lerp(p[i][1],p[j][1],t)};
    }
    if(count!=2)return false;
    result={hits[0],hits[1]};return true;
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
inline bool ValidVegetationPresetName(const std::string& name) {
    if(name.empty()||name.size()>48||name.front()==' '||name.back()==' ')return false;
    return std::all_of(name.begin(),name.end(),[](unsigned char c){
        return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c==' '||c=='-'||c=='_';
    });
}
inline std::filesystem::path VegetationPresetPath(const std::filesystem::path& dir,const std::string& name) {
    return dir.empty()||!ValidVegetationPresetName(name)?std::filesystem::path{}:dir/(name+".cfg");
}
inline bool ValidVegetation(const VegetationSettings& s) {
    const auto between=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
    return (s.presetName.empty()||ValidVegetationPresetName(s.presetName))&&between(s.surfaceDetail,0,1)&&s.mesh>=0&&s.mesh<int(kVegetationNames.size())&&between(s.density,0,32)&&between(s.width,0.25f,2.5f)&&between(s.clumpStrength,0,1)&&between(s.clumpSize,1,40)&&between(s.groundTint,0,1)&&
      IsLocalVegetation(s.mixMesh2)&&IsLocalVegetation(s.mixMesh3)&&between(s.mixWeight2,0,1)&&between(s.mixWeight3,0,1)&&between(s.bleedMargin,0,12)&&between(s.bleedStrength,0,0.5f)&&between(s.bleedPatchSize,0.5f,15)&&s.instanceLimit>=4096&&s.instanceLimit<=131072&&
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
        out<<std::setprecision(9)<<"PW_VEGETATION_5\n"<<s.enabled<<' '<<s.mesh<<' '<<s.density<<' '<<s.minCoverage<<' '
           <<s.minSlope<<' '<<s.maxSlope<<' '<<s.range<<' '<<s.minHeight<<' '<<s.maxHeight<<' '<<s.alignment<<' '
           <<s.wind<<' '<<s.minAltitude<<' '<<s.maxAltitude<<' '<<s.width<<' '<<s.clumpStrength<<' '<<s.clumpSize<<' '<<s.groundTint<<' '<<s.mixMesh2<<' '<<s.mixMesh3<<' '<<s.mixWeight2<<' '<<s.mixWeight3<<' '<<s.bleedMargin<<' '<<s.bleedStrength<<' '<<s.bleedPatchSize<<' '<<s.instanceLimit<<' '<<s.surfaceDetail<<' '<<std::quoted(s.presetName)<<'\n';
        for(bool enabled:s.layers)out<<(enabled?'1':'0');
        out<<'\n';for(bool enabled:s.bleedLayers)out<<(enabled?'1':'0');
        out<<'\n';out.close();
        if(!out)throw std::runtime_error("Vegetation settings write failed");
        std::filesystem::rename(tmp,p);error.clear();return true;
    }catch(const std::exception& e){std::error_code ec;if(!p.empty())std::filesystem::remove(tmp,ec);error=e.what();return false;}
}
inline bool LoadVegetation(const std::filesystem::path& p,VegetationSettings& s) {
    try {
        if(p.empty()||!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>4096)return false;
        std::ifstream in(p);std::string version,bits,bleedBits,extra;VegetationSettings c;
        if(!(in>>version>>c.enabled>>c.mesh>>c.density>>c.minCoverage>>c.minSlope>>c.maxSlope>>c.range
             >>c.minHeight>>c.maxHeight>>c.alignment>>c.wind>>c.minAltitude>>c.maxAltitude))return false;
        if(version=="PW_VEGETATION_5"||version=="PW_VEGETATION_4"){if(!(in>>c.width>>c.clumpStrength>>c.clumpSize>>c.groundTint>>c.mixMesh2>>c.mixMesh3>>c.mixWeight2>>c.mixWeight3>>c.bleedMargin>>c.bleedStrength>>c.bleedPatchSize>>c.instanceLimit))return false;}
        else if(version=="PW_VEGETATION_3"){if(!(in>>c.width>>c.clumpStrength>>c.clumpSize>>c.groundTint))return false;}
        else if(version=="PW_VEGETATION_2"){if(!(in>>c.width))return false;}
        else if(version!="PW_VEGETATION_1")return false;
        if(version=="PW_VEGETATION_5"&&!(in>>c.surfaceDetail>>std::quoted(c.presetName)))return false;
        if(!(in>>bits)||bits.size()!=256||!ValidVegetation(c))return false;
        if(version=="PW_VEGETATION_5"||version=="PW_VEGETATION_4"){if(!(in>>bleedBits)||bleedBits.size()!=256)return false;for(unsigned i=0;i<256;++i){if(bleedBits[i]!='0'&&bleedBits[i]!='1')return false;c.bleedLayers[i]=bleedBits[i]=='1';}}
        if(in>>extra)return false;
        for(unsigned i=0;i<256;++i){if(bits[i]!='0'&&bits[i]!='1')return false;c.layers[i]=bits[i]=='1';}
        s=c;return true;
    }catch(...){return false;}
}
inline std::vector<std::string> ListVegetationPresets(const std::filesystem::path& dir) {
    std::vector<std::string> names;
    try {
        if(dir.empty()||!std::filesystem::is_directory(dir))return names;
        for(const auto& entry:std::filesystem::directory_iterator(dir)){
            if(entry.is_regular_file()&&entry.path().extension()==".cfg"){
                const auto name=entry.path().stem().string();
                if(ValidVegetationPresetName(name))names.push_back(name);
            }
        }
        std::sort(names.begin(),names.end());
        if(names.size()>128)names.resize(128);
    }catch(...){names.clear();}
    return names;
}
inline bool SaveNamedVegetation(const std::filesystem::path& dir,const std::string& name,VegetationSettings& live,bool overwrite,std::string& error){
    const auto path=VegetationPresetPath(dir,name);
    if(path.empty()){error="Use 1-48 letters, numbers, spaces, hyphens or underscores";return false;}
    try {
        if(!overwrite&&std::filesystem::exists(path)){error="Preset exists; use Update named preset to overwrite";return false;}
        auto candidate=live;candidate.presetName=name;
        if(!SaveVegetation(path,candidate,error))return false;
        live=std::move(candidate);return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
inline bool LoadNamedVegetation(const std::filesystem::path& dir,const std::string& name,VegetationSettings& live,std::string& error){
    auto candidate=live;
    if(!LoadVegetation(VegetationPresetPath(dir,name),candidate)){error="Preset unavailable or invalid";return false;}
    candidate.presetName=name;live=std::move(candidate);error.clear();return true;
}
inline bool GrassCacheReusable(double age,float movement2,float directionDot) {
    return age>=0&&age<0.22&&movement2<1.0f&&directionDot>0.9986f;
}

}

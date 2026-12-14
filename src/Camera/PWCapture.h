// PW editor-only camera paths and capture policy. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <vector>
#include <cstdint>
namespace pw {
using CapturePoint=std::array<float,3>;
struct CaptureKey {CapturePoint eye{},focus{};};
inline bool ValidCaptureKey(const CaptureKey& k){
    float distance=0,horizontal=0;
    for(unsigned i=0;i<3;++i){
        if(!std::isfinite(k.eye[i])||!std::isfinite(k.focus[i])||std::abs(k.eye[i])>100000||std::abs(k.focus[i])>100000)return false;
        const float d=k.focus[i]-k.eye[i];distance+=d*d;if(i!=1)horizontal+=d*d;
    }
    return distance>0.01f&&horizontal>0.0001f;
}
inline float CaptureSpline(float a,float b,float c,float d,float t){
    return 0.5f*((2*b)+(-a+c)*t+(2*a-5*b+4*c-d)*t*t+(-a+3*b-3*c+d)*t*t*t);
}
inline CaptureKey SampleCapturePath(const std::vector<CaptureKey>& keys,float seconds,float segment,bool smooth){
    if(keys.empty())return {};
    if(keys.size()==1)return keys.front();
    const float u=std::clamp(seconds/std::max(segment,0.1f),0.0f,float(keys.size()-1));
    const size_t b=std::min(size_t(u),keys.size()-2),c=b+1,a=b?b-1:b,d=std::min(c+1,keys.size()-1);
    const float t=u-float(b);
    CaptureKey out;
    for(unsigned i=0;i<3;++i){
        const auto sample=[&](const auto& p0,const auto& p1,const auto& p2,const auto& p3){return smooth?CaptureSpline(p0[i],p1[i],p2[i],p3[i],t):std::lerp(p1[i],p2[i],t);};
        out.eye[i]=sample(keys[a].eye,keys[b].eye,keys[c].eye,keys[d].eye);
        out.focus[i]=sample(keys[a].focus,keys[b].focus,keys[c].focus,keys[d].focus);
    }
    if(!ValidCaptureKey(out)){
        // A look-at spline can cross its own camera position. Keep a valid endpoint direction.
        const auto& k=t<0.5f?keys[b]:keys[c];
        for(unsigned i=0;i<3;++i)out.focus[i]=out.eye[i]+k.focus[i]-k.eye[i];
    }
    return out;
}
inline std::filesystem::path CaptureFolder(){
    if(const char* home=std::getenv("HOME");home&&*home)return std::filesystem::path(home)/"Pictures"/"Black and White PW";
    return std::filesystem::path("captures");
}
inline std::filesystem::path UniqueCapture(const std::filesystem::path& folder,const std::string& prefix,const std::string& extension){
    const auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    for(unsigned n=0;n<1000;++n){
        auto p=folder/(prefix+std::to_string(stamp)+"-"+std::to_string(n)+extension);
        if(!std::filesystem::exists(p))return p;
    }
    throw std::runtime_error("Could not allocate capture name");
}
inline bool ValidCapturePath(const std::vector<CaptureKey>& keys,float segment,int fps){
    return keys.size()>=2&&keys.size()<=64&&std::isfinite(segment)&&segment>=0.5f&&segment<=60&&fps>=24&&fps<=60&&
        (keys.size()-1)*segment<=180&&std::all_of(keys.begin(),keys.end(),ValidCaptureKey);
}
inline unsigned CaptureFrames(size_t keys,float segment,int fps){return keys<2?0:unsigned(std::ceil((keys-1)*segment*fps))+1;}
inline bool SaveCapturePath(const std::filesystem::path& path,const std::vector<CaptureKey>& keys,float segment,int fps,bool smooth,std::string& status){
    try{
        if(!ValidCapturePath(keys,segment,fps)||path.empty()||path.extension()!=".pwcam")throw std::runtime_error("Invalid path: need 2-64 valid poses, <=180 seconds and .pwcam filename");
        if(std::filesystem::exists(path))throw std::runtime_error("Path already exists; choose a new filename");
        if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path());
        auto temp=path;temp+=".tmp";
        std::ofstream out(temp);out<<std::setprecision(9)<<"PW_CAMERA_PATH_1 "<<keys.size()<<' '<<segment<<' '<<fps<<' '<<smooth<<'\n';
        for(const auto& k:keys){for(float v:k.eye)out<<v<<' ';for(float v:k.focus)out<<v<<' ';out<<'\n';}
        out.close();if(!out)throw std::runtime_error("Path write failed");
        std::filesystem::rename(temp,path);status="Camera path saved: "+path.string();return true;
    }catch(const std::exception& e){status=e.what();return false;}
}
inline bool LoadCapturePath(const std::filesystem::path& path,std::vector<CaptureKey>& keys,float& segment,int& fps,bool& smooth,std::string& status){
    try{
        if(std::filesystem::file_size(path)>65536)throw std::runtime_error("Path file too large");
        std::ifstream in(path);std::string magic,extra;size_t count;float s;int f;bool curve;
        if(!(in>>magic>>count>>s>>f>>curve)||magic!="PW_CAMERA_PATH_1"||count<2||count>64)throw std::runtime_error("Invalid camera path");
        std::vector<CaptureKey> result(count);
        for(auto& k:result){for(float& v:k.eye)if(!(in>>v))throw std::runtime_error("Invalid position");for(float& v:k.focus)if(!(in>>v))throw std::runtime_error("Invalid focus");}
        if((in>>extra)||!ValidCapturePath(result,s,f))throw std::runtime_error("Invalid camera path values");
        keys=std::move(result);segment=s;fps=f;smooth=curve;status="Camera path loaded";return true;
    }catch(const std::exception& e){status=e.what();return false;}
}
struct CaptureState {
    std::string folder=CaptureFolder().string(),status,pathFilename="flight.pwcam";
    std::vector<CaptureKey> keys;
    float segment=5,elapsed=0;
    int fps=30;
    bool smooth=true,photo=false,playing=false,recording=false,encoding=false,hideHand=true;
    std::string recoverFolder;
    int recoverFps=30;
    unsigned frame=0,total=0;
    std::filesystem::path take,pending;
};
}

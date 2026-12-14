// PW render-only deterministic weather and periodic cloud field. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
namespace pw {
inline constexpr std::array<const char*,6> kWeatherNames{"Clear","Partly cloudy","Overcast","Rain","Storm","Fog"};
struct WeatherSample {
    float coverage=0, darkness=0, wind=0, fog=0, rain=0;
};
inline constexpr std::array<WeatherSample,6> kWeatherSamples{{
    {0.06f,0.00f,0.15f,0.00f,0.00f},
    {0.40f,0.08f,0.30f,0.03f,0.00f},
    {0.82f,0.32f,0.48f,0.12f,0.00f},
    {0.92f,0.45f,0.65f,0.32f,0.65f},
    {0.98f,0.65f,1.00f,0.45f,1.00f},
    {0.66f,0.26f,0.12f,0.85f,0.00f}
}};
inline uint32_t WeatherHash(uint32_t x) {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}
inline float WeatherRandom(uint32_t x){return float(WeatherHash(x)>>8)/16777216.0f;}
inline WeatherSample WeatherMix(WeatherSample a,WeatherSample b,float t){
    t=std::clamp(t,0.0f,1.0f);
    return {std::lerp(a.coverage,b.coverage,t),std::lerp(a.darkness,b.darkness,t),
        std::lerp(a.wind,b.wind,t),std::lerp(a.fog,b.fog,t),std::lerp(a.rain,b.rain,t)};
}
// A transition graph, not independent random jumps between every weather type.
inline int NextWeather(int state,uint32_t seed,uint32_t sequence){
    constexpr int next[6][4]={{0,1,1,5},{0,1,2,2},{1,2,3,5},{2,3,4,1},{3,3,2,4},{0,1,2,5}};
    return next[std::clamp(state,0,5)][WeatherHash(seed^WeatherHash(sequence))%4];
}
struct WeatherController {
    WeatherSample sample{},start{};
    int target=0;
    uint32_t sequence=0,seed=0;
    float elapsed=0,hold=0;
    bool active=false,automatic=false;
    void Update(float dt,bool enabled,bool autoMode,int manual,uint32_t newSeed,float transition,float interval){
        dt=std::clamp(dt,0.0f,0.25f);
        transition=std::clamp(transition,1.0f,120.0f);interval=std::max(transition,std::clamp(interval,15.0f,600.0f));
        manual=std::clamp(manual,0,5);
        if(!enabled){*this={};return;}
        if(!active){
            active=true;automatic=autoMode;seed=newSeed;target=manual;
            // Starting preview is immediate; subsequent preset changes smoothly blend.
            sample=start=kWeatherSamples[target];elapsed=transition;hold=0;return;
        }
        if(automatic!=autoMode||seed!=newSeed){
            automatic=autoMode;seed=newSeed;sequence=0;hold=0;start=sample;elapsed=0;target=manual;
        }
        if(!autoMode&&target!=manual){start=sample;elapsed=0;hold=0;target=manual;}
        elapsed=std::min(elapsed+dt,transition);
        const float t=elapsed/transition;
        sample=WeatherMix(start,kWeatherSamples[target],t*t*(3-2*t));
        if(elapsed>=transition&&autoMode){
            hold+=dt;
            if(hold>=interval){hold=0;start=sample;elapsed=0;target=NextWeather(target,seed,++sequence);}
        }
    }
    void Advance(float transition){
        if(active){sample=start=kWeatherSamples[target];elapsed=transition;hold=0;}
    }
};
inline constexpr unsigned kRainBasePerChunk=12,kRainMaxPerChunk=24,kRainChunkCount=27;
inline constexpr unsigned kRainStreakCap=kRainMaxPerChunk*kRainChunkCount,kRainSplashCap=96,kRainBatch=96;
inline constexpr float kRainChunk=28.0f;
inline uint32_t RainChunkSeed(int x,int y,int z,uint32_t seed){return WeatherHash(uint32_t(x)*73856093u^uint32_t(y)*83492791u^uint32_t(z)*19349663u^seed);}
inline unsigned RainStreakCount(float amount,float density){
    return unsigned(std::lround(kRainBasePerChunk*kRainChunkCount*std::clamp(amount*density,0.0f,2.0f)));
}
inline float WetnessStep(float wet,float rain,float dt){
    const float target=std::clamp(rain*1.5f,0.0f,1.0f);
    return std::clamp(wet+(target-wet)*(1-std::exp(-std::max(dt,0.0f)/(target>wet?8.0f:45.0f))),0.0f,1.0f);
}
struct StormEffects {
    float wetness=0,flash=0,untilStrike=5,thunderDelay=-1,azimuth=0;
    uint32_t strikes=0;
    bool Update(float dt,bool active,float rain,float storm,bool lightning,uint32_t seed,bool test){
        if(!active){*this={};return false;}
        wetness=WetnessStep(wetness,rain,dt);
        flash=std::max(0.0f,flash-dt*4.0f);
        bool thunder=false;
        if(thunderDelay>=0){thunderDelay-=dt;if(thunderDelay<0)thunder=true;}
        if(!lightning){flash=0;thunderDelay=-1;untilStrike=5;return false;}
        if(storm>0.7f)untilStrike-=dt;else untilStrike=5;
        if(test||(storm>0.7f&&untilStrike<=0)){
            const auto id=WeatherHash(seed^++strikes);
            azimuth=WeatherRandom(id)*6.2831853f;flash=1;
            thunderDelay=0.7f+WeatherRandom(id+1)*2.8f;
            untilStrike=10+WeatherRandom(id+2)*17;
        }
        return thunder;
    }
};
inline std::vector<int16_t> BuildThunderPCM(){
    constexpr int rate=22050,count=rate*4;
    std::vector<int16_t> samples(count);
    float low=0,mid=0;
    for(int i=0;i<count;++i){
        const float t=float(i)/rate;
        const float white=2*WeatherRandom(uint32_t(i)+0x531b23u)-1;
        low+=0.018f*(white-low);mid+=0.09f*(white-mid);
        const float attack=std::min(1.0f,t*22);
        const float envelope=attack*std::exp(-t*1.1f)*(0.70f+0.30f*std::sin(t*7.0f)*std::sin(t*7.0f));
        const float crack=mid*std::exp(-t*13.0f)*1.4f;
        samples[i]=int16_t(std::lround(std::clamp((low*4.5f+mid*1.0f)*envelope+crack*attack,-0.9f,0.9f)*32767));
    }
    return samples;
}
// Keep the original 12 candidates and their probabilities at density <= 1.
inline float RainCandidateChance(unsigned candidate,float effectiveDensity){
    if(candidate>=kRainMaxPerChunk)return 0;
    return std::clamp(effectiveDensity-(candidate>=kRainBasePerChunk?1.0f:0.0f),0.0f,1.0f);
}
// Integral of a ground-level density that declines linearly to zero at fogTop.
inline float FogPrimitive(float y,float base,float thickness){
    const float h=y-base;
    if(h<=0)return h;
    if(h>=thickness)return thickness*0.5f;
    return h-h*h/(2*thickness);
}
inline float FogRayDensity(float eye,float end,float base,float thickness){
    thickness=std::max(thickness,1.0f);
    if(std::abs(end-eye)<0.001f)return std::clamp(1-(eye-base)/thickness,0.0f,1.0f);
    return std::clamp((FogPrimitive(end,base,thickness)-FogPrimitive(eye,base,thickness))/(end-eye),0.0f,1.0f);
}
inline float PeriodicCloudNoise(float x,float y,int period,uint32_t seed){
    const int ix=int(std::floor(x)),iy=int(std::floor(y));
    float u=x-ix,v=y-iy;u=u*u*(3-2*u);v=v*v*(3-2*v);
    auto at=[&](int a,int b){a=(a%period+period)%period;b=(b%period+period)%period;
        return WeatherRandom(uint32_t(a)*73856093u^uint32_t(b)*19349663u^seed);};
    return std::lerp(std::lerp(at(ix,iy),at(ix+1,iy),u),std::lerp(at(ix,iy+1),at(ix+1,iy+1),u),v);
}
inline float CloudFractal(float u,float v,uint32_t seed){
    float sum=0,weight=0.54f;
    for(int period:{4,8,16,32,64}){
        sum+=weight*PeriodicCloudNoise(u*period,v*period,period,seed+uint32_t(period)*151u);
        weight*=0.49f;
    }
    return std::clamp(sum,0.0f,1.0f);
}
// One 256x256 RGBA texture; two independent density fields, generated once.
inline std::vector<uint8_t> BuildCloudNoise(unsigned size=256){
    if(size==0||size>512)return {};
    std::vector<uint8_t> out(size_t(size)*size*4);
    for(unsigned y=0;y<size;++y)for(unsigned x=0;x<size;++x){
        const float u=(x+0.5f)/size,v=(y+0.5f)/size;
        const auto k=(size_t(y)*size+x)*4;
        out[k]=uint8_t(std::lround(255*CloudFractal(u,v,7117)));
        out[k+1]=uint8_t(std::lround(255*CloudFractal(u,v,9133)));
        out[k+2]=0;out[k+3]=255;
    }
    return out;
}
}

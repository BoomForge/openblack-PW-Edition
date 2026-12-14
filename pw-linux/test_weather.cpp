#include "Resources/PWWeather.h"
#include <cassert>
int main(){
    using namespace pw;
    WeatherController a,b;
    assert(WetnessStep(0,1,1)>0&&WetnessStep(1,0,1)<1);
    StormEffects storm;assert(!storm.Update(0,true,1,1,true,12,true)&&storm.flash==1);
    bool thunder=false;for(int i=0;i<20;++i)thunder|=storm.Update(0.25f,true,1,1,true,12,false);
    assert(thunder&&storm.flash==0&&storm.wetness>0);
    assert(!storm.Update(0,false,0,0,false,12,false)&&storm.wetness==0);
    const auto pcm=BuildThunderPCM();assert(pcm.size()==88200&&pcm==BuildThunderPCM()&&*std::max_element(pcm.begin(),pcm.end())>100);
    assert(RainChunkSeed(1,2,3,4)==RainChunkSeed(1,2,3,4)&&RainChunkSeed(1,2,3,4)!=RainChunkSeed(2,2,3,4));
    assert(RainStreakCount(0,1)==0&&RainStreakCount(1,1)==324&&RainStreakCount(1,2)==648);
    assert(RainStreakCount(1,0.85f)==275&&RainStreakCount(1,3)==648);
    assert(kRainSplashCap==96&&kRainBatch==96);
    assert(RainCandidateChance(0,0.85f)==0.85f&&RainCandidateChance(12,0.85f)==0);
    assert(RainCandidateChance(11,1.5f)==1&&RainCandidateChance(12,1.5f)==0.5f);
    assert(RainCandidateChance(23,2)==1&&RainCandidateChance(24,2)==0);
    assert(FogRayDensity(100,200,0,40)==0&&FogRayDensity(0,0,0,40)==1);
    assert(std::abs(FogRayDensity(0,40,0,40)-0.5f)<1e-6f);
    assert(std::abs(FogRayDensity(40,0,0,40)-0.5f)<1e-6f);
    assert(std::abs(FogRayDensity(100,0,0,40)-0.2f)<1e-6f);
    assert(std::abs(FogRayDensity(20,20,0,40)-0.5f)<1e-6f);
    a.Update(0,true,false,0,17,2,15);
    assert(a.sample.coverage==kWeatherSamples[0].coverage);
    a.Update(0.25f,true,false,4,17,2,15);
    assert(a.target==4&&a.sample.darkness>0&&a.sample.darkness<kWeatherSamples[4].darkness);
    for(int i=0;i<8;++i)a.Update(0.25f,true,false,4,17,2,15);
    assert(a.sample.rain==1&&a.sample.wind==1);
    a.Update(0,true,false,1,17,2,15);a.Advance(2);
    assert(a.sample.coverage==kWeatherSamples[1].coverage);
    a.Update(0,false,false,1,17,2,15);assert(!a.active&&a.sample.coverage==0);
    for(int i=0;i<1200;++i){
        a.Update(0.25f,true,true,1,1741,1,15);
        b.Update(0.25f,true,true,1,1741,1,15);
        assert(a.target==b.target&&a.sample.coverage==b.sample.coverage);
    }
    assert(a.sequence>0&&a.target>=0&&a.target<6);
    assert(std::abs(CloudFractal(0.125f,0.25f,77)-CloudFractal(1.125f,0.25f,77))<1e-5f);
    assert(std::abs(CloudFractal(0.125f,0.25f,77)-CloudFractal(0.125f,1.25f,77))<1e-5f);
    auto tex=BuildCloudNoise(64);assert(tex.size()==64*64*4&&tex==BuildCloudNoise(64));
    assert(*std::min_element(tex.begin(),tex.end())==0&&*std::max_element(tex.begin(),tex.end())==255);
    assert(BuildCloudNoise(0).empty()&&BuildCloudNoise(513).empty());
}

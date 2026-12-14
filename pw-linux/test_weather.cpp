#include "Resources/PWWeather.h"
#include <cassert>
int main(){
    using namespace pw;
    WeatherController a,b;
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

#include "Resources/PWVegetation.h"
#include <cassert>
#include <chrono>
int main(){
    pw::VegetationSettings s;s.enabled=true;s.layers[8]=true;
    std::array<uint8_t,3> grass{8,8,8},sand{4,4,4},zero{0,0,0},mixed{128,128,128};
    std::array<float,3> w{0.2f,0.3f,0.5f};
    assert(pw::Coverage(s,grass,sand,zero,w)==1);
    assert(pw::Coverage(s,sand,sand,zero,w)==0);
    assert(pw::Coverage(s,grass,sand,mixed,w)<0.5f);
    assert(pw::Suitability(s,0,0,20,true)==0);
    assert(pw::Suitability(s,0.5f,0,20,true)==0);
    assert(pw::Suitability(s,1,45,20,true)==0);
    assert(pw::Suitability(s,1,0,20,false)==0);
    assert(pw::Suitability(s,1,0,0,true)==0);
    assert(pw::Suitability(s,1,0,20,true)>pw::Suitability(s,1,38,20,true));
    assert(pw::GrassWeights(123)==pw::GrassWeights(123));
    for(unsigned i=0;i<1000;++i){auto a=pw::GrassWeights(i);assert(a[0]>=-1e-6f&&a[1]>=0&&a[2]>=0&&std::abs(a[0]+a[1]+a[2]-1)<1e-6f);}
    assert(pw::GrassFade(140,140)==0&&pw::GrassFade(50,140)==1);
    auto p=std::filesystem::temp_directory_path()/("pw-grass-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))/"vegetation.cfg";
    std::string error;assert(pw::SaveVegetation(p,s,error));pw::VegetationSettings t;
    assert(pw::LoadVegetation(p,t)&&t.enabled&&t.layers[8]&&!t.layers[4]&&t.maxSlope==s.maxSlope);
    s.minSlope=60;assert(!pw::SaveVegetation(p,s,error));assert(pw::LoadVegetation(p,t)&&t.maxSlope==40);
    {std::ofstream out(p);out<<"bad";}
    assert(!pw::LoadVegetation(p,t)&&t.layers[8]);std::filesystem::remove_all(p.parent_path());
}

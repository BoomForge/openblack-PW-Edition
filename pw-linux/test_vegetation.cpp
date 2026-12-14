#include "Resources/PWVegetation.h"
#include <cassert>
#include <chrono>
int main(){
    pw::VegetationSettings s;s.enabled=true;s.layers[8]=true;
    assert(pw::ChooseGrassVariant({1,0,0},0.99f)==0);
    assert(pw::ChooseGrassVariant({1,1,1},0.5f)==1);
    assert(pw::ChooseGrassVariant({1,1,1},0.95f)==2);
    assert(pw::ChooseGrassVariant({0,1,0},0.1f)==1);
    assert(pw::GrassBleedChance(0,4,0.2f,0.4f,1)==0);
    assert(pw::GrassBleedChance(4,4,0.2f,1,1)==0);
    assert(pw::GrassBleedChance(1,4,0.2f,1,0.4f)==0);
    assert(pw::GrassBleedChance(1,4,0.2f,1,1)>pw::GrassBleedChance(3,4,0.2f,1,1));
    pw::GrassSegment edge;
    assert(pw::GrassContour({{{0,0},{10,0},{0,10}}},{1,0,0},0.5f,edge));
    assert(std::abs(pw::GrassSegmentDistance2({0,0},edge)-12.5f)<0.001f);
    assert(!pw::GrassContour({{{0,0},{10,0},{0,10}}},{0,0,0},0.5f,edge));
    assert(pw::GrassCacheReusable(0.1,0.5f,1)&&!pw::GrassCacheReusable(0.3,0,1)&&!pw::GrassCacheReusable(0.1,2,1)&&!pw::GrassCacheReusable(0.1,0,0.95f));
    assert(!pw::ValidVegetationPresetName("../bad")&&!pw::ValidVegetationPresetName(" bad")&&pw::ValidVegetationPresetName("Dense Meadow 1"));
    s.surfaceDetail=0.9f;s.presetName="Dense Meadow 1";
    s.mixWeight2=0.45f;s.mixWeight3=0.15f;s.bleedMargin=3;s.bleedLayers[4]=true;s.instanceLimit=65536;
    assert(pw::GrassCandidateCount(50,1,12)==50&&pw::GrassCandidateCount(50,4,12)==200&&pw::GrassCandidateCount(50,0,12)==0);
    assert(pw::GrassCandidateCount(1000,4,12)==2048);
    assert(pw::GrassCandidateCount(50,16,12)==800);
    assert(pw::GrassClump(10,20,7,0)==1);
    assert(pw::GrassClump(10,20,7,1)>=0.2f&&pw::GrassClump(10,20,7,1)<=1);
    assert(std::abs(pw::GrassNoise(0.99999f,2)-pw::GrassNoise(1.00001f,2))<0.001f);
    assert(pw::GrassDistanceDensity(0,100)==1&&pw::GrassDistanceDensity(100,100)<0.1f);
    const uint8_t pixels[]{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    auto rgb=pw::SampleGrassAlbedo(pixels,2,0.25f,0.25f,true);assert(rgb[0]==1&&rgb[1]==0);
    assert(pw::SampleGrassAlbedo(pixels,2,1.25f,0.25f,true)==rgb);
    assert(pw::SampleGrassAlbedo(pixels,2,-1,0.25f,false)==rgb);
    s.clumpStrength=0.9f;s.clumpSize=12;s.groundTint=0.75f;
    assert(pw::IsLocalVegetation(8)&&!pw::IsLocalVegetation(7)&&!pw::IsLocalVegetation(16));
    assert(std::string(pw::LocalVegetationFile(8))=="grass_01");
    s.mesh=8;s.width=1.75f;s.density=3.0f;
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
    assert(pw::LoadVegetation(p,t)&&t.enabled&&t.layers[8]&&!t.layers[4]&&t.maxSlope==s.maxSlope&&t.mesh==8&&t.width==1.75f&&t.density==3.0f&&t.clumpStrength==0.9f&&t.clumpSize==12&&t.groundTint==0.75f&&t.mixWeight2==0.45f&&t.mixWeight3==0.15f&&t.bleedMargin==3&&t.bleedLayers[4]&&t.instanceLimit==65536&&t.surfaceDetail==0.9f&&t.presetName=="Dense Meadow 1");
    auto dir=p.parent_path()/"presets";
    assert(pw::SaveNamedVegetation(dir,"Meadow",s,false,error)&&s.presetName=="Meadow");
    assert(!pw::SaveNamedVegetation(dir,"Meadow",s,false,error));
    assert(pw::ListVegetationPresets(dir)==std::vector<std::string>{"Meadow"});
    s.density=12;assert(pw::LoadNamedVegetation(dir,"Meadow",s,error)&&s.density==3.0f);
    assert(!pw::LoadNamedVegetation(dir,"../Meadow",s,error));
    assert(pw::SaveNamedVegetation(dir,"Meadow",s,true,error));
    s.minSlope=60;assert(!pw::SaveVegetation(p,s,error));assert(pw::LoadVegetation(p,t)&&t.maxSlope==40);
    {std::ofstream out(p);out<<"PW_VEGETATION_3\n1 8 2 0.7 0 40 140 0.35 0.8 0 0.15 0.5 171 1.5 0.65 7 0.85\n"<<std::string(256,'0')<<"\n";}
    assert(pw::LoadVegetation(p,t)&&t.mixWeight2==0&&t.bleedMargin==0&&t.instanceLimit==131072);
    {std::ofstream out(p);out<<"PW_VEGETATION_2\n1 8 2 0.7 0 40 140 0.35 0.8 0 0.15 0.5 171 1.5\n"<<std::string(256,'0')<<"\n";}
    assert(pw::LoadVegetation(p,t)&&t.width==1.5f&&t.mesh==8&&t.clumpSize==7);
    {std::ofstream out(p);out<<"PW_VEGETATION_1\n1 0 0.65 0.7 0 40 140 0.35 0.8 0 0.15 0.5 171\n"<<std::string(256,'0')<<"\n";}
    assert(pw::LoadVegetation(p,t)&&t.width==1&&t.mesh==0&&t.density==0.65f);
    t.layers[8]=true;
    {std::ofstream out(p);out<<"bad";}
    assert(!pw::LoadVegetation(p,t)&&t.layers[8]);std::filesystem::remove_all(p.parent_path());
}

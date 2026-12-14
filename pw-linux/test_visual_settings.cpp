#include "Resources/PWVisualSettings.h"
#include <cassert>
#include <chrono>
struct Config {
#define DECL(T,K,L,H) T K{};
PW_VISUAL_FIELDS(DECL)
#undef DECL
int unrelated=42;
};
int main(){
    auto dir=std::filesystem::temp_directory_path()/("pw-visual-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto path=dir/"visual-custom.cfg";
    Config a,b; a.pwShadowQuality=4;a.pwTerrainNormalSmooth=0.75f;a.pwTemperature=-0.4f;a.pwPBR=true;a.pwDistanceDOF=0.25f;a.pwDOFStart=300.0f;a.pwDOFRange=800.0f;a.pwTerrainTextureScale=4.5f;a.pwTerrainBumpScale=2.0f;a.pwTerrainDetailScale=24.0f;a.pwTerrainBumpAmount=0.75f;a.pwTerrainDetailAmount=0.25f;
    a.pwShoreFoam=true;a.pwFoamIntensity=0.75f;a.pwFoamWidth=8;a.pwFoamSpeed=0.8f;a.pwFoamBreakup=0.65f;a.pwFoamWash=0.55f;
    a.pwFoamTextured=true;a.pwFoamUseOverride=true;a.pwFoamTextureScale=12;a.pwFoamFlow=0.65f;
    a.pwWeatherEnabled=true;a.pwWeatherAutomatic=true;a.pwWeatherPreset=4;a.pwWeatherSeed=123;a.pwWeatherTransition=8;a.pwCloudAltitude=300;a.pwCloudOpacity=0.7f;
    a.pwFogHeight=55;a.pwFogDensity=0.7f;a.pwFogDistance=190;a.pwRainStreaks=false;a.pwRainSplashes=true;a.pwSplashRadius=35;a.pwRainDensity=0.75f;a.pwSplashDensity=0.6f;
    a.pwWetSurfaces=false;a.pwCloudShadowStrength=0.4f;a.pwLightningStrength=0.3f;a.pwThunderVolume=0.25f;
    a.pwGroundTrees=true;a.pwCleanFoliage=true;a.pwFoliageCutoff=0.4f;a.pwFoliageEdgeSoftness=0.75f;
    a.pwPostAA=true;a.pwFinalSceneAA=true;a.pwFinalAAStrength=0.8f;
    std::string error;
    assert(pw::SaveVisualSettings(a,path,error));
    b.unrelated=99;
    assert(pw::LoadVisualSettings(b,path,error));
    assert(b.pwPostAA&&b.pwFinalSceneAA&&b.pwFinalAAStrength==0.8f);
    assert(b.pwShadowQuality==4&&b.pwTerrainNormalSmooth==0.75f&&b.pwTemperature==-0.4f&&b.pwPBR&&b.pwDistanceDOF==0.25f&&b.pwDOFStart==300.0f&&b.pwDOFRange==800.0f&&b.pwTerrainTextureScale==4.5f&&b.pwTerrainBumpScale==2.0f&&b.pwTerrainDetailScale==24.0f&&b.pwTerrainBumpAmount==0.75f&&b.pwTerrainDetailAmount==0.25f&&b.unrelated==99&&b.pwShoreFoam&&b.pwFoamIntensity==0.75f&&b.pwFoamWidth==8&&b.pwFoamSpeed==0.8f&&b.pwFoamBreakup==0.65f&&b.pwFoamWash==0.55f&&b.pwFoamTextured&&b.pwFoamUseOverride&&b.pwFoamTextureScale==12&&b.pwFoamFlow==0.65f&&b.pwWeatherEnabled&&b.pwWeatherAutomatic&&b.pwWeatherPreset==4&&b.pwWeatherSeed==123&&b.pwWeatherTransition==8&&b.pwCloudAltitude==300&&b.pwCloudOpacity==0.7f&&b.pwFogHeight==55&&b.pwFogDensity==0.7f&&b.pwFogDistance==190&&!b.pwRainStreaks&&b.pwRainSplashes&&b.pwSplashRadius==35&&b.pwRainDensity==0.75f&&b.pwSplashDensity==0.6f&&!b.pwWetSurfaces&&b.pwCloudShadowStrength==0.4f&&b.pwLightningStrength==0.3f&&b.pwThunderVolume==0.25f&&b.pwGroundTrees&&b.pwCleanFoliage&&b.pwFoliageCutoff==0.4f&&b.pwFoliageEdgeSoftness==0.75f);
    {std::ofstream out(path);out<<"PW_VISUAL_1\npwShadowQuality 999\npwTerrainNormalSmooth 0.3\n";}
    assert(pw::LoadVisualSettings(b,path,error)&&b.pwShadowQuality==4&&b.pwTerrainNormalSmooth==0.3f);
    {std::ofstream out(path);out<<"PW_VISUAL_1\npwShadowQuality 1\npwTerrainNormalSmooth invalid\n";}
    assert(!pw::LoadVisualSettings(b,path,error)&&b.pwShadowQuality==4);
    std::filesystem::remove_all(dir);
}

// PW persistent visual-only custom settings. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <string>
#include <type_traits>
#include <stdexcept>
#define PW_VISUAL_FIELDS(X) \
    X(bool,pwPostAA,0,1) \
    X(bool,pwFinalSceneAA,0,1) \
    X(float,pwFinalAAStrength,0,1) \
    X(float,pwContactAO,0,1) \
    X(float,pwSoftLighting,0,1) \
    X(bool,pwGroundTrees,0,1) \
    X(bool,pwCleanFoliage,0,1) \
    X(float,pwFoliageCutoff,0.2,0.75) \
    X(float,pwFoliageEdgeSoftness,0,1) \
    X(float,pwHaze,0,1) \
    X(float,pwHazeDistance,50,2000) \
    X(float,pwColorGrade,0,1) \
    X(float,pwGlow,0,1) \
    X(float,pwTerrainSoftness,0,1) \
    X(bool,pwWideAO,0,1) \
    X(bool,pwHDR,0,1) \
    X(float,pwExposure,-2,2) \
    X(float,pwSurfaceRelief,0,1) \
    X(bool,pwPBR,0,1) \
    X(float,pwPBRStrength,0,1) \
    X(float,pwPBRSpecular,0,1) \
    X(float,pwTerrainLight,0,1) \
    X(float,pwTerrainNormalSmooth,0,1) \
    X(float,pwTerrainTextureScale,0.25,16) \
    X(float,pwTerrainBumpScale,0.25,16) \
    X(float,pwTerrainDetailScale,1,64) \
    X(float,pwTerrainBumpAmount,0,1) \
    X(float,pwTerrainDetailAmount,0,1) \
    X(float,pwSaturation,-1,0.6) \
    X(float,pwTemperature,-1,1) \
    X(float,pwVignette,0,1) \
    X(float,pwDistanceDOF,0,1) \
    X(float,pwDOFStart,50,1500) \
    X(float,pwDOFRange,100,2000) \
    X(bool,pwCoastalAOProtection,0,1) \
    X(bool,pwShoreFoam,0,1) \
    X(float,pwFoamIntensity,0,1) \
    X(float,pwFoamWidth,3,16) \
    X(float,pwFoamSpeed,0,2) \
    X(float,pwFoamBreakup,0,1) \
    X(float,pwFoamWash,0,1) \
    X(bool,pwFoamTextured,0,1) \
    X(bool,pwFoamUseOverride,0,1) \
    X(float,pwFoamTextureScale,3,40) \
    X(float,pwFoamFlow,0,2) \
    X(bool,pwWeatherEnabled,0,1) \
    X(bool,pwWeatherAutomatic,0,1) \
    X(int,pwWeatherPreset,0,5) \
    X(int,pwWeatherSeed,0,65535) \
    X(float,pwWeatherTransition,1,120) \
    X(float,pwWeatherInterval,15,600) \
    X(float,pwCloudOpacity,0,1) \
    X(float,pwCloudAltitude,80,800) \
    X(float,pwCloudScale,200,2400) \
    X(float,pwCloudSpeed,0,4) \
    X(float,pwWeatherWindAngle,0,360) \
    X(float,pwFogHeight,5,150) \
    X(float,pwFogDensity,0,1) \
    X(float,pwFogDistance,40,600) \
    X(bool,pwRainStreaks,0,1) \
    X(bool,pwRainSplashes,0,1) \
    X(float,pwRainDensity,0,2) \
    X(float,pwSplashDensity,0,1) \
    X(float,pwSplashRadius,15,90) \
    X(bool,pwWetSurfaces,0,1) \
    X(bool,pwCloudShadows,0,1) \
    X(bool,pwLightning,0,1) \
    X(bool,pwThunder,0,1) \
    X(float,pwWetnessStrength,0,1) \
    X(float,pwCloudShadowStrength,0,1) \
    X(float,pwLightningStrength,0,1) \
    X(float,pwThunderVolume,0,1) \
    X(float,pwContrast,-1,1) \
    X(int,pwShadowQuality,0,4) \
    X(float,pwShadowStrength,0,1) \
    X(float,pwShadowRange,80,480) \
    X(float,pwShadowSoftness,0.5,3) \
    X(float,pwShadowBiasScale,0.5,4) \
    X(bool,pwTerrainCastsShadows,0,1)
namespace pw {
inline std::filesystem::path VisualSettingsPath()
{
    const auto* root=std::getenv("PW_TEXTURE_ROOT");
    return root&&*root?std::filesystem::path(root).parent_path()/"visual-custom.cfg":std::filesystem::path{};
}
template<class C> bool SaveVisualSettings(const C& config,const std::filesystem::path& path,std::string& error)
{
    std::filesystem::path temp;
    try {
        if(path.empty()) throw std::runtime_error("Persistent editor state is not configured");
        std::filesystem::create_directories(path.parent_path());
        temp=path;temp+=".tmp";
        std::ofstream out(temp,std::ios::trunc);out.imbue(std::locale::classic());
        out<<"PW_VISUAL_1\n"<<std::setprecision(std::numeric_limits<float>::max_digits10);
#define PW_WRITE(T,K,LO,HI) out<<#K<<' '<<config.K<<'\n';
        PW_VISUAL_FIELDS(PW_WRITE)
#undef PW_WRITE
        out.close();
        if(!out) throw std::runtime_error("Could not write visual settings");
        std::filesystem::rename(temp,path);
        error.clear();return true;
    } catch(const std::exception& e){std::error_code ec;if(!temp.empty())std::filesystem::remove(temp,ec);error=e.what();return false;}
}
template<class C> bool LoadVisualSettings(C& config,const std::filesystem::path& path,std::string& error)
{
    try {
        if(path.empty()||!std::filesystem::is_regular_file(path)) throw std::runtime_error("No saved Custom preset");
        if(std::filesystem::file_size(path)>32768) throw std::runtime_error("Visual settings file too large");
        std::ifstream in(path);in.imbue(std::locale::classic());
        std::string key;
        if(!(in>>key)||key!="PW_VISUAL_1") throw std::runtime_error("Unrecognized visual settings version");
        auto candidate=config;
        std::set<std::string> seen;
        while(in>>key)
        {
            double value;
            if(!(in>>value)||!std::isfinite(value)||!seen.insert(key).second) throw std::runtime_error("Invalid visual setting: "+key);
#define PW_READ(T,K,LO,HI) if(key==#K) { candidate.K=static_cast<T>(std::clamp(value,double(LO),double(HI))); continue; }
            PW_VISUAL_FIELDS(PW_READ)
#undef PW_READ
            // Ignore unknown keys for forward compatibility.
        }
        if(!in.eof()||seen.empty()) throw std::runtime_error("Incomplete visual settings");
        config=candidate;
        error.clear();return true;
    } catch(const std::exception& e){error=e.what();return false;}
}
}

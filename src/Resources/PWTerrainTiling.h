// PW per-landscape terrain mapping. GPL-3.0-or-later.
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string>
namespace pw {
// IDs are packed into bytes in the original terrain vertices.
constexpr unsigned kTerrainLayerSlots=256;
using TerrainTiling=std::array<float,kTerrainLayerSlots>;
constexpr float kTerrainInherit=0.0f;
constexpr float kTerrainOriginal=-1.0f;
constexpr float kTerrainIsland=-2.0f;
inline bool ValidTerrainTiling(float value) noexcept {
    return std::isfinite(value)&&(value==kTerrainInherit||value==kTerrainOriginal||
           value==kTerrainIsland||(value>=0.25f&&value<=16.0f));
}
inline float EffectiveTerrainRepeats(float value,float global) noexcept {
    return value>0.0f?value:value==kTerrainInherit?std::clamp(global,0.25f,16.0f):1.0f;
}
inline bool LoadTerrainTiling(const std::filesystem::path& path,TerrainTiling& values,std::string& error)
{
    try {
        TerrainTiling candidate{};
        if(path.empty()||!std::filesystem::exists(path)){values=candidate;error.clear();return true;}
        if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>16384)
            throw std::runtime_error("Invalid terrain tiling file");
        std::ifstream in(path);in.imbue(std::locale::classic());
        std::string header;
        if(!(in>>header)||header!="PW_TERRAIN_TILING_1") throw std::runtime_error("Unknown terrain tiling version");
        std::array<bool,kTerrainLayerSlots> seen{};
        unsigned index;
        while(in>>index)
        {
            float value;
            if(index>=candidate.size()||seen[index]||!(in>>value)||!ValidTerrainTiling(value))
                throw std::runtime_error("Invalid terrain tiling entry");
            candidate[index]=value;seen[index]=true;
        }
        if(!in.eof()) throw std::runtime_error("Malformed terrain tiling file");
        values=candidate;error.clear();return true;
    } catch(const std::exception& e){error=e.what();return false;}
}
inline bool SaveTerrainTiling(const std::filesystem::path& path,const TerrainTiling& values,std::string& error)
{
    std::filesystem::path temp;
    try {
        if(path.empty()) throw std::runtime_error("Texture override directory is not configured");
        for(float value:values) if(!ValidTerrainTiling(value)) throw std::runtime_error("Invalid terrain tiling");
        std::filesystem::create_directories(path.parent_path());
        temp=path;temp+=".tmp";
        std::ofstream out(temp,std::ios::trunc);out.imbue(std::locale::classic());
        out<<"PW_TERRAIN_TILING_1\n"<<std::setprecision(std::numeric_limits<float>::max_digits10);
        for(unsigned i=0;i<values.size();++i) if(values[i]!=kTerrainInherit) out<<i<<' '<<values[i]<<'\n';
        out.close();
        if(!out) throw std::runtime_error("Could not save terrain tiling");
        std::filesystem::rename(temp,path);error.clear();return true;
    } catch(const std::exception& e){std::error_code ec;if(!temp.empty())std::filesystem::remove(temp,ec);error=e.what();return false;}
}
}

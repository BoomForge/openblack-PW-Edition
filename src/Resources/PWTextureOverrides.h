// PW Remastered extension for OpenBlack. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <utility>
#include <system_error>
namespace openblack::graphics { struct Texture2d; }
namespace pw {
struct Image { unsigned width=0, height=0; std::vector<uint8_t> rgba; };
inline constexpr bool ValidPackedDimensions(unsigned w, unsigned h) noexcept {
    return w > 0 && h > 0 && w <= 2048 && h <= 2048;
}
inline constexpr bool DifferentAspect(unsigned w, unsigned h, unsigned originalW, unsigned originalH) noexcept {
    return uint64_t(w)*originalH != uint64_t(h)*originalW;
}
inline std::string HexId(uint32_t id) {
    std::ostringstream s; s << std::hex << std::setfill('0') << std::setw(4) << id; return s.str();
}
inline std::filesystem::path Root() {
    const char* p=std::getenv("PW_TEXTURE_ROOT");
    return p && *p ? std::filesystem::path(p) : std::filesystem::path{};
}
inline constexpr bool ValidTerrainDimensions(unsigned w,unsigned h) noexcept {
    return w==h && w>=64 && w<=2048;
}
inline constexpr unsigned TerrainArraySize(size_t count,unsigned largest) noexcept {
    constexpr size_t budget=192u*1024u*1024u;
    if(!count||count>budget/(256u*256u*4u)) return 0;
    if(largest>512&&count<=budget/(1024u*1024u*4u)) return 1024;
    if(largest>256&&count<=budget/(512u*512u*4u)) return 512;
    return 256;
}
std::filesystem::path PackedPath(uint32_t id);
std::filesystem::path OverridePath(const openblack::graphics::Texture2d& texture);
bool ApplyTexture(openblack::graphics::Texture2d& original,const std::filesystem::path& source,bool persist,std::string& error);
bool RestoreTexture(openblack::graphics::Texture2d& original,std::string& error);
bool ApplyPacked(openblack::graphics::Texture2d& original, const std::filesystem::path& source,
                 bool persist, std::string& error);
bool BuildPackedMaterial(openblack::graphics::Texture2d& target, const Image& base, uint32_t id, bool authored);
std::filesystem::path MaterialPath(uint32_t id, const char* suffix);
bool RestorePacked(openblack::graphics::Texture2d& original, std::string& error);
bool ReadPNG(const std::filesystem::path& path, Image& out, std::string& error, unsigned maxSize=2048);
inline uint8_t Expand5(uint16_t v) { return static_cast<uint8_t>((v<<3)|(v>>2)); }
// LND on-disk bitfields: B 4:0, G 9:5, R 14:10, unused high bit.
inline void DecodeBGR5A1(uint16_t v, uint8_t* out) {
    out[0]=Expand5((v>>10)&31); out[1]=Expand5((v>>5)&31); out[2]=Expand5(v&31); out[3]=255;
}
inline Image ResizeRGBA(const Image& source,unsigned size) {
    if(!size||!source.width||!source.height||source.rgba.size()!=size_t(source.width)*source.height*4) return {};
    if(source.width==size&&source.height==size) return source;
    Image out; out.width=out.height=size;out.rgba.resize(size_t(size)*size*4);
    for(unsigned y=0;y<size;++y) for(unsigned x=0;x<size;++x) {
        const auto di=(size_t(y)*size+x)*4;
        // Box-average downsampling to preserve detail rather than pick one texel.
        if(source.width>=size&&source.height>=size)
        {
            uint32_t sums[4]{},count=0;
            for(unsigned sy=y*source.height/size;sy<(y+1)*source.height/size;++sy)
                for(unsigned sx=x*source.width/size;sx<(x+1)*source.width/size;++sx)
                {
                    const auto si=(size_t(sy)*source.width+sx)*4;
                    for(unsigned c=0;c<4;++c) sums[c]+=source.rgba[si+c];
                    ++count;
                }
            for(unsigned c=0;c<4;++c) out.rgba[di+c]=static_cast<uint8_t>((sums[c]+count/2)/count);
        }
        else
        {
            // Bilinear upsampling with wrapped neighbours for seamless terrain.
            const float fx=(float(x)+0.5f)*source.width/size-0.5f;
            const float fy=(float(y)+0.5f)*source.height/size-0.5f;
            const int ix=static_cast<int>(std::floor(fx)),iy=static_cast<int>(std::floor(fy));
            auto wrap=[](int a,unsigned n){return unsigned((a+int(n))%int(n));};
            const float tx=fx-ix,ty=fy-iy;
            for(unsigned c=0;c<4;++c)
            {
                auto at=[&](int xx,int yy){return float(source.rgba[(size_t(wrap(yy,source.height))*source.width+wrap(xx,source.width))*4+c]);};
                out.rgba[di+c]=static_cast<uint8_t>(std::lerp(std::lerp(at(ix,iy),at(ix+1,iy),tx),std::lerp(at(ix,iy+1),at(ix+1,iy+1),tx),ty)+0.5f);
            }
        }
    }
    return out;
}
inline Image ExpandTerrain(const uint16_t* source,unsigned w,unsigned h,unsigned size) {
    Image out; out.width=out.height=size; out.rgba.resize(size_t(size)*size*4);
    for(unsigned y=0;y<size;++y) for(unsigned x=0;x<size;++x)
        DecodeBGR5A1(source[size_t(y*h/size)*w+x*w/size], &out.rgba[(size_t(y)*size+x)*4]);
    return out;
}
}

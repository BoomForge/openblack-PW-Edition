// PW Remastered extension for OpenBlack. GPL-3.0-or-later.
#pragma once
#include <png.h>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <utility>
#include <system_error>
namespace pw {
struct Image { unsigned width=0, height=0; std::vector<uint8_t> rgba; };
inline std::string HexId(uint32_t id) {
    std::ostringstream s; s << std::hex << std::setfill('0') << std::setw(4) << id; return s.str();
}
inline std::filesystem::path Root() {
    const char* p=std::getenv("PW_TEXTURE_ROOT");
    return p && *p ? std::filesystem::path(p) : std::filesystem::path{};
}
inline bool ReadPNG(const std::filesystem::path& path, Image& out, std::string& error, unsigned maxSize=2048) {
    out={}; error.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path,ec)) { if(ec) error=ec.message(); return false; }
    auto bytes=std::filesystem::file_size(path,ec);
    if(ec || bytes>64u*1024u*1024u) { error="Unreadable or oversized PNG"; return false; }
    png_image im{}; im.version=PNG_IMAGE_VERSION;
    if(!png_image_begin_read_from_file(&im,path.string().c_str())) { error=im.message; png_image_free(&im); return false; }
    if(!im.width || !im.height || im.width>maxSize || im.height>maxSize) { error="Dimensions exceed limit"; png_image_free(&im); return false; }
    im.format=PNG_FORMAT_RGBA;
    Image candidate; candidate.width=im.width; candidate.height=im.height;
    candidate.rgba.resize(PNG_IMAGE_SIZE(im));
    if(!png_image_finish_read(&im,nullptr,candidate.rgba.data(),0,nullptr)) { error=im.message; png_image_free(&im); return false; }
    png_image_free(&im); out=std::move(candidate); return true;
}
inline uint8_t Expand5(uint16_t v) { return static_cast<uint8_t>((v<<3)|(v>>2)); }
// LND on-disk bitfields: B 4:0, G 9:5, R 14:10, unused high bit.
inline void DecodeBGR5A1(uint16_t v, uint8_t* out) {
    out[0]=Expand5((v>>10)&31); out[1]=Expand5((v>>5)&31); out[2]=Expand5(v&31); out[3]=255;
}
inline Image ResizeRGBA(const Image& source,unsigned size) {
    Image out; out.width=out.height=size; out.rgba.resize(size_t(size)*size*4);
    for(unsigned y=0;y<size;++y) for(unsigned x=0;x<size;++x) {
        const auto si=(size_t(y)*source.height/size*source.width+size_t(x)*source.width/size)*4;
        const auto di=(size_t(y)*size+x)*4;
        for(unsigned c=0;c<4;++c) out.rgba[di+c]=source.rgba[si+c];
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

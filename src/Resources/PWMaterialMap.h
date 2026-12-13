// PW automatic material parameters, linear data. GPL-3.0-or-later.
#pragma once
#include "PWTextureOverrides.h"
#include <algorithm>
#include <cmath>
namespace pw {
inline Image BuildMaterialMap(const Image& base,unsigned limit,const Image* normal=nullptr,
                              const Image* rough=nullptr,const Image* metal=nullptr)
{
    if(!base.width||!base.height||!limit||base.rgba.size()!=size_t(base.width)*base.height*4) return {};
    const float scale=std::min(1.0f,float(limit)/float(std::max(base.width,base.height)));
    Image out;out.width=std::max(1u,unsigned(base.width*scale));out.height=std::max(1u,unsigned(base.height*scale));
    out.rgba.resize(size_t(out.width)*out.height*4);
    auto at=[](const Image& im,unsigned x,unsigned y,unsigned w,unsigned h){
        return im.rgba.data()+(size_t(y)*im.height/h*im.width+size_t(x)*im.width/w)*4;
    };
    auto lum=[](const uint8_t* p){return (0.2126f*p[0]+0.7152f*p[1]+0.0722f*p[2])/255.0f;};
    auto encode=[](float a){return static_cast<uint8_t>(std::clamp(a,0.0f,1.0f)*255.0f+0.5f);};
    for(unsigned y=0;y<out.height;++y) for(unsigned x=0;x<out.width;++x)
    {
        const auto* c=at(base,x,y,out.width,out.height);
        const auto center=lum(c);
        auto height=[&](unsigned sx,unsigned sy){
            const auto* p=at(base,sx,sy,out.width,out.height);
            return p[3]<128?center:lum(p);
        };
        const float dx=height(std::min(x+1,out.width-1),y)-height(x?x-1:0,y);
        const float dy=height(x,std::min(y+1,out.height-1))-height(x,y?y-1:0);
        float nx=-dx*1.5f,ny=-dy*1.5f;
        if(c[3]<128) nx=ny=0;
        const float inv=1.0f/std::sqrt(1.0f+nx*nx+ny*ny);
        auto* dst=out.rgba.data()+(size_t(y)*out.width+x)*4;
        dst[0]=normal?at(*normal,x,y,out.width,out.height)[0]:encode(nx*inv*0.5f+0.5f);
        // OpenGL normal Y points up; image rows increase down.
        dst[1]=normal?uint8_t(255-at(*normal,x,y,out.width,out.height)[1]):encode(ny*inv*0.5f+0.5f);
        dst[2]=rough?at(*rough,x,y,out.width,out.height)[0]:encode(0.80f+0.12f*std::clamp(std::abs(dx)+std::abs(dy),0.0f,1.0f));
        dst[3]=metal?at(*metal,x,y,out.width,out.height)[0]:0;
    }
    return out;
}
}

// PW render-only shoreline distance field. GPL-3.0-or-later.
#pragma once
#include "Resources/PWVegetation.h"
#include <limits>

namespace pw {
inline constexpr float kShorePixel=2.5f;
inline constexpr float kShoreMaxDistance=40.0f;
inline constexpr float kShorePadding=45.0f;
struct ShoreField {
    unsigned width=0,height=0;
    GrassPoint origin{};
    std::vector<uint8_t> pixels;
};
inline ShoreField BuildShoreField(GrassPoint low,GrassPoint high,const std::vector<GrassSegment>& edges) {
    ShoreField field;
    for(unsigned k=0;k<2;++k) {
        if(!std::isfinite(low[k])||!std::isfinite(high[k])||high[k]<=low[k]||high[k]-low[k]>5200)return {};
        field.origin[k]=low[k]-kShorePadding;
    }
    field.width=unsigned(std::ceil((high[0]-low[0]+2*kShorePadding)/kShorePixel));
    field.height=unsigned(std::ceil((high[1]-low[1]+2*kShorePadding)/kShorePixel));
    if(field.width>4096||field.height>4096)return {};
    field.pixels.assign(size_t(field.width)*field.height,255);
    for(const auto& edge:edges) {
        // Ignore the degenerate contour of a single corner.
        if(edge.a==edge.b)continue;
        if(!std::isfinite(edge.a[0])||!std::isfinite(edge.a[1])||!std::isfinite(edge.b[0])||!std::isfinite(edge.b[1]))continue;
        const auto lower=[&](unsigned k){return int(std::floor((std::min(edge.a[k],edge.b[k])-kShoreMaxDistance-field.origin[k])/kShorePixel));};
        const auto upper=[&](unsigned k){return int(std::ceil((std::max(edge.a[k],edge.b[k])+kShoreMaxDistance-field.origin[k])/kShorePixel));};
        const int x0=std::max(0,lower(0)),x1=std::min(int(field.width)-1,upper(0));
        const int y0=std::max(0,lower(1)),y1=std::min(int(field.height)-1,upper(1));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            const GrassPoint p{field.origin[0]+(x+0.5f)*kShorePixel,field.origin[1]+(y+0.5f)*kShorePixel};
            const float d2=GrassSegmentDistance2(p,edge);
            if(d2>=kShoreMaxDistance*kShoreMaxDistance)continue;
            const auto value=uint8_t(std::lround(std::sqrt(d2)*255/kShoreMaxDistance));
            auto& pixel=field.pixels[size_t(y)*field.width+x];
            pixel=std::min(pixel,value);
        }
    }
    return field;
}
}

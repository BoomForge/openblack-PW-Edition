// PW alpha-aware RGBA8 mip generation. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>
namespace pw {
struct MipLevel { unsigned w,h; std::size_t offset; };
struct MipChain { std::vector<uint8_t> pixels; std::vector<MipLevel> levels; };
inline MipChain BuildRGBA8MipChain(std::span<const uint8_t> base,unsigned w,unsigned h,bool alphaWeighted=true)
{
    MipChain m;
    if(!w||!h||base.size()!=std::size_t(w)*h*4) return m;
    m.pixels.assign(base.begin(),base.end());
    m.levels.push_back({w,h,0});
    while(w>1||h>1)
    {
        const auto prev=m.levels.back();
        const unsigned nw=std::max(1u,w/2),nh=std::max(1u,h/2);
        const auto offset=m.pixels.size();
        m.pixels.resize(offset+std::size_t(nw)*nh*4);
        for(unsigned y=0;y<nh;++y) for(unsigned x=0;x<nw;++x)
        {
            uint32_t sumAlpha=0, count=0, rgb[3]{}, unweighted[3]{};
            for(unsigned sy=y*h/nh;sy<(y+1)*h/nh;++sy)
                for(unsigned sx=x*w/nw;sx<(x+1)*w/nw;++sx)
                {
                    const auto p=prev.offset+(std::size_t(sy)*w+sx)*4;
                    const unsigned alpha=m.pixels[p+3];
                    sumAlpha+=alpha;++count;
                    for(unsigned k=0;k<3;++k){rgb[k]+=m.pixels[p+k]*alpha;unweighted[k]+=m.pixels[p+k];}
                }
            const auto p=offset+(std::size_t(y)*nw+x)*4;
            for(unsigned k=0;k<3;++k) m.pixels[p+k]=static_cast<uint8_t>(alphaWeighted&&sumAlpha?(rgb[k]+sumAlpha/2)/sumAlpha:(unweighted[k]+count/2)/count);
            m.pixels[p+3]=static_cast<uint8_t>((sumAlpha+count/2)/count);
        }
        m.levels.push_back({nw,nh,offset});
        w=nw;h=nh;
    }
    return m;
}
}

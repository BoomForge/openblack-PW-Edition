// PW alpha-aware RGBA8 mip generation. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>
namespace pw {
// Flood RGB from the nearest sufficiently covered texel into fully transparent
// padding. Alpha and all visible source texels are left intact; no disk edits.
// Multi-source BFS is linear, runs only on texture import/load.
inline void PadTransparentRGB(std::span<uint8_t> rgba,unsigned w,unsigned h) {
    const size_t count=size_t(w)*h;
    if(!w||!h||w>2048||h>2048||rgba.size()!=count*4)return;
    bool transparent=false,covered=false;
    for(size_t i=0;i<count;++i){transparent|=rgba[4*i+3]==0;covered|=rgba[4*i+3]>=128;}
    if(!transparent||!covered)return;
    std::vector<uint32_t> donor(count,UINT32_MAX),queue;queue.reserve(count);
    for(uint32_t i=0;i<count;++i)if(rgba[4*i+3]>=128){donor[i]=i;queue.push_back(i);}
    for(size_t cursor=0;cursor<queue.size();++cursor){
        const uint32_t i=queue[cursor],x=i%w,y=i/w;
        const auto visit=[&](uint32_t j){
            if(donor[j]!=UINT32_MAX)return;
            donor[j]=donor[i];
            queue.push_back(j);
            if(rgba[4*j+3]==0)for(unsigned c=0;c<3;++c)rgba[4*j+c]=rgba[4*donor[j]+c];
        };
        if(x)visit(i-1);if(x+1<w)visit(i+1);if(y)visit(i-w);if(y+1<h)visit(i+w);
    }
}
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
// Per-layer contiguous chains. Levels store offsets within one layer;
// no filtering across array layers. Bound full mip storage explicitly.
inline MipChain BuildRGBA8ArrayMipChain(std::span<const uint8_t> base,unsigned w,unsigned h,unsigned layers)
{
    MipChain result;
    if(!w||!h||!layers) return result;
    const size_t baseBytes=size_t(w)*h*4;
    constexpr size_t budget=256u*1024u*1024u;
    if(baseBytes>budget/layers||base.size()!=baseBytes*layers) return result;
    size_t chainBytes=0;
    for(unsigned x=w,y=h;;x=std::max(1u,x/2),y=std::max(1u,y/2))
    {
        result.levels.push_back({x,y,chainBytes});
        chainBytes+=size_t(x)*y*4;
        if(x==1&&y==1) break;
    }
    if(chainBytes>budget/layers) return {};
    result.pixels.reserve(chainBytes*layers);
    for(unsigned layer=0;layer<layers;++layer)
    {
        auto chain=BuildRGBA8MipChain(base.subspan(size_t(layer)*baseBytes,baseBytes),w,h,false);
        if(chain.pixels.size()!=chainBytes) return {};
        result.pixels.insert(result.pixels.end(),chain.pixels.begin(),chain.pixels.end());
    }
    return result;
}
}

#include "Resources/PWMipChain.h"
#include <array>
#include <cassert>
int main()
{
    std::array<uint8_t,16> fringe{20,120,30,255, 255,255,255,80, 255,255,255,0, 255,255,255,0};
    pw::PadTransparentRGB(fringe,4,1);
    assert(fringe[4]==255&&fringe[7]==80&&fringe[8]==20&&fringe[9]==120&&fringe[11]==0&&fringe[12]==20&&fringe[15]==0);
    const std::array<uint8_t,16> base{255,0,0,255,0,0,0,0,0,0,0,0,0,0,0,0};
    auto chain=pw::BuildRGBA8MipChain(base,2,2);
    assert(chain.levels.size()==2&&chain.pixels.size()==20);
    assert(chain.pixels[16]==255&&chain.pixels[17]==0&&chain.pixels[18]==0&&chain.pixels[19]==64);
    const std::array<uint8_t,12> odd{0,0,0,255,30,60,90,255,60,120,180,255};
    auto npot=pw::BuildRGBA8MipChain(odd,3,1);
    assert(npot.levels.size()==2&&npot.pixels[12]==30&&npot.pixels[13]==60&&npot.pixels[14]==90&&npot.pixels[15]==255);
    assert(pw::BuildRGBA8MipChain(odd,4,4).levels.empty());
    std::array<uint8_t,32> two{};
    for(size_t i=0;i<16;i+=4){two[i]=255;two[i+3]=255;two[i+17]=255;two[i+19]=255;}
    auto array=pw::BuildRGBA8ArrayMipChain(two,2,2,2);
    assert(array.levels.size()==2&&array.pixels.size()==40);
    assert(array.pixels[16]==255&&array.pixels[17]==0);
    assert(array.pixels[36]==0&&array.pixels[37]==255);
    assert(pw::BuildRGBA8ArrayMipChain(two,2,2,3).levels.empty());
}

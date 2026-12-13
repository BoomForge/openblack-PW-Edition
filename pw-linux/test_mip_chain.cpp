#include "Resources/PWMipChain.h"
#include <array>
#include <cassert>
int main()
{
    const std::array<uint8_t,16> base{255,0,0,255,0,0,0,0,0,0,0,0,0,0,0,0};
    auto chain=pw::BuildRGBA8MipChain(base,2,2);
    assert(chain.levels.size()==2&&chain.pixels.size()==20);
    assert(chain.pixels[16]==255&&chain.pixels[17]==0&&chain.pixels[18]==0&&chain.pixels[19]==64);
    const std::array<uint8_t,12> odd{0,0,0,255,30,60,90,255,60,120,180,255};
    auto npot=pw::BuildRGBA8MipChain(odd,3,1);
    assert(npot.levels.size()==2&&npot.pixels[12]==30&&npot.pixels[13]==60&&npot.pixels[14]==90&&npot.pixels[15]==255);
    assert(pw::BuildRGBA8MipChain(odd,4,4).levels.empty());
}

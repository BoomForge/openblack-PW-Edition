#include "Resources/PWMaterialMap.h"
#include "Resources/PWMipChain.h"
#include <cassert>
int main()
{
    pw::Image base{2,2,{80,80,80,255,80,80,80,255,80,80,80,255,80,80,80,255}};
    auto map=pw::BuildMaterialMap(base,128);
    assert(map.width==2&&map.height==2&&map.rgba[0]==128&&map.rgba[1]==128&&map.rgba[2]==204&&map.rgba[3]==0);
    pw::Image normal{1,1,{255,64,128,255}},rough{1,1,{51,51,51,255}},metal{1,1,{200,200,200,255}};
    map=pw::BuildMaterialMap(base,128,&normal,&rough,&metal);
    assert(map.rgba[0]==255&&map.rgba[1]==191&&map.rgba[2]==51&&map.rgba[3]==200);
    const std::vector<uint8_t> data{0,0,0,0,255,255,255,255};
    auto mip=pw::BuildRGBA8MipChain(data,2,1,false);
    assert(mip.pixels[8]==128&&mip.pixels[11]==128);
    assert(pw::BuildMaterialMap(base,1).width==1);
}

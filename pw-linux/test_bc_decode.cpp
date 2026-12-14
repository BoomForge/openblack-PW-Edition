#include "Resources/PWBCDecode.h"
#include <cassert>
#include <array>
int main()
{
    std::array<uint8_t, 8> bc1{0x00,0xf8,0xe0,0x07,0,0,0,0};
    auto red = pw::DecodeBC(bc1, 4, 4, 1);
    assert(red.size()==64 && red[0]==255 && red[1]==0 && red[2]==0 && red[3]==255);
    std::array<uint8_t,8> transparent{0,0,255,255,255,255,255,255};
    assert(pw::DecodeBC(transparent,1,1,1)[3]==0);
    std::array<uint8_t,16> bc2{};
    bc2[0]=0x0f; bc2[8]=0; bc2[9]=0xf8;
    auto explicitAlpha=pw::DecodeBC(bc2,2,1,2);
    assert(explicitAlpha[3]==255 && explicitAlpha[7]==0);
    std::array<uint8_t,16> bc3{};
    bc3[0]=255; bc3[1]=0; bc3[2]=1; bc3[8]=0; bc3[9]=0xf8;
    auto interpolated=pw::DecodeBC(bc3,2,1,3);
    assert(interpolated[3]==0 && interpolated[7]==255);
    bool rejected=false;
    try { (void)pw::DecodeBC(bc1,8,8,1); } catch (const std::runtime_error&) { rejected=true; }
    assert(rejected);
}

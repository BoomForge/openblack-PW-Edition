#include "Resources/PWShoreFoam.h"
#include <cassert>
int main(){
    using namespace pw;
    GrassSegment edge;
    assert(GrassContour({{{0,0},{10,0},{0,10}}},{0,1,1},0.5f,edge));
    assert(!GrassContour({{{0,0},{10,0},{0,10}}},{1,1,1},0.5f,edge));
    auto field=BuildShoreField({0,0},{100,100},{{{10,0},{10,100}}});
    assert(field.width==76&&field.height==76);
    auto at=[&](float x,float y){
        const auto ix=unsigned((x-field.origin[0])/kShorePixel);
        const auto iy=unsigned((y-field.origin[1])/kShorePixel);
        return field.pixels[iy*field.width+ix];
    };
    assert(at(10,50)<16);
    assert(at(20,50)>at(10,50));
    assert(at(70,50)==255);
    assert(at(-20,50)<255);
    auto empty=BuildShoreField({0,0},{100,100},{});
    assert(std::all_of(empty.pixels.begin(),empty.pixels.end(),[](uint8_t v){return v==255;}));
    assert(BuildShoreField({0,0},{0,100},{}).pixels.empty());
    assert(BuildShoreField({0,0},{9000,100},{}).pixels.empty());
}

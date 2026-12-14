#include "Resources/PWTextureOverrides.h"
#include <cassert>
static_assert(pw::ValidPackedDimensions(1024,1024));
static_assert(pw::ValidPackedDimensions(1024,512));
static_assert(pw::ValidPackedDimensions(1536,1024));
static_assert(pw::ValidPackedDimensions(2048,2048));
static_assert(!pw::ValidPackedDimensions(0,1024));
static_assert(!pw::ValidPackedDimensions(4096,1024));
static_assert(pw::DifferentAspect(1024,1024,256,128));
static_assert(!pw::DifferentAspect(1024,512,256,128));
static_assert(pw::ValidTerrainDimensions(1248,1248));
static_assert(!pw::ValidTerrainDimensions(1024,512));
static_assert(pw::TerrainArraySize(16,1248)==1024);
static_assert(pw::TerrainArraySize(128,2048)==512);
static_assert(pw::TerrainArraySize(1024,256)==0);
int main() { pw::Image source{2,2,{0,0,0,255,100,100,100,255,100,100,100,255,200,200,200,255}}; auto small=pw::ResizeRGBA(source,1); assert(small.rgba[0]==100&&small.rgba[3]==255); auto large=pw::ResizeRGBA(source,4); assert(large.rgba[0]>0&&large.rgba[0]<100); assert(pw::ResizeRGBA(source,2).rgba==source.rgba); }

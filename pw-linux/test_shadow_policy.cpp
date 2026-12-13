#include "Resources/PWShadowPolicy.h"
static_assert(pw::ShadowMapSize(0)==0);
static_assert(pw::ShadowMapSize(1)==512);
static_assert(pw::ShadowMapSize(2)==1024);
static_assert(pw::ShadowMapSize(3)==2048);
static_assert(pw::ShadowMapSize(4)==4096);
static_assert(pw::ShadowMapSize(5)==0);
static_assert(pw::ShadowBias(220,512,1200)>0);
static_assert(pw::ShadowBias(220,512,1200)>pw::ShadowBias(220,2048,1200));
static_assert(pw::ShadowDayStrength(0)==0);
static_assert(pw::ShadowDayStrength(2)==1);
static_assert(pw::ShadowGradientLimit(220,1200)>0);
static_assert(pw::ShadowGradientLimit(220,0)==0);
static_assert(pw::ShadowFallbackBias(220,512,1200,2)>pw::ShadowFallbackBias(220,1024,1200,2));
static_assert(pw::ShadowFallbackBias(220,512,1200,3)>pw::ShadowFallbackBias(220,512,1200,1));
static_assert(pw::ShadowFallbackBias(220,0,1200,2)==0);
static_assert(!pw::TerrainShadowCaster(true,false));
static_assert(!pw::TerrainShadowCaster(false,true));
static_assert(pw::TerrainShadowCaster(true,true));
static_assert(pw::ShadowTransition(220,512,1200)>0);
static_assert(pw::ShadowTransition(220,0,1200)==0);
static_assert(pw::ShadowTransition(220,512,1200)>=pw::ShadowTransition(220,2048,1200));
int main(){}

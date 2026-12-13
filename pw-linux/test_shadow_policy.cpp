#include "Resources/PWShadowPolicy.h"
static_assert(pw::ShadowMapSize(0)==0);
static_assert(pw::ShadowMapSize(1)==512);
static_assert(pw::ShadowMapSize(2)==1024);
static_assert(pw::ShadowMapSize(3)==2048);
static_assert(pw::ShadowMapSize(4)==0);
static_assert(pw::ShadowBias(220,512,1200)>0);
static_assert(pw::ShadowBias(220,512,1200)>pw::ShadowBias(220,2048,1200));
static_assert(pw::ShadowDayStrength(0)==0);
static_assert(pw::ShadowDayStrength(2)==1);
int main(){}

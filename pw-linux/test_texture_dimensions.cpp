#include "Resources/PWTextureOverrides.h"
static_assert(pw::ValidPackedDimensions(1024,1024));
static_assert(pw::ValidPackedDimensions(1024,512));
static_assert(pw::ValidPackedDimensions(1536,1024));
static_assert(pw::ValidPackedDimensions(2048,2048));
static_assert(!pw::ValidPackedDimensions(0,1024));
static_assert(!pw::ValidPackedDimensions(4096,1024));
static_assert(pw::DifferentAspect(1024,1024,256,128));
static_assert(!pw::DifferentAspect(1024,512,256,128));
int main() {}

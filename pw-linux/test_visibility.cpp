#include "Resources/PWVisibility.h"
static_assert(!pw::DrawWorldPart(false,0,4,false));
static_assert(!pw::DrawWorldPart(false,0,4,true));
static_assert(pw::DrawWorldPart(false,0,4,true,true));
static_assert(!pw::DrawWorldPart(false,0,1,true,false));
static_assert(pw::DrawWorldPart(false,0,1,false,false));
static_assert(!pw::DrawWorldPart(true,0,1,true,true));
int main() {}

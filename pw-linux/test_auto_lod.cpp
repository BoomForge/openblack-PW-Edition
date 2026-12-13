#include "Resources/PWAutoLOD.h"
static_assert(!pw::ShouldSimplify(124));
static_assert(pw::ShouldSimplify(256));
static_assert(!pw::AcceptLOD(600,590));
static_assert(pw::AcceptLOD(600,300));
static_assert(!pw::AcceptLOD(600,0));
static_assert(!pw::UseReducedLOD(100,1));
static_assert(pw::UseReducedLOD(2000,1));
int main(){}

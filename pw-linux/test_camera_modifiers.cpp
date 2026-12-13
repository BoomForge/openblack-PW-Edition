#include "Camera/PWCameraMotion.h"

using openblack::camera::ComputePWCameraMotion;

// Compile-time regression of the exact modifier logic used by the engine.
static_assert(ComputePWCameraMotion(true, false, false, false, false, false, 1).forward == -1);
static_assert(ComputePWCameraMotion(true, false, false, false, false, true, 1).forward == -2);
static_assert(ComputePWCameraMotion(true, false, false, false, false, true, 1).pitch == 0);
static_assert(ComputePWCameraMotion(false, true, false, false, false, true, 1).forward == 2);
static_assert(ComputePWCameraMotion(false, true, false, false, false, true, 1).pitch == 0);
static_assert(ComputePWCameraMotion(false, false, true, false, false, true, 1).right == -2);
static_assert(ComputePWCameraMotion(false, false, false, true, false, true, 1).right == 2);
static_assert(ComputePWCameraMotion(true, false, false, false, true, false, 1).pitch == 1);
static_assert(ComputePWCameraMotion(true, false, false, false, true, true, 1).pitch == 1);
static_assert(ComputePWCameraMotion(true, false, false, false, true, true, 1).forward == 0);
static_assert(ComputePWCameraMotion(false, true, false, false, true, false, 1).pitch == -1);
static_assert(ComputePWCameraMotion(true, true, true, true, false, true, 1).forward == 0);
static_assert(ComputePWCameraMotion(true, true, true, true, false, true, 1).right == 0);
int main() {}

// PW directional shadow budget and depth bias. GPL-3.0-or-later.
#pragma once
#include <algorithm>
namespace pw {
constexpr unsigned ShadowMapSize(int quality) noexcept {
    return quality==1?512u:quality==2?1024u:quality==3?2048u:quality==4?4096u:0u;
}
constexpr float ShadowBias(float radius,unsigned size,float depthRange) noexcept {
    return size&&depthRange>0 ? std::max(0.45f,1.2f*radius/float(size))/depthRange : 0.0f;
}
// Gradients are in normalized light depth per unit shadow UV, not per texel.
// Limit to a surface slope of six world units per lateral world unit.
constexpr float ShadowGradientLimit(float radius,float depthRange) noexcept {
    return depthRange>0 ? 12.0f*radius/depthRange : 0.0f;
}
constexpr float ShadowFallbackBias(float radius,unsigned size,float depthRange,float softness) noexcept {
    return size&&depthRange>0 ? (2.0f*radius/float(size))*std::clamp(softness,0.5f,3.0f)*2.0f/depthRange : 0.0f;
}
// Enable terrain as a caster only on explicit request. It remains a receiver
// regardless of this policy; disabling terrain never disables tree shadows.
constexpr bool TerrainShadowCaster(bool drawIsland,bool enabled) noexcept {
    return drawIsland && enabled;
}
constexpr float ShadowTransition(float radius,unsigned size,float depthRange) noexcept {
    return size&&depthRange>0 ? std::max(0.15f,0.7f*radius/float(size))/depthRange : 0.0f;
}
constexpr float ShadowDayStrength(float sky) noexcept {
    return std::clamp((sky-0.25f)/1.75f,0.0f,1.0f);
}
}

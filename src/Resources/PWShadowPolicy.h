// PW directional shadow budget and depth bias. GPL-3.0-or-later.
#pragma once
#include <algorithm>
namespace pw {
constexpr unsigned ShadowMapSize(int quality) noexcept {
    return quality==1?512u:quality==2?1024u:quality==3?2048u:0u;
}
constexpr float ShadowBias(float radius,unsigned size,float depthRange) noexcept {
    return size&&depthRange>0 ? std::max(0.45f,1.2f*radius/float(size))/depthRange : 0.0f;
}
constexpr float ShadowDayStrength(float sky) noexcept {
    return std::clamp((sky-0.25f)/1.75f,0.0f,1.0f);
}
}

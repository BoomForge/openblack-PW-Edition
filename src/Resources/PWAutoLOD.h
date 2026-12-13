// PW automatic static model LOD policy. GPL-3.0-or-later.
#pragma once
#include <cstddef>
namespace pw {
constexpr bool ShouldSimplify(std::size_t triangles) noexcept { return triangles >= 128; }
constexpr bool AcceptLOD(std::size_t full,std::size_t reduced) noexcept {
    return reduced >= 3 && reduced % 3 == 0 && reduced < full && reduced <= full - full/5;
}
constexpr bool UseReducedLOD(float distanceSquared,float radiusSquared) noexcept {
    return radiusSquared > 0 && distanceSquared > radiusSquared * 1600.0f;
}
}

// PW imported static mesh visibility policy. GPL-3.0-or-later.
#pragma once
#include <optional>
namespace pw {
constexpr bool DrawWorldPart(bool physics, unsigned status, unsigned lodMask, bool imported, std::optional<bool> overrideVisible = {}) noexcept
{
    if (physics) return false;
    if (imported && overrideVisible.has_value()) return *overrideVisible;
    return status == 0 && (lodMask & 1u) != 0;
}
}

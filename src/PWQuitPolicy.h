#pragma once

namespace openblack::pw
{
constexpr bool RequestQuitOnEscape(bool repeated) noexcept
{
	return !repeated;
}

constexpr bool QuitConfirmed(bool dialogShown, int button) noexcept
{
	return dialogShown && button == 1;
}
} // namespace openblack::pw

#pragma once

namespace pw
{
constexpr bool InitialRunState(bool hasWindow) noexcept
{
	return hasWindow;
}

constexpr bool ContinueRunning(bool running, bool eventAccepted) noexcept
{
	return running && eventAccepted;
}

constexpr bool RequestQuitOnEscape(bool repeated) noexcept
{
	return !repeated;
}

constexpr bool QuitConfirmed(bool dialogShown, int button) noexcept
{
	return dialogShown && button == 1;
}
} // namespace pw

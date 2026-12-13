#pragma once

#include <SDL3/SDL.h>

#include "PWQuitPolicy.h"

namespace openblack::pw
{
// Native modal; fail closed when no window or the dialog cannot be shown.
inline bool ConfirmEditorQuit(SDL_Window* parent) noexcept
{
	if (parent == nullptr)
	{
		return false;
	}
	const SDL_MessageBoxButtonData buttons[] = {
	    {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
	    {0, 1, "Quit"},
	};
	const SDL_MessageBoxData dialog = {
	    SDL_MESSAGEBOX_WARNING, parent, "Quit PW Editor?",
	    "Are you sure you want to quit the editor?", 2, buttons, nullptr,
	};
	int selected = -1;
	const bool shown = SDL_ShowMessageBox(&dialog, &selected);
	return QuitConfirmed(shown, selected);
}
} // namespace openblack::pw

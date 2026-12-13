/*******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <entt/fwd.hpp>
#include <string>

#include "Window.h"

namespace openblack::debug::gui
{
class TextureViewer final: public Window
{
public:
	TextureViewer() noexcept;

protected:
	void Draw() noexcept override;
	void Update() noexcept override;
	void ProcessEventOpen(const SDL_Event& event) noexcept override;
	void ProcessEventAlways(const SDL_Event& event) noexcept override;

private:
	entt::id_type _selectedTexture {};
	std::string _sourcePath;
	std::string _status;
	bool _showOriginal {false};
	enum class Pending { None, Import, Reload, Restore };
	Pending _pending {Pending::None};
	entt::id_type _pendingTexture {};
	std::string _pendingPath;
	ImGuiTextFilter _filter;
};
} // namespace openblack::debug::gui

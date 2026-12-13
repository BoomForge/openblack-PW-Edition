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
#include "PWTexturePanel.h"
#include <vector>
#include <cstddef>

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
    int _terrainLayer=-1;
	PWTexturePanel _panel;
	struct Entry { entt::id_type id; std::string label; std::string category; };
	std::vector<Entry> _catalog;
	size_t _catalogSize = 0;
	bool _catalogBuilt = false;
	void BuildCatalog();
	ImGuiTextFilter _filter;
};
} // namespace openblack::debug::gui

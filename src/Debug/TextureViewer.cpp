/*******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include "TextureViewer.h"

#include <algorithm>
#include <imgui_stdlib.h>
#include "Resources/PWTextureOverrides.h"

#include "Graphics/GraphicsHandleSdl3Gpu.h"
#include "Graphics/Texture2d.h"
#include "Locator.h"
#include "Resources/ResourcesInterface.h"

using namespace openblack;
using namespace openblack::debug::gui;

TextureViewer::TextureViewer() noexcept
    : Window("Asset Textures", ImVec2(950.0f, 780.0f))
{
}

void TextureViewer::Draw() noexcept
{
	float fontSize = ImGui::GetFontSize();
	const auto& textures = Locator::resources::value().GetTextures();

	_filter.Draw("Search textures");

	ImGui::BeginChild("textures", ImVec2(fontSize * 15.0f, 0));
	auto textureSize = ImGui::GetItemRectSize();
	ImGui::BeginChild("texturesSelect", ImVec2(textureSize.x - 5, textureSize.y - ImGui::GetTextLineHeight() - 5), true);
	uint32_t displayedTexture = 0;

	textures.Each([this, &displayedTexture](entt::id_type id, const graphics::Texture2d& texture) {
		const auto label = texture.pwPackId ? texture.name + " [" + pw::HexId(*texture.pwPackId) + "]" : texture.name;
		if (_filter.PassFilter(label.c_str()))
		{
			displayedTexture++;

			ImGui::PushID(static_cast<int>(id));
			if (ImGui::Selectable(label.c_str(), id == _selectedTexture))
			{
				_selectedTexture = id;
				_status.clear();
				_sourcePath.clear();
			}
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", label.c_str());
			}
			ImGui::PopID();
		}
	});
	ImGui::EndChild();
	ImGui::Text("%u textures", displayedTexture);
	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("viewer", ImVec2(0, 0));

	if (textures.Contains(_selectedTexture))
	{
		auto texture = textures.Handle(_selectedTexture);

		ImGui::TextUnformatted(texture->name.c_str());
		if (texture->pwPackId)
		{
			ImGui::Text("Packed texture ID: 0x%s", pw::HexId(*texture->pwPackId).c_str());
			ImGui::Text("Original: %u x %u", texture->resolution.x, texture->resolution.y);
			ImGui::TextUnformatted(texture->pwReplacement ? "Live replacement active" : "Original active");
			ImGui::TextWrapped("Override: %s", pw::PackedPath(*texture->pwPackId).string().c_str());
			ImGui::InputText("PNG file path", &_sourcePath);
			auto queue = [this](Pending action) {
				_pending = action;
				_pendingTexture = _selectedTexture;
				_pendingPath = _sourcePath;
			};
			if (ImGui::Button("Import PNG / apply live")) queue(Pending::Import);
			ImGui::SameLine();
			if (ImGui::Button("Reload saved PNG")) queue(Pending::Reload);
			if (ImGui::Button("Restore original")) queue(Pending::Restore);
			ImGui::Checkbox("Preview original", &_showOriginal);
			ImGui::TextWrapped("%s", _status.c_str());
			ImGui::TextWrapped("PNG up to 2048 pixels; preserve the original aspect ratio. All objects sharing this texture ID change.");
		}
		else
		{
			ImGui::TextUnformatted("Read-only preview (not a packed object texture).");
		}
		const auto& shown = _showOriginal ? *texture : texture->Active();
		const auto* formatStr = graphics::k_TextureFormatStrings.at(static_cast<size_t>(shown.format));
		ImGui::Text("%u x %u, %s", shown.resolution.x, shown.resolution.y, formatStr);
		const float scale = std::min(512.0f / std::max(1u, static_cast<unsigned>(shown.resolution.x)),
		                             512.0f / std::max(1u, static_cast<unsigned>(shown.resolution.y)));
		ImGui::Image(static_cast<ImTextureID>(shown.handle.id), ImVec2(shown.resolution.x * scale, shown.resolution.y * scale));
	}

	ImGui::EndChild();
}

void TextureViewer::Update() noexcept
{
	if (_pending == Pending::None) return;
	const auto action = _pending;
	_pending = Pending::None;
	auto& textures = Locator::resources::value().GetTextures();
	if (!textures.Contains(_pendingTexture)) { _status = "Texture no longer available"; return; }
	auto texture = textures.Handle(_pendingTexture);
	if (!texture->pwPackId) { _status = "Read-only texture"; return; }
	std::string error;
	bool ok = false;
	switch (action)
	{
	case Pending::Import: ok = pw::ApplyPacked(*texture, _pendingPath, true, error); break;
	case Pending::Reload: ok = pw::ApplyPacked(*texture, pw::PackedPath(*texture->pwPackId), false, error); break;
	case Pending::Restore: ok = pw::RestorePacked(*texture, error); break;
	default: break;
	}
	_status = ok ? (action == Pending::Restore ? "Original restored; PNG retained as disabled backup." : "Live replacement applied.") : error;
	if (ok) _showOriginal = false;
}

void TextureViewer::ProcessEventOpen([[maybe_unused]] const SDL_Event& event) noexcept {}

void TextureViewer::ProcessEventAlways([[maybe_unused]] const SDL_Event& event) noexcept {}

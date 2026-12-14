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
#include <map>
#include <set>
#include <tuple>
#include "3D/L3DMesh.h"
#include "3D/LandIslandInterface.h"
#include "3D/L3DSubMesh.h"
#include "Resources/PWAssetExport.h"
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

void TextureViewer::BuildCatalog()
{
    auto& resources = Locator::resources::value();
    const auto& textures = Locator::resources::value().GetTextures();
    const auto& meshes = Locator::resources::value().GetMeshes();
    std::map<entt::id_type, std::set<std::string>> usage;
    meshes.Each([&](entt::id_type, const graphics::L3DMesh& mesh) {
        const auto group = pw::Category(mesh.GetDebugName());
        if (group == "Unsorted") return;
        for (const auto& sub : mesh.GetSubMeshes())
            for (const auto& p : sub->GetPrimitives())
                if (!mesh.GetSkins().contains(p.skinID) && textures.Contains(p.skinID)) usage[p.skinID].insert(group);
    });
    _catalog.clear();
    textures.Each([&](entt::id_type id, const graphics::Texture2d& texture) {
        const auto label = texture.pwPackId ? texture.name + " [" + pw::HexId(*texture.pwPackId) + "]" : texture.name;
        auto category = pw::Category(texture.name);
        auto found = usage.find(id);
        if (found != usage.end())
        {
            if (found->second.size() == 1) category = *found->second.begin();
            else if (found->second.size() > 1) category = "Shared";
        }
        _catalog.push_back({id, label, category});
    });
    std::sort(_catalog.begin(), _catalog.end(), [](const auto& a, const auto& b) {
        return std::tie(a.category, a.label, a.id) < std::tie(b.category, b.label, b.id);
    });
    _catalogSize = textures.Size();
    _catalogBuilt = true;
}
void TextureViewer::Draw() noexcept
{
    const auto& textures = Locator::resources::value().GetTextures();
    if (!_catalogBuilt || _catalogSize != textures.Size()) BuildCatalog();
    _filter.Draw("Search by name / ID");
    if (ImGui::Button("Refresh folders")) BuildCatalog();
    ImGui::SameLine();
    ImGui::Text("%zu textures", _catalog.size());
    ImGui::BeginChild("folders", ImVec2(275, 0), ImGuiChildFlags_Borders);
    if(Locator::terrainSystem::has_value())
    {
        const auto& island=Locator::terrainSystem::value();
        const auto title="Active terrain layers ("+std::to_string(island.PWLayerCount())+")";
        if(ImGui::TreeNode(title.c_str()))
        {
            for(unsigned i=0;i<island.PWLayerCount();++i)
            {
                const auto name="Layer "+pw::HexId(i)+(island.PWLayerReplaced(i)?" [edited]":"");
                if(!_filter.PassFilter(name.c_str())) continue;
                ImGui::PushID(static_cast<int>(i));
                if(ImGui::Selectable(name.c_str(),_terrainLayer==static_cast<int>(i))) _terrainLayer=static_cast<int>(i);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }
    static constexpr const char* categories[] = {"UI", "Landscape", "Nature", "Buildings", "Characters & creatures", "Effects", "Shared", "Unsorted"};
    for (const auto* category : categories)
    {
        size_t count = 0;
        for (const auto& entry : _catalog)
            if (entry.category == category && _filter.PassFilter(entry.label.c_str())) ++count;
        if (!count) continue;
        ImGui::PushID(category);
        const auto title = std::string(category) + " (" + std::to_string(count) + ")";
        if (ImGui::TreeNodeEx(title.c_str(), _filter.IsActive() ? ImGuiTreeNodeFlags_DefaultOpen : 0))
        {
            for (const auto& entry : _catalog)
            {
                if (entry.category != category || !_filter.PassFilter(entry.label.c_str())) continue;
                ImGui::PushID(static_cast<int>(entry.id));
                if (ImGui::Selectable(entry.label.c_str(), _terrainLayer<0 && _selectedTexture == entry.id)) { _selectedTexture = entry.id; _terrainLayer=-1; }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", entry.label.c_str());
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("viewer", ImVec2(0, 0));
    if(_terrainLayer>=0&&Locator::terrainSystem::has_value()&&static_cast<unsigned>(_terrainLayer)<Locator::terrainSystem::value().PWLayerCount()) _panel.DrawTerrain(static_cast<unsigned>(_terrainLayer));
    else if (textures.Contains(_selectedTexture)) _panel.Draw(_selectedTexture);
    else ImGui::TextWrapped("Select a texture from a category. Use Active terrain layers for rendered ground materials; legacy raw textures may not be sampled by the renderer.");
    ImGui::EndChild();
}
void TextureViewer::Update() noexcept { _panel.Update(); }

void TextureViewer::ProcessEventOpen([[maybe_unused]] const SDL_Event& event) noexcept {}

void TextureViewer::ProcessEventAlways([[maybe_unused]] const SDL_Event& event) noexcept {}

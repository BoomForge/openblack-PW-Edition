// Shared texture controls used by both asset viewers. GPL-3.0-or-later.
#include "PWTexturePanel.h"
#include "Graphics/Texture2d.h"
#include "Resources/PWAssetExport.h"
#include "Resources/PWTextureOverrides.h"
#include "Resources/ResourcesInterface.h"
#include "Locator.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <mutex>
#include <stdexcept>

using namespace openblack;
using namespace openblack::debug::gui;
struct PWTexturePanel::DialogState
{
    std::mutex mutex;
    bool done = false;
    entt::id_type id {};
    std::string path;
};
void PWTexturePanel::Browse(entt::id_type id)
{
    if (_dialog) return;
    _dialog = std::make_shared<DialogState>();
    _dialog->id = id;
    static const SDL_DialogFileFilter filters[] = {{"PNG images", "png"}};
    auto* context = new std::shared_ptr<DialogState>(_dialog);
    SDL_ShowOpenFileDialog([](void* userdata, const char* const* list, int) {
        std::unique_ptr<std::shared_ptr<DialogState>> owner(static_cast<std::shared_ptr<DialogState>*>(userdata));
        auto& state = **owner;
        std::lock_guard lock(state.mutex);
        if (list && list[0]) state.path = list[0];
        state.done = true;
    }, context, SDL_GetKeyboardFocus(), filters, 1, nullptr, false);
}
void PWTexturePanel::Draw(entt::id_type id)
{
    auto& textures = Locator::resources::value().GetTextures();
    if (!textures.Contains(id)) return;
    if (_selected != id)
    {
        _selected = id;
        _source.clear(); _status.clear(); _exported.clear(); _original = false;
    }
    auto texture = textures.Handle(id);
    ImGui::PushID("pw_texture_panel");
    ImGui::TextWrapped("%s", texture->name.c_str());
    auto queue = [&](Action action) { _target = id; _queuedPath = _source; _action = action; };
    if (texture->pwPackId || !texture->pwRawSource.empty())
    {
        if(texture->pwPackId) ImGui::Text("ID: 0x%s | %s",pw::HexId(*texture->pwPackId).c_str(),texture->pwReplacement?"Replacement":"Original");
        else ImGui::Text("Raw source | %s",texture->pwReplacement?"Replacement":"Original");
        ImGui::Text("Original: %u x %u", texture->resolution.x, texture->resolution.y);
        ImGui::InputText("PNG path", &_source);
        if (ImGui::Button("Browse PNG...")) Browse(id);
        ImGui::SameLine();
        if (ImGui::Button("Apply live")) queue(Action::Import);
        if (ImGui::Button("Reload saved PNG")) queue(Action::Reload);
        ImGui::SameLine();
        if (ImGui::Button("Restore original")) queue(Action::Restore);
        ImGui::Checkbox("Preview original", &_original);
        if(texture->pwPackId)
        {
            const auto& active=texture->Active();
            ImGui::Text("PBR: %s | %u authored maps",active.pwMaterial?"Packed map":"Procedural fallback",active.pwAuthoredMaterialMaps);
            if(ImGui::Button("Reload PBR maps")) queue(Action::ReloadMaterial);
            ImGui::TextWrapped("Optional normal (OpenGL), roughness and metallic PNGs beside the albedo: %s_normal.png etc.",pw::HexId(*texture->pwPackId).c_str());
        }
        else ImGui::TextWrapped("Raw replacement is saved and previewed. Some legacy raw assets are not sampled by OpenBlack's world renderer.");
        ImGui::TextWrapped("PNG up to 2048 px per axis. Any aspect ratio is accepted; preserve atlas layout and alpha. Shared texture: changes affect every model using this ID.");
        if (texture->pwReplacement && pw::DifferentAspect(texture->Active().resolution.x, texture->Active().resolution.y,
                                                           texture->resolution.x, texture->resolution.y))
            ImGui::TextWrapped("Note: replacement aspect ratio differs from original. Check UV alignment in the model preview.");
    }
    else ImGui::TextUnformatted("Read-only replacement type in this preview.");
    if (texture->pwPackId || !texture->pwRawSource.empty())
    {
        if (ImGui::Button("Export original PNG")) queue(Action::ExportOriginal);
        ImGui::SameLine();
        if (ImGui::Button("Export saved/current PNG")) queue(Action::ExportCurrent);
    }
    if (!_exported.empty())
    {
        ImGui::TextWrapped("Exported: %s", _exported.string().c_str());
        if (ImGui::Button("Open exported image")) pw::OpenLocal(_exported);
        ImGui::SameLine();
        if (ImGui::Button("Open export folder")) pw::OpenLocal(_exported.parent_path());
        if (ImGui::Button("Use exported PNG as replacement path")) _source = _exported.string();
    }
    ImGui::TextWrapped("%s", _status.c_str());
    const auto& shown = _original ? *texture : texture->Active();
    const float available = std::max(32.0f, ImGui::GetContentRegionAvail().x - 4.0f);
    const float scale = std::min(std::min(available, 512.0f) / std::max(1u, unsigned(shown.resolution.x)),
                                 384.0f / std::max(1u, unsigned(shown.resolution.y)));
    ImGui::Text("%u x %u", shown.resolution.x, shown.resolution.y);
    ImGui::Image(static_cast<ImTextureID>(shown.handle.id), ImVec2(shown.resolution.x * scale, shown.resolution.y * scale));
    ImGui::PopID();
}
void PWTexturePanel::Update()
{
    if (_dialog)
    {
        auto state = _dialog;
        std::lock_guard lock(state->mutex);
        if (state->done)
        {
            if (_selected == state->id && !state->path.empty()) _source = state->path;
            _dialog.reset();
        }
    }
    if (!_action) return;
    const auto action = *_action;
    _action.reset();
    try
    {
        auto& textures = Locator::resources::value().GetTextures();
        if (!textures.Contains(_target)) throw std::runtime_error("Texture no longer available");
        auto texture = textures.Handle(_target);
        std::string error;
        bool ok = false;
        switch (action)
        {
        case Action::ReloadMaterial:
            pw::ReloadPackedMaterial(*texture); _status="PBR maps refreshed (missing maps generated)"; return;
        case Action::Import: ok = pw::ApplyTexture(*texture, _queuedPath, true, error); break;
        case Action::Reload:
            ok = pw::ApplyTexture(*texture, pw::OverridePath(*texture), false, error);
            break;
        case Action::Restore: ok = pw::RestoreTexture(*texture, error); break;
        case Action::ExportOriginal:
        case Action::ExportCurrent:
            _exported = pw::ExportTexture(*texture, action == Action::ExportOriginal);
            _status = "PNG exported for local editing";
            return;
        }
        _status = ok ? (action == Action::Restore ? "Original restored" : "Replacement applied live") : error;
        if (ok) _original = false;
    }
    catch (const std::exception& ex) { _status = ex.what(); }
}

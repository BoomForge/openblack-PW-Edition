/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include "MeshViewer.h"

#include <algorithm>
#include <imgui_stdlib.h>
#include <cmath>
#include <set>
#include <limits>
#include <stdexcept>
#include <glm/geometric.hpp>
#include "Resources/PWAssetExport.h"
#include "Input/GameActionMapInterface.h"

#include <SDL3/SDL.h>
#include <mutex>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/transform.hpp>
#include <glm/gtx/vec_swizzle.hpp>
#include <imgui.h>
#include <imgui_bitfield.h>
#include <spdlog/spdlog.h>

#include "3D/L3DAnim.h"
#include "3D/L3DMesh.h"
#include "3D/L3DSubMesh.h"
#include "3D/LandIslandInterface.h"
#include "Camera/Camera.h"
#include "ECS/Components/Mesh.h"
#include "ECS/Registry.h"
#include "ECS/Systems/HandSystemInterface.h"
#include "Graphics/IndexBuffer.h"
#include "Graphics/RendererInterface.h"
#include "Graphics/Texture2d.h"
#include "Graphics/VertexBuffer.h"
#include "Locator.h"
#include "Resources/ResourcesInterface.h"
#include "Resources/PWTextureOverrides.h"

using namespace openblack;
using namespace openblack::debug::gui;

MeshViewer::MeshViewer() noexcept
    : Window("Asset Models", ImVec2(1240.0f, 840.0f))
    , _selectedMesh(resources::HashIdentifier(MeshId::Dummy))
    , _boundingBox(graphics::DebugLines::CreateBox(glm::vec4(1.0f, 0.0f, 0.0f, 0.5f)))
    , _frameBuffer(Locator::rendererInterface::value().CreateFrameBuffer(
          "MeshViewer", {512, 512}, graphics::TextureFormat::RGBA8, graphics::TextureFormat::Depth24Stencil8))
{
}

MeshViewer::~MeshViewer() noexcept = default;

struct MeshViewer::ObjDialogState
{
    std::mutex mutex;
    bool done = false;
    entt::id_type mesh {};
    std::string path;
};

void MeshViewer::BrowseOBJ()
{
    if (_objDialog) return;
    _objDialog=std::make_shared<ObjDialogState>();
    _objDialog->mesh=_selectedMesh;
    static const SDL_DialogFileFilter filters[]={{"OBJ models","obj"}};
    auto* context=new std::shared_ptr<ObjDialogState>(_objDialog);
    SDL_ShowOpenFileDialog([](void* userdata,const char* const* list,int) {
        std::unique_ptr<std::shared_ptr<ObjDialogState>> owner(static_cast<std::shared_ptr<ObjDialogState>*>(userdata));
        auto& state=**owner;
        std::lock_guard lock(state.mutex);
        if(list && list[0]) state.path=list[0];
        state.done=true;
    },context,SDL_GetKeyboardFocus(),filters,1,nullptr,false);
}

void MeshViewer::Draw() noexcept
{
	const float fontSize = ImGui::GetFontSize();
	auto& meshes = Locator::resources::value().GetMeshes();
	auto const& animations = Locator::resources::value().GetAnimations();

	_filter.Draw("Search models / animations");
	ImGui::InputScalar("Mesh flag filter", ImGuiDataType_U32, &_meshFlagFilter, nullptr, nullptr, "%08X",
	                   ImGuiInputTextFlags_CharsHexadecimal);
	uint32_t hoverIndex;
	ImGuiBitField::BitField("Mesh flag bit-field filter", &_meshFlagFilter, &hoverIndex);
	if (ImGui::IsItemHovered() && hoverIndex < k_L3DMeshFlagNames.size())
	{
		ImGui::SetTooltip("%s", k_L3DMeshFlagNames.at(hoverIndex).data());
	}

	ImGui::BeginChild("meshes", ImVec2(fontSize * 15.0f, 0));
	auto meshSize = ImGui::GetItemRectSize();
	ImGui::BeginChild("meshesSelect", ImVec2(meshSize.x - 5, meshSize.y - ImGui::GetTextLineHeight() - 5),
	                  ImGuiChildFlags_Borders);
	uint32_t displayedMeshes = 0;

	meshes.Each([this, &displayedMeshes](entt::id_type id, const graphics::L3DMesh& mesh) {
		if (_filter.PassFilter(mesh.GetDebugName().c_str()) && (_meshFlagFilter == 0xFFFFFFFFu || (mesh.GetFlags() & _meshFlagFilter) != 0u))
		{
			displayedMeshes++;
			auto flags = mesh.GetNumSubMeshes() > 0 ? 0 : ImGuiSelectableFlags_Disabled;
			if (ImGui::Selectable(mesh.GetDebugName().c_str(), id == _selectedMesh, flags))
			{
				_selectedMesh = id;
				_selectedSubMesh = 0;
				_selectedAnimation.reset();
				_rotatePreview = false;
				_materialTexture.reset();
				_frameModel = true;
				_exportStatus.clear();
				_exportedModel.clear();
				_importPath.clear();
			}
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", mesh.GetDebugName().c_str());
			}
		}
	});
	ImGui::EndChild();
	ImGui::Text("%u meshes", displayedMeshes);
	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("viewer", ImVec2(fontSize * -15.0f, 0));

	if (!meshes.Contains(_selectedMesh) || !_frameBuffer) { ImGui::EndChild(); return; }
	auto mesh = meshes.Handle(_selectedMesh);
	ImGui::TextUnformatted(mesh->GetDebugName().c_str());
	ImGui::TextWrapped("Hover preview: WASD / Shift speed, Ctrl+W/S or Q/E pitch, middle-drag rotate, wheel zoom.");
	const float previewSize = std::clamp(std::min(ImGui::GetContentRegionAvail().x - 8.0f,
	                                            ImGui::GetWindowHeight() * 0.52f), 64.0f, 512.0f);
	ImGui::BeginChild("previewViewport", ImVec2(0, previewSize + 8.0f), ImGuiChildFlags_None,
	                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::Image(static_cast<ImTextureID>(_frameBuffer->colorAttachment.id), ImVec2(previewSize, previewSize));
	NavigatePreview();
	ImGui::EndChild();
	ImGui::Checkbox("Whole model preview", &_wholeModel);
	ImGui::SameLine();
	if (ImGui::Button("Frame model")) _frameModel = true;
	if (_wholeModel) ImGui::Checkbox("Show all LODs / debug geometry", &_previewAllLODs);
	const auto importedCount=std::count_if(mesh->GetSubMeshes().begin(),mesh->GetSubMeshes().end(),
	    [](const auto& sub){return sub->HasPWGeometry();});
	ImGui::Text("Active geometry: %s (%zu replacement submeshes)", importedCount ? "Imported OBJ" : "Original L3D", static_cast<size_t>(importedCount));
	if (mesh->IsPWCompleteModel())
	{
		ImGui::TextWrapped("Complete imported model: original LOD slots ignored. Automatic distance LOD where useful.");
		for (const auto& part:mesh->GetSubMeshes()) if(part->HasPWGeometry())
			ImGui::Text("LOD triangles: %u / %u",part->GetMesh().GetIndexBuffer().count/3,part->IndexForLOD(true).count/3);
	}
	else if (importedCount)
	{
		if (ImGui::Button("Render all imported parts in world"))
		{
			try { pw::SetCompleteModelVisibility(*mesh,true); _exportStatus="All imported visual parts enabled in world"; }
			catch(const std::exception& ex) { _exportStatus=ex.what(); }
		}
		ImGui::SameLine();
		if (ImGui::Button("Use original LOD visibility"))
		{
			try { pw::SetCompleteModelVisibility(*mesh,false); _exportStatus="Original LOD visibility restored"; }
			catch(const std::exception& ex) { _exportStatus=ex.what(); }
		}
		ImGui::TextWrapped("Imported parts may represent separate LODs. Enable only the parts needed for the complete model below.");
	}
	ImGui::Separator();

	ImGui::Columns(2, nullptr, false);

	static std::array<char, 0x400> bitfieldTitle;
	{
		int32_t offset = 0;
		int32_t newLines = 1;
		for (uint32_t flag = 1; const auto& name : k_L3DMeshFlagNames)
		{
			if ((mesh->GetFlags() & flag) != 0)
			{
				auto writen = std::snprintf(bitfieldTitle.data() + offset, bitfieldTitle.size() - offset, "%s%s%s",
				                            offset != 0 ? "|" : "", offset > newLines * 100 ? "\n" : "", name.data());
				while (offset > newLines * 100)
				{
					newLines++;
				}
				offset += writen;
			}
			flag <<= 1;
		}
	}

	std::array<char, 0x20> meshFlagStr;
	std::snprintf(meshFlagStr.data(), meshFlagStr.size(), "Mesh flag=0x%X", mesh->GetFlags());
	if (ImGui::TreeNodeEx(meshFlagStr.data()))
	{
		ImGui::Text("%s", bitfieldTitle.data());
		ImGui::TreePop();
	}

	ImGui::Text("Bones %zu", mesh->GetBoneMatrices().size());

	if (mesh->ContainsExtraMetrics())
	{
		const auto& metrics = mesh->GetExtraMetrics();
		if (!metrics.empty() && ImGui::TreeNode("ExtraMetrics", "Extra Metrics %zu", metrics.size()))
		{
			std::array<char, 0x20> label;
			// TODO (#749) Maybe use std::views::enumerate
			for (int i = 0; auto& m : const_cast<std::vector<glm::mat4>&>(metrics))
			{
				if (i != 0)
				{
					ImGui::Separator();
				}
				snprintf(label.data(), label.size(), "m[%d][0]", i);
				ImGui::InputFloat4(label.data(), glm::value_ptr(m[0]), "%.3f", ImGuiInputTextFlags_ReadOnly);
				snprintf(label.data(), label.size(), "m[%d][1]", i);
				ImGui::InputFloat4(label.data(), glm::value_ptr(m[1]), "%.3f", ImGuiInputTextFlags_ReadOnly);
				snprintf(label.data(), label.size(), "m[%d][2]", i);
				ImGui::InputFloat4(label.data(), glm::value_ptr(m[2]), "%.3f", ImGuiInputTextFlags_ReadOnly);
				snprintf(label.data(), label.size(), "m[%d][3]", i);
				ImGui::InputFloat4(label.data(), glm::value_ptr(m[3]), "%.3f", ImGuiInputTextFlags_ReadOnly);
				++i;
			}
			ImGui::TreePop();
		}
	}

	if (mesh->GetSubMeshes().empty())
	{
		ImGui::TextUnformatted("No submeshes");
		ImGui::Columns(1);
		ImGui::EndChild();
		return;
	}
	ImGui::Text("%zu submeshes", mesh->GetSubMeshes().size());
	if (ImGui::Button("Export L3D + textures")) { _exportMesh = _selectedMesh; _exportModel = false; }
	if (!mesh->IsBoned() && ImGui::Button("Export OBJ + textures")) { _exportMesh = _selectedMesh; _exportModel = true; }
	if (mesh->IsBoned()) ImGui::TextWrapped("Rigged mesh: native L3D export only for now.");
	if (!_exportedModel.empty())
	{
		ImGui::TextWrapped("%s", _exportedModel.string().c_str());
		if (ImGui::Button("Open model export folder")) pw::OpenLocal(_exportedModel.parent_path());
	}
	ImGui::InputText("Edited OBJ / L3D bundle path", &_importPath);
	auto queueImport = [&](ImportAction action) { _importAction=action; _importMesh=_selectedMesh; _queuedImport=_importPath; };
	if (!pw::ModelOverridePath(*mesh).empty())
	{
		if (ImGui::Button("Browse edited OBJ...")) BrowseOBJ();
		if (ImGui::Button("Import edited OBJ + UVs live")) queueImport(ImportAction::Geometry);
		if (ImGui::Button("Import OBJ + bundle textures")) queueImport(ImportAction::Both);
		if (ImGui::Button("Restore original model")) queueImport(ImportAction::Restore);
		ImGui::TextWrapped("Select the OBJ actually exported from Blender, with UV coordinates and normals. Original PW material names are recommended; unused LODs may be omitted. Original collision remains.");
	}
	if (ImGui::Button("Import bundle textures live")) queueImport(ImportAction::Textures);
	ImGui::TextWrapped("%s", _exportStatus.c_str());
	ImGui::SliderInt("submesh", &_selectedSubMesh, 0, static_cast<int>(mesh->GetSubMeshes().size()) - 1);
	ImGui::DragFloat3("position", &_cameraPosition[0], 0.5f);
	ImGui::Checkbox("View bounding box", &_viewBoundingBox);
	ImGui::Checkbox("Show matching armature", &_matchBones);

	auto const& subMeshes = mesh->GetSubMeshes();
	auto subMeshSize = static_cast<int>(subMeshes.size());

	if (_selectedSubMesh >= subMeshSize)
	{
		_selectedSubMesh = static_cast<int>(subMeshes.size() - 1);
		SPDLOG_LOGGER_WARN(spdlog::get("game"), "Selected submesh ({}) is out of bounds for the given mesh ({})",
		                   _selectedSubMesh, mesh->GetDebugName());
	}

	if (_selectedSubMesh >= mesh->GetNumSubMeshes())
	{
		_selectedSubMesh = 0;
	}

	auto const& submesh = mesh->GetSubMeshes()[_selectedSubMesh];
	if (!mesh->IsPWCompleteModel() && submesh->HasPWGeometry() && !submesh->IsPhysics())
	{
		bool visible=submesh->DrawInWorld();
		if (ImGui::Checkbox("Render selected part in world", &visible))
		{
			try { pw::SetModelPartVisibility(*mesh,submesh->SourceIndex(),visible); _exportStatus="Imported part visibility saved"; }
			catch(const std::exception& ex) { _exportStatus=ex.what(); }
		}
	}

	auto flags = submesh->GetFlags();
	std::array<char, 0x20> subMeshFlagStr;
	uint32_t flagsRaw;
	memcpy(&flagsRaw, &flags, sizeof(flagsRaw));
	std::snprintf(subMeshFlagStr.data(), subMeshFlagStr.size(), "SubMesh flag=0x%X", flagsRaw);
	if (ImGui::TreeNodeEx(subMeshFlagStr.data()))
	{
		ImGui::Text("%s%s%s\nLOD Mask=0%s%s%s\nStatus=%u\nunknown1=0x%x\nunknown2=0x%x\nunknown2=0x%x",
		            flags.hasBones ? "[Bones] " : "", flags.isPhysics ? "[Physics] " : "", flags.isWindow ? "[Window] " : "",
		            (flags.lodMask & 0b001) == 0 ? "" : "|1", (flags.lodMask & 0b010) == 0 ? "" : "|2",
		            (flags.lodMask & 0b100) == 0 ? "" : "|4", flags.status, flags.unknown1, flags.unknown2, flags.unknown3);
		ImGui::TreePop();
	}

	auto const& graphicsMesh = submesh->GetMesh();
	ImGui::Text("Vertices %u, Indices %u", graphicsMesh.GetVertexBuffer().vertexCount, graphicsMesh.GetIndexBuffer().count);
    if (ImGui::TreeNodeEx("Material textures", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const auto& textures = Locator::resources::value().GetTextures();
        std::set<uint32_t> seen;
        for (const auto& part : mesh->GetSubMeshes())
        {
            for (const auto& primitive : part->GetPrimitives())
            {
                if (!seen.insert(primitive.skinID).second) continue;
                if (mesh->GetSkins().contains(primitive.skinID))
                    ImGui::Text("Embedded skin 0x%X (read-only)", primitive.skinID);
                else if (textures.Contains(primitive.skinID))
                {
                    const auto texture = textures.Handle(primitive.skinID);
                    const auto label = texture->name + " [" + pw::HexId(primitive.skinID) + "]";
                    ImGui::PushID(static_cast<int>(primitive.skinID));
                    if (ImGui::Selectable(label.c_str(), _materialTexture == primitive.skinID))
                        _materialTexture = primitive.skinID;
                    ImGui::PopID();
                }
            }
        }
        if (_materialTexture && textures.Contains(*_materialTexture))
        {
            _texturePanel.Draw(*_materialTexture);
            ImGui::Checkbox("Inspect imported UV layout", &_showImportedUVs);
            if (_showImportedUVs)
            {
                const auto texture=textures.Handle(*_materialTexture);
                const auto& active=texture->Active();
                const float w=std::max(1.0f,float(active.resolution.x)), h=std::max(1.0f,float(active.resolution.y));
                const float scale=std::min(std::max(32.0f,ImGui::GetContentRegionAvail().x-4.0f)/w,300.0f/h);
                const ImVec2 size(w*scale,h*scale);
                ImGui::Image(static_cast<ImTextureID>(active.handle.id),size);
                const auto lo=ImGui::GetItemRectMin(),hi=ImGui::GetItemRectMax();
                auto* draw=ImGui::GetWindowDrawList();
                draw->PushClipRect(lo,hi,true);
                size_t triangles=0;
                for (const auto& part:mesh->GetSubMeshes())
                {
                    if (mesh->IsPWCompleteModel() && !part->HasPWGeometry()) continue;
                    if (_wholeModel && !_previewAllLODs && !part->DrawInWorld()) continue;
                    if (!_wholeModel && part.get()!=submesh.get()) continue;
                    for (const auto& tri:part->PWUVPreview())
                    {
                        if (tri.skinID!=*_materialTexture) continue;
                        auto uv=[&](size_t i){return ImVec2(lo.x+tri.uv[i][0]*size.x,lo.y+tri.uv[i][1]*size.y);};
                        draw->AddTriangle(uv(0),uv(1),uv(2),IM_COL32(255,220,30,230));
                        ++triangles;
                    }
                }
                draw->PopClipRect();
                ImGui::TextWrapped("%zu sampled imported UV triangles for visible submeshes. UVs outside 0-1 are clipped in this inspection view.",triangles);
                if(!triangles) ImGui::TextWrapped("No imported UVs for this material in the current preview selection.");
            }
        }
        ImGui::TreePop();
    }

	if (_selectedSubMesh >= 0 && ImGui::TreeNodeEx("Spawn"))
	{
		ImGui::Text("Right click on map to set location");
		ImGui::DragFloat3("Location", glm::value_ptr(_spawnLocation));
		ImGui::SliderFloat("Rotation", &_spawnRotation, -180.0f, 180.0f, "%.2f degrees");
		ImGui::DragFloat("Scale", &_spawnScale);
		if (ImGui::Button("Spawn"))
		{
			auto& registry = Locator::entitiesRegistry::value();
			auto entity = registry.Create();
			auto rot = glm::eulerAngleY(glm::radians(_spawnRotation));
			auto scale = glm::vec3(_spawnScale, _spawnScale, _spawnScale);
			registry.Assign<ecs::components::Transform>(entity, _spawnLocation, rot, scale);
			registry.Assign<ecs::components::Mesh>(entity, _selectedMesh, static_cast<int8_t>(0), static_cast<int8_t>(0));
		}
		ImGui::TreePop();
	}

	ImGui::NextColumn();

	if (mesh->ContainsLandscapeFeature() && !mesh->GetFootprints().empty() &&
	    ImGui::TreeNodeEx("Footprint", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::SliderInt("index", &_selectedFootprint, 0, static_cast<int>(mesh->GetFootprints().size() - 1));
		if (_selectedFootprint >= static_cast<int>(mesh->GetFootprints().size()))
		{
			_selectedFootprint = static_cast<int>(mesh->GetFootprints().size()) - 1;
		}
		const auto& footprint = mesh->GetFootprints().at(_selectedFootprint);
		ImGui::Image(static_cast<ImTextureID>(footprint.texture->handle.id), ImVec2(128, 128));
		ImGui::TreePop();
	}

	if (_selectedAnimation && !animations.Handle(*_selectedAnimation)->GetFrames().empty())
	{
		auto const& animation = animations.Handle(*_selectedAnimation);
		ImGui::Text("%zu frames", animation->GetFrames().size());
		ImGui::Text("Duration %u frames", animation->GetDuration());
		ImGui::SliderInt("frame", &_selectedFrame, 0, static_cast<int>(animation->GetFrames().size() - 1));
		if (_selectedFrame >= static_cast<int>(animation->GetFrames().size()))
		{
			_selectedFrame = static_cast<int>(animation->GetFrames().size()) - 1;
		}
		ImGui::Text("Time %u, Bones %zu", animation->GetFrames()[_selectedFrame].time,
		            animation->GetFrames()[_selectedFrame].bones.size());
		ImGui::Text("unknown at 0x20 = 0x%08X", animation->_unknown_0x20);
		ImGui::Text("unknowns 0x24-0x34 =\n%.4f %.4f %.4f %.4f %.4f", animation->_unknown_0x24, animation->_unknown_0x28,
		            animation->_unknown_0x2C, animation->_unknown_0x30, animation->_unknown_0x34);
	}
	ImGui::Columns(1);



	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("animations", ImVec2(fontSize * 15.0f, 0));
	auto animationSize = ImGui::GetItemRectSize();
	ImGui::BeginChild("animationSelect", ImVec2(animationSize.x - 5, animationSize.y - ImGui::GetTextLineHeight() - 5),
	                  ImGuiChildFlags_Borders);
	uint32_t displayedAnimations = 0;
	if (_matchBones && _selectedAnimation.has_value() &&
	    animations.Handle(*_selectedAnimation)->GetBoneMatrices(0).size() != mesh->GetBoneMatrices().size())
	{
		_selectedAnimation.reset();
	}
	animations.Each([this, &mesh, &displayedAnimations](entt::id_type id, const L3DAnim& animation) {
		if (_filter.PassFilter(animation.GetName().c_str()) &&
		    (!_matchBones || (animation.GetBoneMatrices(0).size() == mesh->GetBoneMatrices().size())))
		{
			displayedAnimations++;
			if (ImGui::Selectable(animation.GetName().c_str(), _selectedAnimation == id))
			{
				_selectedAnimation = id;
			}
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", animation.GetName().c_str());
			}
		}
	});
	ImGui::EndChild();
	ImGui::Text("%u animations", displayedAnimations);
	ImGui::EndChild();
}

void MeshViewer::FrameModel(const graphics::L3DMesh& mesh)
{
    auto bounds = mesh.GetBoundingBox();
    if(mesh.IsPWCompleteModel()) for(const auto& part:mesh.GetSubMeshes()) if(part->HasPWGeometry()) {bounds=part->PWBounds();break;}
    auto size = bounds.Size();
    auto center = bounds.Center();
    const float extent = std::max({size.x, size.y, size.z, 0.1f});
    _cameraScale = std::isfinite(extent) ? std::clamp(extent, 0.1f, 10000.0f) : 1.0f;
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) center = glm::vec3(0);
    _yaw = -2.35619449f; _pitch = -0.35f;
    const glm::vec3 forward(std::cos(_pitch)*std::sin(_yaw), std::sin(_pitch), std::cos(_pitch)*std::cos(_yaw));
    _cameraPosition = center - forward * (_cameraScale * 1.8f);
}
void MeshViewer::NavigatePreview()
{
    const auto& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) _rotatePreview = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) _rotatePreview = false;
    const bool active = (hovered || _rotatePreview) && !io.WantTextInput && (!ImGui::IsAnyItemActive() || _rotatePreview);
    if (active)
    {
        ImGui::SetNextFrameWantCaptureKeyboard(true);
        if (!_previewControls)
        {
            SDL_Event release {};
            release.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            Locator::gameActionSystem::value().ProcessEvent(release);
        }
        const float dt = std::clamp(io.DeltaTime, 0.0f, 0.05f);
        const float w = float(ImGui::IsKeyDown(ImGuiKey_W)) - float(ImGui::IsKeyDown(ImGuiKey_S));
        const float d = float(ImGui::IsKeyDown(ImGuiKey_D)) - float(ImGui::IsKeyDown(ImGuiKey_A));
        const float pitch = float(ImGui::IsKeyDown(ImGuiKey_Q)) - float(ImGui::IsKeyDown(ImGuiKey_E));
        if (_rotatePreview) { _yaw -= io.MouseDelta.x * 0.008f; _pitch -= io.MouseDelta.y * 0.008f; }
        _pitch = std::clamp(_pitch + (pitch + (io.KeyCtrl ? w : 0.0f)) * dt * 1.5f, -1.50f, 1.50f);
        const glm::vec3 forward(std::sin(_yaw), 0, std::cos(_yaw));
        const glm::vec3 right(-forward.z, 0, forward.x);
        const glm::vec3 look(std::cos(_pitch)*forward.x, std::sin(_pitch), std::cos(_pitch)*forward.z);
        const float step = _cameraScale * dt * (io.KeyShift ? 2.0f : 1.0f);
        _cameraPosition += (forward * (io.KeyCtrl ? 0.0f : w) + right * d) * step;
        if (hovered) _cameraPosition += look * io.MouseWheel * _cameraScale * 0.18f;
    }
    _previewControls = active;
}

void MeshViewer::Update() noexcept
{
	using namespace ecs::components;

	auto& renderer = Locator::rendererInterface::value();

	auto& meshes = Locator::resources::value().GetMeshes();
	auto const& animations = Locator::resources::value().GetAnimations();
	_texturePanel.Update();
	if (_objDialog)
	{
		auto state=_objDialog;
		std::lock_guard lock(state->mutex);
		if(state->done)
		{
			if(state->mesh==_selectedMesh && !state->path.empty()) _importPath=state->path;
			_objDialog.reset();
		}
	}
	if (_exportModel)
	{
		const bool obj = *_exportModel;
		_exportModel.reset();
		try
		{
			if (!meshes.Contains(_exportMesh)) throw std::runtime_error("Model is no longer available");
			_exportedModel = pw::ExportModel(*meshes.Handle(_exportMesh), obj);
			_importPath = _exportedModel.string();
			_exportStatus = "Model and texture bundle exported";
		}
		catch (const std::exception& ex) { _exportStatus = ex.what(); }
	}
	if (_importAction)
	{
		const auto action=*_importAction; _importAction.reset();
		try
		{
			if(!meshes.Contains(_importMesh)) throw std::runtime_error("Model no longer available");
			auto target=meshes.Handle(_importMesh);
			if(action==ImportAction::Geometry || action==ImportAction::Both)
			{
				_exportStatus=pw::ImportModel(*target,_queuedImport,true)+" | Source: "+_queuedImport;
				_frameModel=true; _wholeModel=true;
				for(size_t i=0;i<target->GetSubMeshes().size();++i) if(target->GetSubMeshes()[i]->HasPWGeometry()) {_selectedSubMesh=static_cast<int>(i);break;}
				if(action==ImportAction::Both)
				{
					try { _exportStatus+=" | "+pw::ImportBundleTextures(*target,_queuedImport); }
					catch(const std::exception& ex) { _exportStatus+=" | Geometry applied; texture import failed: "+std::string(ex.what()); }
				}
			}
			else if(action==ImportAction::Restore) { pw::RestoreModel(*target); _exportStatus="Original geometry restored"; }
			else _exportStatus=pw::ImportBundleTextures(*target,_queuedImport);
		}
		catch(const std::exception& ex) { _exportStatus="IMPORT FAILED: "+std::string(ex.what()); SPDLOG_LOGGER_WARN(spdlog::get("game"), "PW import failed from {}: {}",_queuedImport,ex.what()); }
	}
	if (!meshes.Contains(_selectedMesh) || !_frameBuffer) return;
	const auto& mesh = meshes.Handle(_selectedMesh);
	if (_frameModel) { FrameModel(*mesh); _frameModel = false; }
	const glm::vec3 look(std::cos(_pitch)*std::sin(_yaw), std::sin(_pitch), std::cos(_pitch)*std::cos(_yaw));
	Camera camera;
	camera.SetOrigin(_cameraPosition).SetFocus(_cameraPosition + look).SetProjectionMatrixPerspective(70.0f, 1.0f,
	    std::max(0.001f, _cameraScale * 0.001f), std::max(1024.0f, _cameraScale * 100.0f));
	if (_selectedSubMesh >= 0 && static_cast<uint32_t>(_selectedSubMesh) < mesh->GetSubMeshes().size())
	{
		const auto identity = glm::mat4(1.0f);
		graphics::RendererInterface::L3DMeshSubmitDesc desc = {};
		desc.viewId = k_ViewId;
		desc.camera = &camera;
		desc.frameBuffer = _frameBuffer.get();
		desc.boundingBox = _viewBoundingBox ? _boundingBox.get() : nullptr;
		desc.modelMatrices = &identity;
		desc.matrixCount = 1;
		desc.drawAll = !_wholeModel || _previewAllLODs;
		std::vector<glm::mat4> bones; // In this scope to prevent free before draw
		if (mesh->IsBoned())
		{
			bones = mesh->GetBoneMatrices();
			const std::vector<uint32_t>& boneParents = mesh->GetBoneParents();
			if (_selectedAnimation.has_value() && _matchBones)
			{
				const auto& frames = animations.Handle(*_selectedAnimation)->GetFrames();
				if (!frames.empty())
				{
					_selectedFrame = std::clamp(_selectedFrame, 0, static_cast<int>(frames.size()) - 1);
					for (uint32_t i = 0; i < std::min(frames[_selectedFrame].bones.size(), bones.size()); ++i)
					{
						bones[i] = frames[_selectedFrame].bones[i];
						if (boneParents[i] < bones.size())
						{
							bones[i] = bones[boneParents[i]] * bones[i];
						}
					}
				}
			}
			desc.modelMatrices = bones.data();
			desc.matrixCount = static_cast<uint8_t>(bones.size());
		}
		renderer.DrawMesh(*mesh, desc, _wholeModel ? std::numeric_limits<uint8_t>::max() : static_cast<uint8_t>(_selectedSubMesh));
	}

	// Get hand position for spawn location
	const auto positions = Locator::handSystem::value().GetPlayerHandPositions();
	if (positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Left)] ||
	    positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Right)])
	{
		const auto position = positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Left)].value_or(
		    positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Right)].value_or(glm::zero<glm::vec3>()));
		_handPosition = position;
		_handPosition.y = Locator::terrainSystem::value().GetHeightAt(glm::xz(_handPosition));
	}
}

void MeshViewer::ProcessEventOpen(const SDL_Event& event) noexcept
{
	const ImGuiIO& io = ImGui::GetIO();
	switch (event.type)
	{
	default:
		break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	{
		if (!io.WantCaptureMouse)
		{
			if (event.button.button == SDL_BUTTON_RIGHT)
			{
				_spawnLocation = _handPosition;
			}
		}
	}
	break;
	}
}

void MeshViewer::ProcessEventAlways([[maybe_unused]] const SDL_Event& event) noexcept {}

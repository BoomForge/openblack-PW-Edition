/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <memory>
#include <optional>

#include <entt/core/fwd.hpp>
#include <glm/vec3.hpp>
#include <imgui.h>

#include "3D/AllMeshes.h"
#include "Graphics/DebugLines.h"
#include "Graphics/FrameBuffer.h"
#include "Graphics/RenderPass.h"
#include "Window.h"
#include "PWTexturePanel.h"
#include <filesystem>
#include <string>

namespace openblack
{

namespace graphics
{
class Mesh;
class L3DMesh;
}

namespace debug::gui
{
class MeshViewer final: public Window
{
public:
	MeshViewer() noexcept;
	~MeshViewer() noexcept;

protected:
	void Draw() noexcept override;
	void Update() noexcept override;
	void ProcessEventOpen(const SDL_Event& event) noexcept override;
	void ProcessEventAlways(const SDL_Event& event) noexcept override;

private:
	static constexpr graphics::RenderPass k_ViewId = graphics::RenderPass::MeshViewer;
	entt::id_type _selectedMesh;
	int _selectedSubMesh {0};
	std::optional<entt::id_type> _selectedAnimation;
	int _selectedFootprint {0};
	int _selectedFrame {0};
	ImGuiTextFilter _filter;
	uint32_t _meshFlagFilter {0xFFFFFFFF};
	bool _matchBones {true};
	glm::vec3 _cameraPosition {5.0f, 3.0f, 5.0f};
	float _yaw {-2.35619449f}, _pitch {-0.35f}, _cameraScale {1.0f};
	bool _frameModel {true}, _rotatePreview {false}, _previewControls {false}, _wholeModel {true};
	std::optional<entt::id_type> _materialTexture;
	PWTexturePanel _texturePanel;
	std::optional<bool> _exportModel;
	entt::id_type _exportMesh {};
	std::filesystem::path _exportedModel;
	std::string _exportStatus;
	std::string _importPath;
	enum class ImportAction { Geometry, Textures, Both, Restore };
	struct ObjDialogState;
	std::shared_ptr<ObjDialogState> _objDialog;
	void BrowseOBJ();
	bool _showImportedUVs {false}, _previewAllLODs {false};
	std::optional<ImportAction> _importAction;
	entt::id_type _importMesh {};
	std::string _queuedImport;
	void NavigatePreview();
	void FrameModel(const graphics::L3DMesh& mesh);
	glm::vec3 _handPosition {0.0f, 0.0f, 0.0f};
	glm::vec3 _spawnLocation {0.0f, 0.0f, 0.0f};
	float _spawnRotation {0.0f};
	float _spawnScale {1.0f};
	bool _viewBoundingBox {false};
	std::unique_ptr<graphics::Mesh> _boundingBox;
	std::unique_ptr<graphics::FrameBuffer> _frameBuffer;
};

} // namespace debug::gui

} // namespace openblack

/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include <SDL3/SDL_gpu.h>
#define LOCATOR_IMPLEMENTATIONS

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <fstream>

#include <SDL3/SDL.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/compatibility.hpp>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <imgui_user.h>

#include "3D/SkyInterface.h"
#include "3D/LandIslandInterface.h"
#include "Graphics/Texture2d.h"
#include "Audio.h"
#include "Camera/Camera.h"
#include "Console.h"
#include "ECS/Components/LivingAction.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/Villager.h"
#include "ECS/Registry.h"
#include "ECS/Systems/HandSystemInterface.h"
#include "ECS/Systems/LivingActionSystemInterface.h"
#include "EngineConfig.h"
#include "Resources/PWVisualSettings.h"
#include "Resources/PWWeather.h"
#include "FileSystem/FileSystemInterface.h"
#include "Game.h"
#include "Graphics/RendererInterface.h"
#include "Gui.h"
#include "LHVMViewer.h"
#include "LandIsland.h"
#include "Locator.h"
#include "MeshViewer.h"
#include "PathFinding.h"
#include "Profiler.h"
#include "PWQuitConfirmation.h"
#include "Resources/ResourcesInterface.h"
#include "Temple.h"
#include "TextureViewer.h"
#include "Windowing/WindowingInterface.h"

using namespace openblack;
using namespace openblack::debug::gui;

std::unique_ptr<DebugGuiInterface> DebugGuiInterface::Create() noexcept
{
	IMGUI_CHECKVERSION();
	auto* imgui = ImGui::CreateContext();

	std::vector<std::unique_ptr<Window>> debugWindows;
	debugWindows.emplace_back(new Profiler);
	debugWindows.emplace_back(new MeshViewer);
	debugWindows.emplace_back(new TextureViewer);
	debugWindows.emplace_back(new Console);
	debugWindows.emplace_back(new LandIsland);
	debugWindows.emplace_back(new LHVMViewer);
	debugWindows.emplace_back(new PathFinding);
	debugWindows.emplace_back(new Audio);
	debugWindows.emplace_back(new TempleInterior);

	auto gui = std::unique_ptr<DebugGuiInterface>(new (std::nothrow)
	                                                  Gui(imgui, std::move(debugWindows), !Locator::windowing::has_value()));
	if (gui == nullptr)
	{
		ImGui::DestroyContext(imgui);
		return nullptr;
	}

	if (Locator::windowing::has_value() && Locator::rendererInterface::has_value())
	{
		auto& windowingSystem = Locator::windowing::value();
		auto& renderer = Locator::rendererInterface::value();
		auto* window = reinterpret_cast<SDL_Window*>(windowingSystem.GetHandle());
		auto* device = reinterpret_cast<SDL_GPUDevice*>(renderer.GetDevice());

		ImGui_ImplSDL3_InitForSDLGPU(window);
		ImGui_ImplSDLGPU3_InitInfo initInfo = {
		    .Device = device,
		    .ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(device, window),
		    .MSAASamples = SDL_GPU_SAMPLECOUNT_1,
		};
		ImGui_ImplSDLGPU3_Init(&initInfo);
	}

	return gui;
}

Gui::Gui(ImGuiContext* imgui, std::vector<std::unique_ptr<Window>>&& debugWindows, bool headless) noexcept
    : _imgui(imgui)
    , _headless(headless)
    , _debugWindows(std::move(debugWindows))
{
}

Gui::~Gui() noexcept
{
	if (!_headless)
	{
		ImGui_ImplSDLGPU3_Shutdown();
		ImGui_ImplSDL3_Shutdown();
	}
	ImGui::DestroyContext(_imgui);
}

bool Gui::StealsFocus() const noexcept
{
	return _stealsFocus;
}

void Gui::SetScale(float scale) noexcept
{
	ImGui::SetCurrentContext(_imgui);

	float dpiScale = 1.0f;
	if (!_headless)
	{
		auto* window = reinterpret_cast<SDL_Window*>(Locator::windowing::value().GetHandle());
		const float contentScale = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window));
		if (contentScale > 0.0f)
		{
			dpiScale = contentScale;
		}
	}

	if (scale == _scale && dpiScale == _dpiScale)
	{
		return;
	}
	_scale = scale;
	_dpiScale = dpiScale;

	ImGuiStyle style;
	ImGui::StyleColorsDark(&style);
	style.ScaleAllSizes(scale * dpiScale);
	style.FontScaleMain = scale;
	style.FontScaleDpi = dpiScale;
	ImGui::GetStyle() = style;
}

bool Gui::ProcessEvents(const SDL_Event& event) noexcept
{
	ImGui::SetCurrentContext(_imgui);

	for (auto& window : _debugWindows)
	{
		window->WindowProcessEvent(event);
	}

	ImGui_ImplSDL3_ProcessEvent(&event);

	const auto& io = ImGui::GetIO();
	_stealsFocus = io.WantCaptureMouse;
	switch (event.type)
	{
	default:
		break;
	case SDL_EVENT_QUIT:
		_stealsFocus = false;
		break;
	case SDL_EVENT_TEXT_INPUT:
		_stealsFocus = io.WantTextInput;
		break;
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		_stealsFocus = io.WantCaptureKeyboard;
		break;
	case SDL_EVENT_WINDOW_RESIZED:
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		_stealsFocus = false;
		break;
	}
	return _stealsFocus;
}

void Gui::NewFrame() noexcept
{
	ImGui::SetCurrentContext(_imgui);
	ImGui_ImplSDLGPU3_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGuiIO& io = ImGui::GetIO();
	io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
	ImGui::NewFrame();
}

bool Gui::Loop() noexcept
{
	for (auto& window : _debugWindows)
	{
		window->WindowUpdate();
	}
	NewFrame();
    if(Game::Instance()&&Game::Instance()->Capture().photo){ImGui::Render();_stealsFocus=false;return false;}
	if (ShowMenu())
	{
		// Exit option selected
		return true;
	}
	for (auto& window : _debugWindows)
	{
		window->WindowDraw();
	}
	ShowVillagerNames();
	ShowCameraPositionOverlay();

	ImGui::Render();

	return false;
}

void Gui::Draw(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* targetTexture) noexcept
{
	ImGui::SetCurrentContext(_imgui);

	ImDrawData* drawData = ImGui::GetDrawData();
	const bool isMinimized = (drawData->DisplaySize.x <= 0.0f || drawData->DisplaySize.y <= 0.0f);

	if (targetTexture != nullptr && !isMinimized)
	{
		// This is mandatory: call Imgui_ImplSDLGPU3_PrepareDrawData() to upload the vertex/index buffer!
		ImGui_ImplSDLGPU3_PrepareDrawData(drawData, cmdBuf);

		// Setup and start a render pass

		const ImVec4 clearColor = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
		SDL_GPUColorTargetInfo targetInfo = {};
		targetInfo.texture = targetTexture;
		targetInfo.clear_color = SDL_FColor {clearColor.x, clearColor.y, clearColor.z, clearColor.w};
		targetInfo.load_op = SDL_GPU_LOADOP_DONT_CARE;
		targetInfo.store_op = SDL_GPU_STOREOP_STORE;
		targetInfo.mip_level = 0;
		targetInfo.layer_or_depth_plane = 0;
		targetInfo.cycle = false;
		SDL_GPURenderPass* renderPass = SDL_BeginGPURenderPass(cmdBuf, &targetInfo, 1, nullptr);

		// Render ImGui
		ImGui_ImplSDLGPU3_RenderDrawData(drawData, cmdBuf, renderPass);

		SDL_EndGPURenderPass(renderPass);
	}
}

bool Gui::ShowMenu() noexcept
{
	if (ImGui::BeginMainMenuBar())
	{
		auto& game = *Game::Instance();
		if (ImGui::BeginMenu("Load Island"))
		{
			auto& resources = Locator::resources::value();
			auto& levelsManager = resources.GetLevels();
			auto campaigns = std::vector<const Level*>();
			auto playgrounds = std::vector<const Level*>();
			levelsManager.Each([&campaigns, &playgrounds](entt::id_type /*id*/, const Level& level) {
				if (level.GetType() == Level::LandType::Campaign)
				{
					campaigns.emplace_back(&level);
				}
				else
				{
					playgrounds.emplace_back(&level);
				}
			});

			std::sort(campaigns.begin(), campaigns.end(),
			          [](const Level* level1, const Level* level2) { return level1->GetName() < level2->GetName(); });
			std::sort(playgrounds.begin(), playgrounds.end(),
			          [](const Level* level1, const Level* level2) { return level1->GetName() < level2->GetName(); });

			auto menuItem = [&game](const auto& label, const std::filesystem::path& path, const std::string description,
			                        bool validLevel) {
				if (ImGui::MenuItem(label.data(), nullptr, false, validLevel))
				{
					game.LoadMap(path);
				}
				if (!description.empty() && ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%s", description.c_str());
				}
			};

			if (ImGui::BeginMenu("Story Islands"))
			{
				for (auto& level : campaigns)
				{
					menuItem(level->GetName(), level->GetScriptPath(), level->GetDescription(), level->IsValid());
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Playground Islands"))
			{
				for (auto& level : playgrounds)
				{
					menuItem(level->GetName(), level->GetScriptPath(), level->GetDescription(), level->IsValid());
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}

		auto& config = Locator::config::value();

		if (ImGui::BeginMenu("World"))
		{
			if (ImGui::SliderFloat("Time of Day", &config.timeOfDay, 0.0f, 24.0f, "%.3f"))
			{
				Game::Instance()->SetTime(fmodf(config.timeOfDay, 24.0f));
			}

			ImGui::Text("Sky Type Index %f", Locator::skySystem::value().GetCurrentSkyType());
			ImGui::SliderFloat("Sky alignment", &config.skyAlignment, -1.0f, 1.0f, "%.3f");

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Assets"))
		{
			for (auto& window : _debugWindows)
			{
				const auto& name = window->GetName();
				if (name == "Asset Models" || name == "Asset Textures")
					if (ImGui::MenuItem(name.c_str())) window->Open();
			}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Debug"))
		{
			if (ImGui::BeginMenu("Windows"))
			{
				for (auto& window : _debugWindows)
				{
					if (ImGui::MenuItem(window->GetName().c_str()))
					{
						window->Open();
					}
				}
				ImGui::EndMenu();
			}

			if (ImGui::BeginMenu("Villager Names"))
			{
				ImGui::Checkbox("Show", &config.showVillagerNames);
				ImGui::Checkbox("Show States", &config.debugVillagerStates);
				ImGui::Checkbox("Debug", &config.debugVillagerNames);

				ImGui::EndMenu();
			}

			if (ImGui::BeginMenu("View"))
			{
				ImGui::Checkbox("Game Detail Overlay", &config.viewDetailOverlay);
				ImGui::Checkbox("Sky", &config.drawSky);
				ImGui::Checkbox("Water", &config.drawWater);
				ImGui::Checkbox("Island", &config.drawIsland);
				ImGui::Checkbox("Entities", &config.drawEntities);
				ImGui::Checkbox("Sprites", &config.drawSprites);
				ImGui::Checkbox("Bounding Boxes", &config.drawBoundingBoxes);
				ImGui::Checkbox("Footpaths", &config.drawFootpaths);
				ImGui::Checkbox("Streams", &config.drawStreams);

				ImGui::EndMenu();
			}

			if (ImGui::BeginMenu("Field of View"))
			{
				auto& camera = Locator::camera::value();
				float fieldOfView = glm::degrees(camera.GetHorizontalFieldOfView());
				auto aspect = Locator::windowing::has_value() ? Locator::windowing::value().GetAspectRatio() : 1.0f;
				ImGui::Text("Aspect Ratio %.3f", aspect);
				if (ImGui::MenuItem("Reset"))
				{
					camera.SetProjectionMatrixPerspective(config.cameraXFov, aspect, config.cameraNearClip,
					                                      config.cameraFarClip);
				}

				if (ImGui::SliderFloat("Field of View", &fieldOfView, 30.0f, 179.0f, "%.1f"))
				{
					camera.SetProjectionMatrixPerspective(fieldOfView, aspect, config.cameraNearClip, config.cameraFarClip);
				}

				ImGui::EndMenu();
			}

			if (ImGui::BeginMenu("Game Speed"))
			{
				float multiplier = game.GetGameSpeed();
				ImGui::Text("Scaled game duration: %.3fms (%.3f Hz)", multiplier * Game::k_TurnDuration.count(),
				            1000.0f / (multiplier * Game::k_TurnDuration.count()));
				if (ImGui::MenuItem("Slow"))
				{
					game.SetGameSpeed(Game::k_TurnDurationMultiplierSlow);
				}
				if (ImGui::MenuItem("Normal"))
				{
					game.SetGameSpeed(Game::k_TurnDurationMultiplierNormal);
				}
				if (ImGui::MenuItem("Fast"))
				{
					game.SetGameSpeed(Game::k_TurnDurationMultiplierFast);
				}
				if (ImGui::SliderFloat("Multiplier", &multiplier, 1.0f / 10.0f, 10.0f, "%.3f", ImGuiSliderFlags_Logarithmic))
				{
					game.SetGameSpeed(multiplier);
				}

				ImGui::EndMenu();
			}

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Terrain"))
		{
			auto& terrain=Locator::config::value();
			static std::string terrainStatus;
			bool changed=false;
			ImGui::TextUnformatted("Landscape surface controls (live)");
			changed |= ImGui::SliderFloat("Texture repeats per block", &terrain.pwTerrainTextureScale,0.25f,16.0f,"%.2fx",ImGuiSliderFlags_Logarithmic);
			ImGui::TextWrapped("Higher = smaller texture tiles and more detail per world unit. 1x = original scale.");
			changed |= ImGui::SliderFloat("Bump repeats", &terrain.pwTerrainBumpScale,0.25f,16.0f,"%.2fx",ImGuiSliderFlags_Logarithmic);
			changed |= ImGui::SliderFloat("Fine detail repeats", &terrain.pwTerrainDetailScale,1.0f,64.0f,"%.1fx",ImGuiSliderFlags_Logarithmic);
			changed |= ImGui::SliderFloat("Bump strength", &terrain.pwTerrainBumpAmount,0.0f,1.0f,"%.2f");
			changed |= ImGui::SliderFloat("Fine detail strength", &terrain.pwTerrainDetailAmount,0.0f,1.0f,"%.2f");
			changed |= ImGui::SliderFloat("Normal smoothing", &terrain.pwTerrainNormalSmooth,0.0f,1.0f,"%.2f");
			changed |= ImGui::SliderFloat("Terrain lighting", &terrain.pwTerrainLight,0.0f,1.0f,"%.2f");
			changed |= ImGui::SliderFloat("Terrain softness", &terrain.pwTerrainSoftness,0.0f,1.0f,"%.2f");
			if(ImGui::Button("Reset terrain tiling"))
			{
				terrain.pwTerrainTextureScale=1.0f;terrain.pwTerrainBumpScale=1.0f;
				terrain.pwTerrainDetailScale=10.0f;terrain.pwTerrainBumpAmount=1.0f;terrain.pwTerrainDetailAmount=1.0f;changed=true;
			}
			if(changed){terrain.pwVisualPreset=8;terrainStatus="Custom (unsaved)";}
			if(ImGui::Button("Save as Custom"))
			{
				if(pw::SaveVisualSettings(terrain,pw::VisualSettingsPath(),terrainStatus))
				{terrain.pwVisualPreset=8;terrainStatus="Custom saved";}
			}
			if(!terrainStatus.empty()) ImGui::TextWrapped("%s",terrainStatus.c_str());
			if(Locator::terrainSystem::has_value()&&Locator::terrainSystem::value().PWLayerCount())
				ImGui::Text("Active terrain array: %u px per layer",Locator::terrainSystem::value().GetAlbedoArray().resolution.x);
			ImGui::TextWrapped("Global surface settings only; no terrain geometry or gameplay changes. Edit individual images under Assets > Asset Textures > Active terrain layers.");
			ImGui::EndMenu();
		}

        if(ImGui::BeginMenu("Procedural Vegetation")) {
            static std::string status;
            auto* rule=Locator::terrainSystem::has_value()?Locator::terrainSystem::value().PWVegetation():nullptr;
            if(!rule)ImGui::TextUnformatted("Load an editable island first.");
            else {
                auto& island=Locator::terrainSystem::value();
                ImGui::Checkbox("Enable ground cover",&rule->enabled);
                static std::string presetName;
                static std::filesystem::path presetIsland;
                static std::vector<std::string> presetList;
                const auto presetDir=island.PWVegetationPresetDirectory();
                if(presetIsland!=presetDir){presetIsland=presetDir;presetList=pw::ListVegetationPresets(presetDir);presetName.clear();}
                ImGui::TextWrapped("Custom: %s",rule->presetName.empty()?"Unsaved":rule->presetName.c_str());
                if(ImGui::BeginMenu("Custom presets")){
                    ImGui::InputText("Preset name",&presetName);
                    if(ImGui::Button("Save as new custom")){
                        if(pw::SaveNamedVegetation(presetDir,presetName,*rule,false,status)){
                            presetList=pw::ListVegetationPresets(presetDir);status="Custom preset saved";
                        }
                    }
                    if(ImGui::Button("Update named preset")){
                        if(pw::SaveNamedVegetation(presetDir,presetName,*rule,true,status)){
                            presetList=pw::ListVegetationPresets(presetDir);status="Custom preset updated";
                        }
                    }
                    if(ImGui::Button("Refresh saved list"))presetList=pw::ListVegetationPresets(presetDir);
                    for(const auto& name:presetList){
                        if(ImGui::MenuItem(name.c_str())){
                            if(pw::LoadNamedVegetation(presetDir,name,*rule,status)){presetName=name;status="Loaded custom: "+name;}
                        }
                    }
                    ImGui::EndMenu();
                }
                if(ImGui::Button("Restore saved island vegetation")){
                    if(island.PWReloadVegetation(status))status="Restored saved island vegetation";
                }
                ImGui::Combo("Primary mesh",&rule->mesh,pw::kVegetationNames.data(),int(pw::kVegetationNames.size()));
                if(pw::IsLocalVegetation(rule->mesh)&&ImGui::BeginMenu("Mix three varieties")){
                    int a=rule->mixMesh2-8,b=rule->mixMesh3-8;
                    if(ImGui::Combo("Variety 2",&a,pw::kVegetationNames.data()+8,8))rule->mixMesh2=a+8;
                    if(ImGui::Combo("Variety 3",&b,pw::kVegetationNames.data()+8,8))rule->mixMesh3=b+8;
                    ImGui::SliderFloat("Variety 2 relative weight",&rule->mixWeight2,0,1,"%.2f");
                    ImGui::SliderFloat("Variety 3 relative weight",&rule->mixWeight3,0,1,"%.2f");
                    const float total=1+rule->mixWeight2+rule->mixWeight3;
                    ImGui::Text("Mix: %.0f%% / %.0f%% / %.0f%%",100/total,100*rule->mixWeight2/total,100*rule->mixWeight3/total);
                    if(ImGui::Button("Natural grass mix")){rule->mixMesh2=9;rule->mixMesh3=10;rule->mixWeight2=0.45f;rule->mixWeight3=0.15f;}
                    ImGui::TextWrapped("The three varieties share one density and instance budget. Zero weight disables a variety.");
                    ImGui::EndMenu();
                }
                if(ImGui::BeginMenu("Patchy edge bleed")){
                    ImGui::SliderFloat("Bleed margin (world units)",&rule->bleedMargin,0,12,"%.1f");
                    ImGui::SliderFloat("Bleed density",&rule->bleedStrength,0,0.5f,"%.2f");
                    ImGui::SliderFloat("Bleed patch size",&rule->bleedPatchSize,0.5f,15,"%.1f");
                    ImGui::TextWrapped("Only selected neighbouring layers can receive sporadic tufts near a grass boundary. Zero margin disables bleed.");
                    if(ImGui::Button("Clear bleed layers"))rule->bleedLayers.fill(false);
                    for(unsigned i=0;i<std::min(256u,island.PWLayerCount());++i){
                        ImGui::PushID(int(i));char label[40];std::snprintf(label,sizeof(label),"Bleed onto layer %u",i);
                        ImGui::Checkbox(label,&rule->bleedLayers[i]);ImGui::PopID();
                    }
                    ImGui::EndMenu();
                }
                int cap=static_cast<int>(rule->instanceLimit);
                if(ImGui::SliderInt("Maximum 3D instances (cap)",&cap,4096,131072,"%d",ImGuiSliderFlags_Logarithmic))rule->instanceLimit=static_cast<unsigned>(cap);
                ImGui::SliderFloat("Tufts per square world unit",&rule->density,0,32,"%.2f");
                if(ImGui::Button("Dense meadow preset")){rule->density=16;rule->width=1.35f;rule->range=100;rule->minSlope=0;rule->clumpStrength=0.65f;rule->clumpSize=7;rule->groundTint=0.85f;}
                ImGui::SliderFloat("Clump strength",&rule->clumpStrength,0,1,"%.2f");
                ImGui::SliderFloat("Clump size",&rule->clumpSize,1,40,"%.1f");
                ImGui::SliderFloat("Terrain colour match",&rule->groundTint,0,1,"%.2f");
                ImGui::SliderFloat("Width multiplier",&rule->width,0.25f,2.5f,"%.2fx");
                auto& vegetationConfig=Locator::config::value();
                if(ImGui::Button("Reload local assets"))++vegetationConfig.pwVegetationReload;
                if(pw::IsLocalVegetation(rule->mesh)) {
                    ImGui::TextWrapped("Local OBJ + PNG: texture-overrides/vegetation/%s",pw::LocalVegetationFile(rule->mesh));
                }
                ImGui::Text("Rendered instances: %u / %u",vegetationConfig.pwVegetationInstances,vegetationConfig.pwVegetationBudget);
                ImGui::Text("Furthest 3D tuft: %.1f world units",vegetationConfig.pwVegetationFarthest);
                ImGui::Text("Scatter CPU: %.2f ms (%s)",vegetationConfig.pwVegetationScatterMs,vegetationConfig.pwVegetationCacheHit?"cached":"rebuild");
                if(!vegetationConfig.pwVegetationStatus.empty())ImGui::TextWrapped("%s",vegetationConfig.pwVegetationStatus.c_str());
                ImGui::SliderFloat("Minimum texture coverage",&rule->minCoverage,0.1f,1,"%.2f");
                ImGui::SliderFloat("Minimum slope",&rule->minSlope,0,60,"%.0f deg");
                ImGui::SliderFloat("Maximum slope",&rule->maxSlope,1,65,"%.0f deg");
                rule->minSlope=std::min(rule->minSlope,rule->maxSlope-0.1f);
                ImGui::SliderFloat("Minimum altitude",&rule->minAltitude,0,171);
                ImGui::SliderFloat("Maximum altitude",&rule->maxAltitude,0,171);
                rule->minAltitude=std::min(rule->minAltitude,rule->maxAltitude);
                ImGui::SliderFloat("Min plant height",&rule->minHeight,0.05f,5,"%.2f");
                ImGui::SliderFloat("Max plant height",&rule->maxHeight,0.05f,5,"%.2f");
                rule->minHeight=std::min(rule->minHeight,rule->maxHeight);
                ImGui::SliderFloat("Terrain alignment",&rule->alignment,0,1);
                ImGui::SliderFloat("Wind",&rule->wind,0,0.5f);
                ImGui::SliderFloat("3D grass distance",&rule->range,30,240);
                ImGui::SliderFloat("Distant terrain grass detail",&rule->surfaceDetail,0,1,"%.2f");
                if(ImGui::Button("Balanced grass LOD")){
                    rule->range=65;rule->instanceLimit=16384;rule->surfaceDetail=0.85f;
                }
                ImGui::TextWrapped("The instance cap is a ceiling, not draw distance. Terrain detail extends beyond 3D grass without more meshes.");
                ImGui::TextWrapped("Only tick grass-compatible layer IDs from Assets > Asset Textures > Active terrain layers. No layers are selected automatically.");
                if(ImGui::BeginMenu("Allowed terrain texture layers")) {
                    if(ImGui::Button("Clear all"))rule->layers.fill(false);
                    for(unsigned i=0;i<std::min(256u,island.PWLayerCount());++i){
                        char label[40];std::snprintf(label,sizeof(label),"Layer %u (0x%02X)",i,i);
                        ImGui::Checkbox(label,&rule->layers[i]);
                    }
                    ImGui::EndMenu();
                }
                if(ImGui::Button("Save island vegetation")) {
                    if(island.PWSaveVegetation(status))status="Saved for this island (startup and restore)";
                }
                if(ImGui::Button("Reset vegetation")){*rule={};status="Reset (unsaved)";}
                if(!status.empty())ImGui::TextWrapped("%s",status.c_str());
                ImGui::TextWrapped("Mixed local assets share one near-camera density budget. Patchy bleed respects selected destination layers. Terrain colour matching for grass/weed. Flowers retain their colour. Original hides procedural cover. Water/coasts excluded; path overlays not yet masked.");
            }
            ImGui::EndMenu();
        }
		if (ImGui::BeginMenu("Graphics"))
		{
			auto& graphics = Locator::config::value();
			auto preset=[&](bool aa,float ao,float soft,float haze,float grade,float glow,float terrain,bool wide){
				graphics.pwPostAA=aa; graphics.pwContactAO=ao; graphics.pwSoftLighting=soft;
				graphics.pwHaze=haze; graphics.pwHazeDistance=320.0f; graphics.pwColorGrade=grade;
				graphics.pwGlow=glow; graphics.pwTerrainSoftness=terrain; graphics.pwWideAO=wide;
				graphics.pwHDR=aa&&ao>0; graphics.pwExposure=0; graphics.pwSurfaceRelief=aa?(wide?0.85f:0.55f):0;
				graphics.pwTerrainLight=aa?(wide?0.85f:0.55f):0; graphics.pwCoastalAOProtection=true;
				graphics.pwContrast=aa?(wide?0.30f:0.18f):0;
				graphics.pwShadowQuality=ao>0?(wide?2:1):0;
                if(!aa||ao<=0){graphics.pwShoreFoam=false;graphics.pwWeatherEnabled=false;}
				graphics.pwShadowStrength=wide?0.72f:0.62f;
				graphics.pwShadowRange=wide?280.0f:220.0f;
				graphics.pwShadowSoftness=1.35f; graphics.pwShadowBiasScale=1.0f;
				graphics.pwTerrainCastsShadows=false; graphics.pwShadowDebug=false;
				graphics.pwPBR=aa&&ao>0; graphics.pwPBRStrength=wide?0.8f:0.65f; graphics.pwPBRSpecular=0.65f;
				graphics.pwTerrainNormalSmooth=aa?1.0f:0.0f; graphics.pwSaturation=aa?0.08f:0.0f;
				// Terrain art scale is independent of quality presets; keep current tiling.
				graphics.pwTemperature=0.0f; graphics.pwVignette=aa?0.06f:0.0f;
				graphics.pwDistanceDOF=ao>0?(wide?0.35f:0.25f):0.0f; graphics.pwDOFStart=220.0f; graphics.pwDOFRange=650.0f;
			};
			static std::string visualStatus;
			const char* presets[]={"Classic","Performance","Balanced","Atmospheric","High","Ultra","Vibrant","Cinematic","Custom"};
			if(ImGui::Combo("Visual preset",&graphics.pwVisualPreset,presets,9))
			{
				visualStatus.clear();
				switch(graphics.pwVisualPreset)
				{
				case 0:preset(false,0,0,0,0,0,0,false);break;
				case 1:preset(true,0,0.65f,0,0.25f,0,0.35f,false);break;
				case 2:preset(true,0.45f,0.75f,0.38f,0.35f,0.12f,0.45f,false);break;
				case 3:preset(true,0.70f,0.88f,0.60f,0.60f,0.28f,0.65f,true);break;
				case 4:preset(true,0.50f,0.75f,0.40f,0.35f,0.15f,0.45f,true);
					graphics.pwShadowQuality=3;graphics.pwShadowRange=200;graphics.pwContrast=0.30f;break;
				case 5:preset(true,0.65f,0.82f,0.45f,0.45f,0.22f,0.50f,true);
					graphics.pwShadowQuality=4;graphics.pwShadowRange=240;graphics.pwContrast=0.33f;break;
				case 6:preset(true,0.50f,0.72f,0.28f,0.30f,0.20f,0.40f,true);
					graphics.pwShadowQuality=3;graphics.pwSaturation=0.28f;graphics.pwTemperature=0.10f;graphics.pwContrast=0.35f;break;
				case 7:preset(true,0.65f,0.80f,0.62f,0.55f,0.30f,0.55f,true);
					graphics.pwShadowQuality=3;graphics.pwContrast=0.40f;graphics.pwTemperature=0.18f;graphics.pwVignette=0.28f;break;
				case 8:
					if(pw::LoadVisualSettings(graphics,pw::VisualSettingsPath(),visualStatus)) visualStatus="Custom preset loaded";
					break;
				}
			}
			if(ImGui::Button("Save as Custom"))
			{
				if(pw::SaveVisualSettings(graphics,pw::VisualSettingsPath(),visualStatus))
				{graphics.pwVisualPreset=8;visualStatus="Custom saved; restored on next launch";}
			}
			ImGui::SameLine();
			if(ImGui::Button("Load Custom"))
			{
				if(pw::LoadVisualSettings(graphics,pw::VisualSettingsPath(),visualStatus))
				{graphics.pwVisualPreset=8;visualStatus="Custom preset loaded";}
			}
			if(!visualStatus.empty()) ImGui::TextWrapped("%s",visualStatus.c_str());
			bool edited=false;
			ImGui::Separator();
			edited |= ImGui::Checkbox("Edge anti-aliasing", &graphics.pwPostAA);
            if(graphics.pwPostAA){
                edited |= ImGui::Checkbox("Final scene geometry AA",&graphics.pwFinalSceneAA);
                if(graphics.pwFinalSceneAA){
                    edited |= ImGui::SliderFloat("Geometry edge strength",&graphics.pwFinalAAStrength,0,1,"%.2f");
                    ImGui::Checkbox("Show AA edge detection",&graphics.pwAAEdgeDebug);
                }
                const char* activeAA[]={"Off / original","Legacy FXAA (early)","Final scene AA (after lighting)","Requested but unavailable"};
                ImGui::TextWrapped("Active AA: %s",activeAA[std::clamp(graphics.pwAAActiveMode,0,3)]);
                ImGui::TextWrapped("Edge diagnostic: red = staircase corners, green = directional/subpixel correction. Black = below contrast threshold. Applies before UI and capture. Disable final AA for legacy comparison.");
            }
			edited |= ImGui::SliderFloat("Contact ambient occlusion", &graphics.pwContactAO, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::Checkbox("Wide AO (extra depth samples)", &graphics.pwWideAO);
			edited |= ImGui::SliderFloat("Soft material lighting", &graphics.pwSoftLighting, 0.0f, 1.0f, "%.2f");
            edited |= ImGui::Checkbox("Seat placed trees on terrain",&graphics.pwGroundTrees);
            edited |= ImGui::Checkbox("Clean foliage cutout",&graphics.pwCleanFoliage);
            if(graphics.pwCleanFoliage){
                edited |= ImGui::SliderFloat("Foliage alpha cutoff",&graphics.pwFoliageCutoff,0.2f,0.75f,"%.2f");
                edited |= ImGui::SliderFloat("Foliage edge softness",&graphics.pwFoliageEdgeSoftness,0,1,"%.2f");
                ImGui::Checkbox("Show foliage coverage diagnostic",&graphics.pwFoliageCoverageDebug);
                ImGui::TextWrapped("Softness 1 uses native texture alpha; 0 restores hard cutouts. Diagnostic: green interiors, magenta edges. Shadow cutouts remain crisp.");
            }
			edited |= ImGui::SliderFloat("Terrain softness", &graphics.pwTerrainSoftness, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Terrain normal smoothing", &graphics.pwTerrainNormalSmooth, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Distance depth of field", &graphics.pwDistanceDOF, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("DOF start distance", &graphics.pwDOFStart, 50.0f, 1500.0f, "%.0f");
			edited |= ImGui::SliderFloat("DOF fade distance", &graphics.pwDOFRange, 100.0f, 2000.0f, "%.0f");
			edited |= ImGui::SliderFloat("Distance haze", &graphics.pwHaze, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Haze distance", &graphics.pwHazeDistance, 50.0f, 2000.0f, "%.0f");
			edited |= ImGui::SliderFloat("Natural colour grade", &graphics.pwColorGrade, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Highlight glow", &graphics.pwGlow, 0.0f, 1.0f, "%.2f");
			ImGui::Separator();
			edited |= ImGui::Checkbox("HDR scene + tone mapping", &graphics.pwHDR);
			edited |= ImGui::SliderFloat("HDR exposure (EV)", &graphics.pwExposure, -2.0f, 2.0f, "%.2f");
			edited |= ImGui::SliderFloat("Contrast", &graphics.pwContrast, -1.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Saturation", &graphics.pwSaturation, -1.0f, 0.6f, "%.2f");
			edited |= ImGui::SliderFloat("Colour temperature", &graphics.pwTemperature, -1.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Vignette", &graphics.pwVignette, 0.0f, 1.0f, "%.2f");
			ImGui::Separator();
			const char* shadowOptions[]={"Off","Low (512)","Medium (1024)","High (2048, smooth)","Ultra (4096, smooth)"};
			edited |= ImGui::Combo("Sun shadows", &graphics.pwShadowQuality, shadowOptions, 5);
			edited |= ImGui::Checkbox("Terrain casts shadows (experimental)", &graphics.pwTerrainCastsShadows);
			edited |= ImGui::Checkbox("Show shadow mask (diagnostic)", &graphics.pwShadowDebug);
			edited |= ImGui::SliderFloat("Shadow strength", &graphics.pwShadowStrength, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Shadow range", &graphics.pwShadowRange, 80.0f, 480.0f, "%.0f");
			edited |= ImGui::SliderFloat("Shadow softness (Gaussian PCF)", &graphics.pwShadowSoftness, 0.5f, 3.0f, "%.2f");
			edited |= ImGui::SliderFloat("Shadow bias", &graphics.pwShadowBiasScale, 0.5f, 4.0f, "%.2f");
			ImGui::TextWrapped("Trees, buildings and rocks cast onto terrain. Terrain casting is optional until steep-slope artefacts are validated. Low and Classic disable shadows.");
			edited |= ImGui::SliderFloat("Automatic surface relief", &graphics.pwSurfaceRelief, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::Checkbox("PBR material lighting", &graphics.pwPBR);
			edited |= ImGui::SliderFloat("PBR blend", &graphics.pwPBRStrength, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Material specular", &graphics.pwPBRSpecular, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::SliderFloat("Terrain directional lighting", &graphics.pwTerrainLight, 0.0f, 1.0f, "%.2f");
			edited |= ImGui::Checkbox("Protect shoreline from AO", &graphics.pwCoastalAOProtection);
            if(ImGui::BeginMenu("Dynamic weather")){
                edited |= ImGui::Checkbox("Enable dynamic weather",&graphics.pwWeatherEnabled);
                edited |= ImGui::Checkbox("Automatic weather cycle",&graphics.pwWeatherAutomatic);
                edited |= ImGui::Combo("Weather preset / starting state",&graphics.pwWeatherPreset,pw::kWeatherNames.data(),int(pw::kWeatherNames.size()));
                edited |= ImGui::SliderFloat("Transition seconds",&graphics.pwWeatherTransition,1,120,"%.1f");
                edited |= ImGui::SliderFloat("Automatic hold seconds",&graphics.pwWeatherInterval,15,600,"%.0f");
                edited |= ImGui::SliderInt("Weather seed",&graphics.pwWeatherSeed,0,65535);
                if(ImGui::Button("Apply target immediately"))++graphics.pwWeatherApplyNow;
                edited |= ImGui::SliderFloat("Cloud opacity",&graphics.pwCloudOpacity,0,1,"%.2f");
                edited |= ImGui::SliderFloat("Cloud altitude",&graphics.pwCloudAltitude,80,800,"%.0f");
                edited |= ImGui::SliderFloat("Cloud scale",&graphics.pwCloudScale,200,2400,"%.0f");
                edited |= ImGui::SliderFloat("Cloud movement",&graphics.pwCloudSpeed,0,4,"%.2f");
                edited |= ImGui::SliderFloat("Wind direction",&graphics.pwWeatherWindAngle,0,360,"%.0f deg");
                ImGui::Text("Target: %s",pw::kWeatherNames[std::clamp(graphics.pwWeatherCurrentTarget,0,5)]);
                ImGui::Text("Clouds %.0f%% | wind %.0f%% | rain state %.0f%%",graphics.pwWeatherCoverage*100,graphics.pwWeatherWind*100,graphics.pwWeatherRain*100);
                ImGui::TextWrapped("%s",graphics.pwWeatherCloudReady?"Procedural cloud field ready":"Cloud field not loaded");
                edited |= ImGui::SliderFloat("Low fog height",&graphics.pwFogHeight,5,150,"%.0f");
                edited |= ImGui::SliderFloat("Low fog density",&graphics.pwFogDensity,0,1,"%.2f");
                edited |= ImGui::SliderFloat("Fog visibility distance",&graphics.pwFogDistance,40,600,"%.0f");
                edited |= ImGui::Checkbox("Visible rain",&graphics.pwRainStreaks);
                edited |= ImGui::SliderFloat("Rain density (up to 2x)",&graphics.pwRainDensity,0,2,"%.2f");
                edited |= ImGui::Checkbox("Terrain impact sprites",&graphics.pwRainSplashes);
                edited |= ImGui::SliderFloat("Splash density",&graphics.pwSplashDensity,0,1,"%.2f");
                edited |= ImGui::SliderFloat("Splash radius",&graphics.pwSplashRadius,15,90,"%.0f");
                ImGui::Text("Rain budget estimate: %u / %u | splashes: %u / %u",graphics.pwRainStreakCount,pw::kRainStreakCap,graphics.pwRainSplashCount,pw::kRainSplashCap);
                edited |= ImGui::Checkbox("Surface wetness",&graphics.pwWetSurfaces);
                edited |= ImGui::SliderFloat("Wetness strength",&graphics.pwWetnessStrength,0,1,"%.2f");
                ImGui::Text("Current wetness: %.0f%%",graphics.pwSurfaceWetness*100);
                edited |= ImGui::Checkbox("Moving cloud shadows",&graphics.pwCloudShadows);
                edited |= ImGui::SliderFloat("Cloud shadow strength",&graphics.pwCloudShadowStrength,0,1,"%.2f");
                edited |= ImGui::Checkbox("Storm lightning",&graphics.pwLightning);
                edited |= ImGui::SliderFloat("Lightning intensity",&graphics.pwLightningStrength,0,1,"%.2f");
                edited |= ImGui::Checkbox("Delayed thunder",&graphics.pwThunder);
                edited |= ImGui::SliderFloat("Thunder volume",&graphics.pwThunderVolume,0,1,"%.2f");
                if(ImGui::Button("Test lightning and thunder"))++graphics.pwTestLightning;
                ImGui::TextWrapped("World-space rain, actual terrain impacts, gradual wetness, projected moving cloud shadows. Save as Custom to retain.");
                ImGui::EndMenu();
            }
            if(ImGui::BeginMenu("Water / shoreline foam")){
                edited |= ImGui::Checkbox("Enable shoreline foam",&graphics.pwShoreFoam);
                edited |= ImGui::SliderFloat("Foam intensity",&graphics.pwFoamIntensity,0,1,"%.2f");
                edited |= ImGui::SliderFloat("Foam width (world units)",&graphics.pwFoamWidth,3,16,"%.1f");
                edited |= ImGui::SliderFloat("Animation speed",&graphics.pwFoamSpeed,0,2,"%.2f");
                edited |= ImGui::SliderFloat("Edge breakup",&graphics.pwFoamBreakup,0,1,"%.2f");
                edited |= ImGui::SliderFloat("Wave wash / sea foam",&graphics.pwFoamWash,0,1,"%.2f");
                edited |= ImGui::Checkbox("Textured foam (Crest)",&graphics.pwFoamTextured);
                edited |= ImGui::SliderFloat("Texture repeat size",&graphics.pwFoamTextureScale,3,40,"%.1f");
                edited |= ImGui::SliderFloat("Shore-directed flow",&graphics.pwFoamFlow,0,2,"%.2f");
                edited |= ImGui::Checkbox("Use custom foam.png if present",&graphics.pwFoamUseOverride);
                if(ImGui::Button("Reload foam texture"))++graphics.pwFoamReload;
                static std::string foamPath,foamStatus;
                ImGui::InputText("Replacement PNG path",&foamPath);
                if(ImGui::Button("Import / replace custom foam PNG")){
                    try {
                        pw::Image image;std::string error;
                        const auto root=pw::Root();
                        if(root.empty())throw std::runtime_error("No configured texture override directory");
                        if(!pw::ReadPNG(foamPath,image,error,2048)||image.width!=image.height)
                            throw std::runtime_error(error.empty()?"Choose a square PNG (up to 2048)":error);
                        const auto target=root/"water"/"foam.png";
                        std::filesystem::create_directories(target.parent_path());
                        auto temp=target;temp+=".tmp";
                        if(std::filesystem::path(foamPath)!=target){
                            std::filesystem::copy_file(foamPath,temp,std::filesystem::copy_options::overwrite_existing);
                            std::filesystem::rename(temp,target);
                        }
                        graphics.pwFoamUseOverride=true;++graphics.pwFoamReload;edited=true;foamStatus="Custom foam imported";
                    }catch(const std::exception& e){foamStatus=e.what();}
                }
                if(!foamStatus.empty())ImGui::TextWrapped("%s",foamStatus.c_str());
                ImGui::TextWrapped("%s",graphics.pwFoamTextureStatus.c_str());
                ImGui::TextWrapped("Crest foam texture (MIT); procedural fallback. Custom file: texture-overrides/water/foam.png. No extra geometry or passes. Save as Custom to retain settings.");
                ImGui::EndMenu();
            }
			ImGui::TextWrapped("HDR uses a floating-point scene target where supported. Surface relief is estimated from colour, not a true normal map. AO/haze require sampleable depth.");
			if(edited){graphics.pwVisualPreset=8;visualStatus="Custom (unsaved) — use Save as Custom";}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Capture"))
		{
            auto& capture=game.Capture();
            ImGui::InputText("Capture folder",&capture.folder);
            ImGui::Checkbox("Hide hand in photos and cinematics",&capture.hideHand);
            if(ImGui::Button("Take photo (F12)"))game.CapturePhoto();
            if(ImGui::Button("Enter photo mode (F10)"))capture.photo=true;
            ImGui::TextWrapped("Photo mode hides editor UI. F12 captures PNG; F10 or Esc exits.");
            if(ImGui::BeginMenu("Cinematic camera / video")){
                if(capture.encoding)ImGui::TextUnformatted("Encoding video...");
                ImGui::SliderFloat("Seconds per segment",&capture.segment,0.5f,60,"%.1f");
                ImGui::SliderInt("Video FPS",&capture.fps,24,60);
                ImGui::Checkbox("Smooth spline",&capture.smooth);
                auto& cam=Locator::camera::value();
                if(capture.keys.size()<64&&ImGui::Button("Add current camera waypoint")){
                    const auto p=cam.GetOrigin(),q=cam.GetFocus();
                    capture.keys.push_back({{p.x,p.y,p.z},{q.x,q.y,q.z}});
                }
                ImGui::Text("%zu waypoints | %.1f seconds",capture.keys.size(),capture.keys.empty()?0.0f:(capture.keys.size()-1)*capture.segment);
                for(size_t i=0;i<capture.keys.size();++i){
                    ImGui::PushID(int(i));
                    const auto title="Waypoint "+std::to_string(i+1);
                    bool remove=false;
                    if(ImGui::TreeNode(title.c_str())){
                        auto& k=capture.keys[i];
                        ImGui::DragFloat3("Position XYZ",k.eye.data(),0.5f);
                        ImGui::DragFloat3("Look at XYZ",k.focus.data(),0.5f);
                        if(ImGui::Button("Replace with current view")){const auto p=cam.GetOrigin(),q=cam.GetFocus();k={{p.x,p.y,p.z},{q.x,q.y,q.z}};}
                        if(ImGui::Button("Jump to waypoint")&&pw::ValidCaptureKey(k))cam.SetOrigin({k.eye[0],k.eye[1],k.eye[2]}).SetFocus({k.focus[0],k.focus[1],k.focus[2]});
                        if(i>0&&ImGui::Button("Move earlier"))std::swap(capture.keys[i],capture.keys[i-1]);
                        if(ImGui::Button("Remove waypoint"))remove=true;
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                    if(remove){capture.keys.erase(capture.keys.begin()+i);break;}
                }
                ImGui::InputText("Camera path file",&capture.pathFilename);
                auto path=std::filesystem::path(capture.pathFilename);
                if(path.is_relative())path=std::filesystem::path(capture.folder)/path;
                if(ImGui::Button("Save camera path"))pw::SaveCapturePath(path,capture.keys,capture.segment,capture.fps,capture.smooth,capture.status);
                if(ImGui::Button("Load camera path"))pw::LoadCapturePath(path,capture.keys,capture.segment,capture.fps,capture.smooth,capture.status);
                if(ImGui::Button("Preview path"))game.StartCameraPath(false);
                if(ImGui::Button("Record path to video"))game.StartCameraPath(true);
                ImGui::TextWrapped("MP4 recording uses temporary frames. Only a verified complete MP4 triggers automatic cleanup. Silent video; keep window size unchanged. Ubuntu requires FFmpeg.");
                if(ImGui::Button("Check video encoder")&&game.CheckCaptureEncoder())capture.status="Video encoder ready";
                if(ImGui::BeginMenu("Recover previous image sequence")){
                    ImGui::InputText("Existing take folder",&capture.recoverFolder);
                    ImGui::SliderInt("Original recording FPS",&capture.recoverFps,24,60);
                    if(ImGui::Button("Convert to MP4 and remove verified frames"))
                        game.EncodeCaptureFolder(capture.recoverFolder,capture.recoverFps);
                    ImGui::TextWrapped("Only the numbered frame PNGs in this folder are removed after verification. Photos and camera paths are preserved.");
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            if(!capture.status.empty())ImGui::TextWrapped("%s",capture.status.c_str());
			ImGui::EndMenu();
		}

		if (const auto* request = std::getenv("PW_UPDATE_REQUEST"); request != nullptr)
		{
			if (ImGui::BeginMenu("Updates"))
			{
				const auto* build = std::getenv("PW_BUILD_LABEL");
				ImGui::Text("Installed build: %s", build != nullptr ? build : "unknown");
				const char* action = nullptr;
				if (ImGui::MenuItem("Check and install updates (restart)"))
					action = "update";
				if (ImGui::MenuItem("Restore previous build (restart)"))
					action = "rollback";
				ImGui::EndMenu();
				if (action != nullptr)
				{
					std::ofstream out(request, std::ios::trunc);
					out << action << '\n';
					out.close();
					if (out)
					{
						ImGui::EndMainMenuBar();
						return true;
					}
				}
			}
		}

		auto& comparison=Locator::config::value().pwOriginalComparison;
		if(ImGui::SmallButton(comparison?"Show Remastered":"Show Original")) comparison=!comparison;
		if(ImGui::IsItemHovered()) ImGui::SetTooltip("Toggle original assets and legacy lighting for matched screenshots. Your edits and settings are preserved.");
		if(comparison) {ImGui::SameLine();ImGui::TextUnformatted("[Original view]");}
		if (ImGui::MenuItem("Quit", "Esc") &&
		    pw::ConfirmEditorQuit(reinterpret_cast<SDL_Window*>(Locator::windowing::value().GetHandle())))
		{
			ImGui::EndMainMenuBar();
			return true;
		}

		ImGui::SameLine(ImGui::GetWindowWidth() - 154.0f);
		ImGui::Text("%.2f FPS (%.2f ms)", ImGui::GetIO().Framerate, 1000.0f / ImGui::GetIO().Framerate);

		_menuBarSize = ImGui::GetWindowSize();

		ImGui::EndMainMenuBar();
	}
	return false;
}

void Gui::RenderArrow(const std::string& name, const ImVec2& pos, const ImVec2& size) const noexcept
{
	// clang-format off
	static const auto boxOverlayFlags =
		0u
		| ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_AlwaysAutoResize
		| ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoFocusOnAppearing
		| ImGuiWindowFlags_NoDecoration
		| ImGuiWindowFlags_NoInputs
	;
	// clang-format on
	ImGui::SetNextWindowPos(ImVec2(pos.x + size.x / 2, pos.y + size.y), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::SetNextWindowBgAlpha(0.0f);
	ImGui::SetNextWindowSize(size);
	if (ImGui::Begin((name + " Frame").c_str(), nullptr, boxOverlayFlags))
	{
		const auto strId = name + " Arrow";
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (!window->SkipItems)
		{
			const ImGuiID id = window->GetID(strId.c_str());
			const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + size.x, window->DC.CursorPos.y + size.y));
			if (ImGui::ItemAdd(bb, id))
			{
				// Render
				const ImU32 color = ImGui::GetColorU32(ImGuiCol_WindowBg, 0.35f);
				const ImVec2 tipDimensions(size.x / 2.0f, size.x / 3.0f * 2.0f);
				const float shaftCenterX = window->DC.CursorPos.x + size.x / 2.0f;
				const ImVec2 shaftSize(size.x / 5.0f, bb.Max.y - bb.Min.y - tipDimensions.y);
				const ImRect shaft(shaftCenterX - shaftSize.x, bb.Min.y, shaftCenterX + shaftSize.x, bb.Min.y + shaftSize.y);
				window->DrawList->AddRectFilled(shaft.Min, shaft.Max, color);
				ImGui::RenderArrowPointingAt(window->DrawList, ImVec2(bb.Max.x - size.x / 2.0f, bb.Max.y), tipDimensions,
				                             ImGuiDir_Down, color);
			}
		}
	}
	ImGui::End();
	ImGui::PopStyleVar(); // ImGuiStyleVar_WindowBorderSize
	ImGui::PopStyleVar(); // ImGuiStyleVar_WindowRounding
	ImGui::PopStyleVar(); // ImGuiStyleVar_WindowPadding
}

bool boxIntersect(const glm::vec4& box1, const glm::vec4& box2)
{
	// where z is width and y is height
	return box1.x - box2.x < box2.z && //
	       box2.x - box1.x < box1.z && //
	       box1.y - box2.y < box2.w && //
	       box2.y - box1.y < box1.w;
}

bool fitBox(float minY, const std::vector<glm::vec4>& coveredAreas, glm::vec4& box)
{
	// Where z is width and y is height
	bool restart = true;
	while (restart)
	{
		restart = false;
		for (const auto area : coveredAreas)
		{
			// If there is an overlap, try moving it up
			while (boxIntersect(area, box))
			{
				restart = true; // Restart because we now might intersect with earlier boxes
				box.y = area.y - 1.0f - box.w;
				if (box.y - box.w < minY)
				{
					return false;
				}
			}
			if (restart)
			{
				break;
			}
		}
	}
	return true;
}

std::optional<glm::uvec4> Gui::RenderVillagerName(const std::vector<glm::vec4>& coveredAreas, const std::string& name,
                                                  const std::string& text, const glm::vec4& color, const ImVec2& pos,
                                                  float arrowLength, std::function<void(void)> debugCallback) const noexcept
{
	// clang-format off
	const auto boxOverlayFlags =
		0u
		| ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_AlwaysAutoResize
		| ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoFocusOnAppearing
		| ImGuiWindowFlags_NoTitleBar
		| ImGuiWindowFlags_NoResize
		| (debugCallback ? ImGuiWindowFlags_AlwaysVerticalScrollbar : ImGuiWindowFlags_NoScrollbar)
		| ImGuiWindowFlags_NoCollapse
		| (debugCallback ? 0 : ImGuiWindowFlags_NoInputs)
	;
	// clang-format on

	const auto& style = ImGui::GetStyle();

	ImVec4 textColor;
	{
		glm::vec4 adjustedColor = color;
		if (adjustedColor.r < 0.04f && adjustedColor.g < 0.04f && adjustedColor.b < 0.04f)
		{
			adjustedColor = glm::vec4(1.0f, 1.0f, 1.0f, adjustedColor.a);
		}
		adjustedColor = glm::vec4((glm::vec3(adjustedColor) + glm::vec3(1.0f)) / 2.0f, 1.0f);
		textColor = ImVec4(adjustedColor.r, adjustedColor.g, adjustedColor.b, adjustedColor.a);
	}

	const std::string fullText = name + "\n" + text;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	glm::vec4 boxExtent;
	{
		const auto textSize = ImGui::CalcTextSize(fullText.c_str());
		ImVec2 boxSize(textSize.x + 2 * style.WindowPadding.x, textSize.y + 2 * style.WindowPadding.y);
		if (debugCallback)
		{
			boxSize.x += style.ScrollbarSize;
			boxSize.y += ImGui::CalcTextSize("Debug").y + 2 * style.FramePadding.y + style.ItemSpacing.y;
		}
		const float halfWidth = boxSize.x / 2.0f;
		const auto clampedX = std::clamp(pos.x, halfWidth, ImGui::GetIO().DisplaySize.x - halfWidth);
		const ImVec2 boxPos(clampedX + halfWidth, std::max(pos.y - arrowLength, .0f));
		boxExtent = glm::uvec4(boxPos.x, boxPos.y, boxSize.x, boxSize.y);
	}

	const float originalY = boxExtent.y;
	const bool fits = fitBox(_menuBarSize.y, coveredAreas, boxExtent);

	if (fits)
	{
		ImGui::SetNextWindowPos(ImVec2(boxExtent.x, boxExtent.y), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
		if (!debugCallback)
		{
			ImGui::SetNextWindowSize(ImVec2(boxExtent.z, boxExtent.w));
		}
		ImGui::SetNextWindowBgAlpha(0.35f);

		if (ImGui::Begin(("Villager overlay #" + name).c_str(), nullptr, boxOverlayFlags))
		{
			ImGui::TextColored(textColor, "%s", fullText.c_str());
			if (debugCallback)
			{
				if (ImGui::CollapsingHeader("Debug"))
				{
					debugCallback();
				}
			}
		}
		ImGui::End();
	}
	ImGui::PopStyleVar();

	if (!fits)
	{
		return std::nullopt;
	}

	if (originalY == boxExtent.y)
	{
		RenderArrow("Villager overlay arrow #" + name, ImVec2(pos.x, pos.y - arrowLength), ImVec2(15, arrowLength));
	}

	return std::make_optional<glm::uvec4>(boxExtent);
}

void Gui::ShowVillagerNames() noexcept
{
	using namespace ecs::components;
	using namespace ecs::systems;

	const auto& config = Locator::config::value();
	if (!config.showVillagerNames)
	{
		return;
	}

	const auto& displaySize = ImGui::GetIO().DisplaySize;

	uint32_t i = 0;
	const auto& camera = Locator::camera::value();
	const glm::vec4 viewport =
	    glm::vec4(ImGui::GetStyle().WindowPadding.x, 0, displaySize.x - ImGui::GetStyle().WindowPadding.x, displaySize.y);
	std::vector<glm::vec4> coveredAreas;
	coveredAreas.reserve(Locator::entitiesRegistry::value().Size<Villager>());
	Locator::entitiesRegistry::value().Each<const Transform, Villager, LivingAction>(
	    [this, &i, &coveredAreas, &camera, config, viewport] //
	    (const Transform& transform, Villager& villager, LivingAction& action) {
		    ++i;
		    const float height = 2.0f * transform.scale.y; // TODO(bwrsandman): get from bounding box max y
		    glm::vec3 screenPoint;
		    if (!camera.ProjectWorldToScreen(transform.position + glm::vec3(0.0f, height, 0.0f), viewport, screenPoint))
		    {
			    return;
		    }

		    // 3.5 was measured in vanilla but it is possible that it is configurable
		    float const maxDistance = 3.5f;
		    const glm::vec3 relativePosition = (camera.GetOrigin() - transform.position) / 100.0f;
		    if (glm::dot(relativePosition, relativePosition) > maxDistance * maxDistance)
		    {
			    return;
		    }

		    // TODO(bwrsandman): Get owner player and associated color
		    glm::vec4 color = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
		    // Female villagers have a lighter colour
		    if (villager.sex == Villager::Sex::FEMALE)
		    {
			    color += glm::vec4((glm::vec3(1.0f) - glm::vec3(color)) * glm::vec3(144.0f / 255.0f), color.a);
			    color = glm::saturate(color);
		    }

		    const std::string name = "Villager #" + std::to_string(i);
		    const std::string stateHelpText = "TODO: STATE HELP TEXT";
		    std::string details =
		        fmt::format("{}\nA:{} L:{}%, H:{}%", stateHelpText, villager.age, villager.health, villager.hunger);
		    const auto& actionSystem = Locator::livingActionSystem::value();
		    if (config.debugVillagerStates)
		    {
			    details +=
			        fmt::format("\n"
			                    "Top State:      {}\n"
			                    "Final State:    {}\n"
			                    "Previous State: {}\n"
			                    "Turns until next state change: {}\n"
			                    "Turns since last state change: {}",
			                    k_VillagerStateStrings.at(
			                        static_cast<size_t>(actionSystem.VillagerGetState(action, LivingAction::Index::Top))),
			                    k_VillagerStateStrings.at(
			                        static_cast<size_t>(actionSystem.VillagerGetState(action, LivingAction::Index::Final))),
			                    k_VillagerStateStrings.at(
			                        static_cast<size_t>(actionSystem.VillagerGetState(action, LivingAction::Index::Previous))),
			                    action.turnsUntilStateChange, action.turnsSinceStateChange);
		    }

		    std::function<void(void)> debugCallback;
		    if (config.debugVillagerNames)
		    {
			    debugCallback = [&villager, &action, &actionSystem] {
				    if (villager.abode == entt::null)
				    {
					    ImGui::Text("Homeless");
				    }
				    ImGui::InputInt("Health", reinterpret_cast<int*>(&villager.health));
				    ImGui::InputInt("Age", reinterpret_cast<int*>(&villager.age));
				    ImGui::InputInt("Hunger", reinterpret_cast<int*>(&villager.hunger));
				    ImGui::Combo("Life Stage", &villager.lifeStage, Villager::k_LifeStageStrs);
				    ImGui::Combo("Sex", &villager.sex, Villager::k_SexStrs);
				    ImGui::Combo("Tribe", &villager.tribe, k_TribeStrs);
				    ImGui::Combo("Villager Number", &villager.number, k_VillagerRoleStrs);
				    ImGui::Combo("Task", &villager.task, Villager::k_TaskStrs);

				    size_t index = 0;
				    for (const auto& str : LivingAction::k_IndexStrings)
				    {
					    if (ImGui::BeginCombo(str.data(), k_VillagerStateStrings
					                                          .at(static_cast<size_t>(actionSystem.VillagerGetState(
					                                              action, static_cast<LivingAction::Index>(index))))
					                                          .data()))
					    {
						    size_t n = 0;
						    for (const auto& stateStr : k_VillagerStateStrings)
						    {
							    const bool isSelected = static_cast<size_t>(actionSystem.VillagerGetState(
							                                action, static_cast<LivingAction::Index>(index))) == n;
							    if (ImGui::Selectable(stateStr.data(), isSelected))
							    {
								    actionSystem.VillagerSetState(action, static_cast<LivingAction::Index>(index),
								                                  static_cast<VillagerStates>(n), true);
							    }

							    // Set the initial focus when opening the combo (scrolling + keyboard navigation focus)
							    if (isSelected)
							    {
								    ImGui::SetItemDefaultFocus();
							    }
							    ++n;
						    }
						    ImGui::EndCombo();
					    }
					    ++index;
				    }
			    };
		    }

		    const auto area = RenderVillagerName(coveredAreas, name, details, color, ImVec2(screenPoint.x, screenPoint.y),
		                                         100.0f, debugCallback);
		    if (area.has_value())
		    {
			    coveredAreas.emplace_back(area.value());
		    }
	    });
}

void Gui::ShowCameraPositionOverlay() noexcept
{
	// clang-format off
	static const auto cameraPositionOverlayFlags =
		0u
		| ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoDecoration
		| ImGuiWindowFlags_AlwaysAutoResize
		| ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoFocusOnAppearing
		| ImGuiWindowFlags_NoNav
		;
	// clang-format on

	const auto& displaySize = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(displaySize.x - 8.0f, displaySize.y - 8.0f), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
	ImGui::SetNextWindowBgAlpha(0.35f);

	if (Locator::config::value().viewDetailOverlay)
	{
		if (ImGui::Begin("Game Details Overlay", nullptr, cameraPositionOverlayFlags))
		{
			const auto& camera = Locator::camera::value();
			const auto camOrigin = camera.GetOrigin();
			const auto camFocus = camera.GetFocus();
			const auto camRot = glm::degrees(camera.GetRotation());
			ImGui::Text("Camera Origin: (%.1f,%.1f,%.1f)", camOrigin.x, camOrigin.y, camOrigin.z);
			ImGui::Text("Camera Focus: (%.1f,%.1f,%.1f)", camFocus.x, camFocus.y, camFocus.z);
			ImGui::Text("Camera Rotation: (%.1f,%.1f,%.1f)", camRot.x, camRot.y, camRot.z);

			if (ImGui::IsMousePosValid())
			{
				const auto& mousePos = ImGui::GetIO().MousePos;
				ImGui::Text("Mouse Position: (%.1f,%.1f)", mousePos.x, mousePos.y);
			}
			else
			{
				ImGui::Text("Mouse Position: <invalid>");
			}

			auto& game = *Game::Instance();

			const auto positions = Locator::handSystem::value().GetPlayerHandPositions();
			if (positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Left)] ||
			    positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Right)])
			{
				const auto position = positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Left)].value_or(
				    positions[static_cast<size_t>(ecs::systems::HandSystemInterface::Side::Right)].value_or(
				        glm::zero<glm::vec3>()));
				ImGui::Text("Hand Position: (%.1f,%.1f,%.1f)", position.x, position.y, position.z);
			}

			ImGui::Text("Game Turn: %u (%.3f ms)%s", game.GetTurn(), game.GetDeltaTime().count(),
			            game.IsPaused() ? " - paused" : "");
		}
		ImGui::End();
	}
}

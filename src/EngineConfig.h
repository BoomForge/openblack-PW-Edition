/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <map>
#include <string_view>
#include <string>

#include "Windowing/WindowingInterface.h"

namespace openblack
{

enum class GraphicsBackend : uint8_t
{
	Noop, // TODO(bwrsandman): Test Noop
	Direct3D12,
	Metal,
	Vulkan,
};

static const std::map<std::string_view, GraphicsBackend> k_GraphicsBackendStringLookup {
    std::pair {"Noop", GraphicsBackend::Noop},
    std::pair {"Direct3D12", GraphicsBackend::Direct3D12},
    std::pair {"Metal", GraphicsBackend::Metal},
    std::pair {"Vulkan", GraphicsBackend::Vulkan},
};

struct EngineConfig
{
	bool showVillagerNames {false};
	bool debugVillagerNames {false};
	bool debugVillagerStates {false};

	bool viewDetailOverlay {false};
	bool drawSky {true};
	bool drawWater {true};
	bool drawIsland {true};
	bool drawEntities {true};
	bool drawVegetation {true};
    uint32_t pwVegetationReload {0}; // Session-only local asset reload request.
    uint32_t pwVegetationInstances {0};
    uint32_t pwVegetationBudget {0};
    float pwVegetationFarthest {0},pwVegetationScatterMs {0};
    bool pwVegetationCacheHit {false};
    std::string pwVegetationStatus;
	bool drawSprites {true};
	bool drawBoundingBoxes {false};
	bool drawFootpaths {false};
	bool drawStreams {false};

	bool vsync {false}; // TODO(bwrsandman): Tell renderer and gui
	bool running {false};

	float timeOfDay {12.0f};
	float skyAlignment {0.0f};
	float bumpMapStrength {1.0f};
	float smallBumpMapStrength {1.0f};
	// PW presentation controls; Classic disables the optional full-screen pass.
	bool pwOriginalComparison {false}; // Session-only render selection; never saved.
	bool pwPostAA {true};
    bool pwFinalSceneAA {true};
    float pwFinalAAStrength {1.0f};
    bool pwAAEdgeDebug {false}; // Session-only diagnostic; never persisted.
    int pwAAActiveMode {0}; // 0 off, 1 legacy, 2 final, 3 requested but unavailable.
	float pwContactAO {0.45f};
	float pwSoftLighting {0.75f};
    bool pwGroundTrees {true},pwCleanFoliage {true};
    float pwFoliageCutoff {0.45f};
    float pwFoliageEdgeSoftness {0.75f};
    bool pwFoliageCoverageDebug {false}; // transient diagnostic
	float pwHaze {0.38f};
	float pwHazeDistance {320.0f};
	float pwColorGrade {0.35f};
	float pwGlow {0.12f};
	float pwTerrainSoftness {0.45f};
	bool pwWideAO {false};
	bool pwHDR {true};
	float pwExposure {0.0f};
	float pwSurfaceRelief {0.55f};
	bool pwPBR {true};
	float pwPBRStrength {0.65f};
	float pwPBRSpecular {0.65f};
	float pwTerrainLight {0.55f};
	float pwTerrainNormalSmooth {1.0f};
	float pwTerrainTextureScale {1.0f};
	float pwTerrainBumpScale {1.0f};
	float pwTerrainDetailScale {10.0f};
	float pwTerrainBumpAmount {1.0f};
	float pwTerrainDetailAmount {1.0f};
	float pwSaturation {0.08f};
	float pwTemperature {0.0f};
	float pwVignette {0.06f};
	float pwDistanceDOF {0.25f};
	float pwDOFStart {220.0f};
	float pwDOFRange {650.0f};
	int pwVisualPreset {2}; // dropdown selection, 8 = custom
	bool pwCoastalAOProtection {true};
    bool pwShoreFoam {false}; // Opt-in while GPU appearance/performance is validated.
    float pwFoamIntensity {0.75f},pwFoamWidth {8.0f},pwFoamSpeed {0.8f},pwFoamBreakup {0.65f},pwFoamWash {0.55f};
    bool pwFoamTextured {true},pwFoamUseOverride {true};
    float pwFoamTextureScale {12.0f},pwFoamFlow {0.65f};
    uint32_t pwFoamReload {0};
    std::string pwFoamTextureStatus;
    bool pwWeatherEnabled {false},pwWeatherAutomatic {false};
    int pwWeatherPreset {1},pwWeatherSeed {1741};
    float pwWeatherTransition {12.0f},pwWeatherInterval {60.0f},pwCloudOpacity {0.85f},pwCloudAltitude {220.0f},pwCloudScale {850.0f},pwCloudSpeed {1.0f},pwWeatherWindAngle {40.0f};
    uint32_t pwWeatherApplyNow {0};
    int pwWeatherCurrentTarget {1};
    float pwWeatherCoverage {0},pwWeatherRain {0},pwWeatherWind {0};
    bool pwWeatherCloudReady {false};
    float pwFogHeight {42.0f},pwFogDensity {0.85f},pwFogDistance {180.0f};
    bool pwRainStreaks {true},pwRainSplashes {true};
    float pwRainDensity {0.85f},pwSplashDensity {0.65f},pwSplashRadius {48.0f};
    uint32_t pwRainStreakCount {0},pwRainSplashCount {0};
    bool pwWetSurfaces {true},pwCloudShadows {true},pwLightning {true},pwThunder {true};
    float pwWetnessStrength {0.75f},pwCloudShadowStrength {0.35f},pwLightningStrength {0.45f},pwThunderVolume {0.55f};
    uint32_t pwTestLightning {0},pwThunderEvent {0};
    float pwSurfaceWetness {0};
	float pwContrast {0.18f};
	int pwShadowQuality {1}; // 0 off, 1 512, 2 1024, 3 2048
	float pwShadowStrength {0.62f};
	float pwShadowRange {220.0f};
	float pwShadowSoftness {1.35f};
	float pwShadowBiasScale {1.0f};
	// Terrain self-shadowing is experimental; the stable default retains object casters.
	bool pwTerrainCastsShadows {false};
	bool pwShadowDebug {false};

	float cameraXFov {70.0f};
	float cameraNearClip {1.0f};
	float cameraFarClip {static_cast<float>(0x10000)};

	float guiScale {1.0f};

	GraphicsBackend graphicsBackend {GraphicsBackend::Noop};
	glm::u16vec2 resolution {256, 256};
	windowing::DisplayMode displayMode {windowing::DisplayMode::Windowed};

	uint32_t numFramesToSimulate {0};
};
// Use a render-only copy so Original never overwrites the selected preset,
// saved Custom settings, terrain mapping, or asset overrides.
inline EngineConfig PWRenderConfig(const EngineConfig& live)
{
    auto effective=live;
    if(!live.pwOriginalComparison) return effective;
    effective.pwPostAA=false;
    effective.pwContactAO=0;effective.pwWideAO=false;effective.pwSoftLighting=0;
    effective.pwHaze=0;effective.pwColorGrade=0;effective.pwGlow=0;
    effective.pwHDR=false;effective.pwExposure=0;effective.pwSurfaceRelief=0;effective.pwPBR=false;
    effective.pwTerrainLight=0;effective.pwTerrainNormalSmooth=0;effective.pwTerrainSoftness=0;
    effective.pwTerrainTextureScale=1;effective.pwTerrainBumpScale=1;effective.pwTerrainDetailScale=10;
    effective.pwTerrainBumpAmount=1;effective.pwTerrainDetailAmount=1;
    effective.pwSaturation=0;effective.pwTemperature=0;effective.pwVignette=0;effective.pwDistanceDOF=0;
    effective.pwShoreFoam=false;effective.pwWeatherEnabled=false;
    effective.pwContrast=0;effective.pwShadowQuality=0;effective.pwShadowDebug=false;
    return effective;
}
} // namespace openblack

/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <vector>

#include "3D/LandIslandInterface.h"
#include "Graphics/FrameBuffer.h"
#include "Graphics/Texture2d.h"

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Locator interface implementations should only be included in Locator.cpp, use interface instead."
#endif

namespace openblack
{
class LandIsland final: public LandIslandInterface
{
public:
	explicit LandIsland(const std::filesystem::path& path);
	~LandIsland() noexcept;

	void LoadFromFile(const std::filesystem::path& path);

	[[nodiscard]] float GetHeightAt(glm::vec2) const override;
	[[nodiscard]] glm::vec3 GetNormalAt(glm::vec2) const override;
	[[nodiscard]] const LandBlock* GetBlock(const glm::u8vec2& coordinates) const;
	[[nodiscard]] const lnd::LNDCell& GetCell(const glm::u16vec2& coordinates) const override;

private:
	[[nodiscard]] std::vector<uint8_t> CreateHeightMap() const;
	std::vector<LandBlock> _landBlocks;
	std::vector<lnd::LNDCountry> _countries;

	std::array<uint8_t, 1024> _blockIndexLookup {0};

	// Renderer, Dynamics
public:
	[[nodiscard]] std::vector<LandBlock>& GetBlocks() override { return _landBlocks; }
	[[nodiscard]] const std::vector<LandBlock>& GetBlocks() const override { return _landBlocks; }
	[[nodiscard]] const std::vector<lnd::LNDCountry>& GetCountries() const override { return _countries; }

	[[nodiscard]] const graphics::Texture2d& GetAlbedoArray() const override { return _materialArray?*_materialArray:*_pwOriginalMaterialArray; }
	[[nodiscard]] const graphics::Texture2d& GetOriginalAlbedoArray() const override { return _pwOriginalMaterialArray?*_pwOriginalMaterialArray:GetAlbedoArray(); }
    [[nodiscard]] unsigned PWLayerCount() const override;
    pw::VegetationSettings* PWVegetation() override { return &_pwVegetation; }
    [[nodiscard]] const std::vector<pw::Image>* PWVegetationAlbedo() const override {return &_pwVegetationAlbedo;}
    bool PWSaveVegetation(std::string& error) override;
    bool PWReloadVegetation(std::string& error) override;
    [[nodiscard]] std::filesystem::path PWVegetationPresetDirectory() const override;
    [[nodiscard]] uint64_t PWVegetationRevision() const override {return _pwVegetationRevision;}
    [[nodiscard]] const std::string& PWLandscapeName() const override { return _pwLandscape; }
    [[nodiscard]] pw::Image PWLayerImage(unsigned layer,bool original) const override;
    [[nodiscard]] bool PWLayerReplaced(unsigned layer) const override;
    [[nodiscard]] float PWLayerTiling(unsigned layer) const override;
    bool PWSetLayerTiling(unsigned layer,float value,std::string& error) override;
    bool PWChangeLayer(unsigned layer,const std::filesystem::path& source,PWLayerAction action,std::string& error) override;
	[[nodiscard]] const graphics::Texture2d& GetBump() const override { return *_textureBumpMap; }
	[[nodiscard]] const graphics::Texture2d& GetHeightMap() const override { return *_heightMap; }
    [[nodiscard]] const graphics::Texture2d* PWShoreField() const override {return _pwShoreField.get();}
    [[nodiscard]] glm::vec4 PWShoreFieldBounds() const override {return _pwShoreBounds;}
	[[nodiscard]] const graphics::FrameBuffer& GetFootprintFramebuffer() const override { return *_footprintFrameBuffer; }

	[[nodiscard]] glm::mat4 GetOrthoView() const override { return _view; }
	[[nodiscard]] glm::mat4 GetOrthoProj() const override { return _proj; }
	[[nodiscard]] U16Extent2 GetIndexExtent() const override { return U16Extent2 {_extentIndexMin, _extentIndexMax}; }
	[[nodiscard]] Extent2 GetExtent() const override { return Extent2 {_extentMin, _extentMax}; }

	uint8_t GetNoise(glm::u8vec2 pos) override;

private:
	graphics::Texture2dUniquePtr _materialArray;
	graphics::Texture2dUniquePtr _pwOriginalMaterialArray;
    std::vector<uint16_t> _pwOriginalLayers;
    std::vector<bool> _pwAppliedLayers;
    std::string _pwLandscape;
    pw::TerrainTiling _pwTiling{};
    pw::VegetationSettings _pwVegetation{};
    uint64_t _pwVegetationRevision=0;
    void PWInvalidateVegetation(){static uint64_t serial=0;_pwVegetationRevision=++serial;}
    std::vector<pw::Image> _pwVegetationAlbedo;
    std::filesystem::path PWVegetationPath() const;
    std::filesystem::path PWTilingPath() const;
    std::filesystem::path PWLayerPath(unsigned layer) const;
    graphics::Texture2dUniquePtr BuildPWArray(unsigned layer,const pw::Image* replacement,bool skip,std::vector<bool>& applied,std::vector<pw::Image>& albedoProxy) const;
	graphics::Texture2dUniquePtr _countryLookup;

	graphics::Texture2dUniquePtr _heightMap;
    graphics::Texture2dUniquePtr _pwShoreField;
    glm::vec4 _pwShoreBounds{};
	graphics::Texture2dUniquePtr _textureNoiseMap;
	graphics::Texture2dUniquePtr _textureBumpMap;

	std::unique_ptr<graphics::FrameBuffer> _footprintFrameBuffer;
	glm::mat4 _proj;
	glm::mat4 _view;
	glm::u16vec2 _extentIndexMin;
	glm::u16vec2 _extentIndexMax;
	glm::vec2 _extentMin;
	glm::vec2 _extentMax;

	std::array<uint8_t, 256 * 256> _noiseMap;
};
} // namespace openblack

/*
LH3DIsland methods:
AdjustAlti((void *))
BuildSoundTGA((char *))
Create((void))
CreateCommonPart((void))
CreateSmallBump((void))
Draw((void))
DrawUnderWater((void))
GetAltitude((LH3DMapCoords const &))
GetAltitudeAndSetColorSpecular((LH3DMapCoords const &,ulong *,ulong *))
GetCell((long,long))
GetColorAndSpecular((LH3DMapCoords const &,ulong *,ulong *))
GetColorAndSpecular((LHPoint const *,ulong *,ulong *))
GetCountry((long,long,uchar &))
GetFogValue((LHPoint const *,ulong,ulong *))
GetIndex((long,long))
GetNormal((LH3DMapCoords const &,LHPoint *))
GetTerrainMaterial((ulong,ulong))
IsCompressed((void))
LoadFromDisk((char *))
PreDraw((void))
RayCast((LHPoint const &,LHPoint const &,float *,float *))
RayCastFrom2DPoint((LHCoord const &,float *,float *,bool,float))
RayCastInternal((float,float,float,float,float,float))
Release((void))
ReleaseSmallBump((void))
RequestUpdateAllTextures((void))
SaveOnDisk((char *))
SetColor((long,long,uchar))
SetCountry((long,long,long))
SetFileToLoad((char *))
SetFogColor((float,float,float,ulong))
SetFogMinMax((float,float))
SetHeightAsByte((long,long,long))
UseLowResTexture((int))
*/

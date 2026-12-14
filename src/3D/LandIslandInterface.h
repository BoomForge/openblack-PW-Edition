/*******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <filesystem>
#include <vector>
#include <string>
#include <stdexcept>

#include <entt/core/hashed_string.hpp>
#include <glm/mat4x4.hpp>

#include "Extent.h"

#include "Resources/PWTextureOverrides.h"
#include "Resources/PWTerrainTiling.h"
#include "Resources/PWVegetation.h"
namespace openblack
{
enum class PWLayerAction { Import, Reload, Restore };
class LandBlock;
namespace graphics
{
struct FrameBuffer;
struct Texture2d;
} // namespace graphics
namespace lnd
{
struct LNDCell;
struct LNDCountry;
} // namespace lnd
class LandIslandInterface
{
public:
	static const uint8_t k_CellCount;
	static const float k_HeightUnit;
	static const float k_CellSize;
	static constexpr entt::hashed_string k_SmallBumpTextureId = entt::hashed_string("raw/smallbumpa");

	[[nodiscard]] virtual float GetHeightAt(glm::vec2) const = 0;
	[[nodiscard]] virtual glm::vec3 GetNormalAt(glm::vec2) const = 0;
	[[nodiscard]] virtual const lnd::LNDCell& GetCell(const glm::u16vec2& coordinates) const = 0;

	[[nodiscard]] virtual std::vector<LandBlock>& GetBlocks() = 0;
	[[nodiscard]] virtual const std::vector<LandBlock>& GetBlocks() const = 0;
	[[nodiscard]] virtual const std::vector<lnd::LNDCountry>& GetCountries() const = 0;

	[[nodiscard]] virtual const graphics::Texture2d& GetAlbedoArray() const = 0;
	[[nodiscard]] virtual const graphics::Texture2d& GetOriginalAlbedoArray() const { return GetAlbedoArray(); }
	// Optional editor capability. Legacy terrain implementations and test doubles
	// need not support texture editing; only loaded editable landscapes opt in.
	[[nodiscard]] virtual unsigned PWLayerCount() const { return 0; }
    virtual pw::VegetationSettings* PWVegetation() { return nullptr; }
    [[nodiscard]] virtual const std::vector<pw::Image>* PWVegetationAlbedo() const {return nullptr;}
    virtual bool PWSaveVegetation(std::string& error) {error="No editable landscape";return false;}
    virtual bool PWReloadVegetation(std::string& error) {error="No editable landscape";return false;}
    [[nodiscard]] virtual std::filesystem::path PWVegetationPresetDirectory() const {return {};}
    [[nodiscard]] virtual uint64_t PWVegetationRevision() const {return 0;}
	[[nodiscard]] virtual const std::string& PWLandscapeName() const
	{
		static const std::string empty;
		return empty;
	}
	[[nodiscard]] virtual pw::Image PWLayerImage(unsigned, bool) const
	{
		throw std::runtime_error("Terrain texture editing is unavailable");
	}
	[[nodiscard]] virtual bool PWLayerReplaced(unsigned) const { return false; }
	[[nodiscard]] virtual float PWLayerTiling(unsigned) const { return pw::kTerrainInherit; }
	virtual bool PWSetLayerTiling(unsigned, float, std::string& error)
	{
		error = "Terrain layer mapping is unavailable";
		return false;
	}
	virtual bool PWChangeLayer(unsigned, const std::filesystem::path&, PWLayerAction, std::string& error)
	{
		error = "Terrain texture editing is unavailable";
		return false;
	}
	[[nodiscard]] virtual const graphics::Texture2d& GetBump() const = 0;
	[[nodiscard]] virtual const graphics::Texture2d& GetHeightMap() const = 0;
    [[nodiscard]] virtual const graphics::Texture2d* PWShoreField() const {return nullptr;}
    [[nodiscard]] virtual glm::vec4 PWShoreFieldBounds() const {return glm::vec4(0);}
	[[nodiscard]] virtual const graphics::FrameBuffer& GetFootprintFramebuffer() const = 0;

	[[nodiscard]] virtual U16Extent2 GetIndexExtent() const = 0;
	[[nodiscard]] virtual glm::mat4 GetOrthoView() const = 0;
	[[nodiscard]] virtual glm::mat4 GetOrthoProj() const = 0;
	[[nodiscard]] virtual Extent2 GetExtent() const = 0;
	virtual uint8_t GetNoise(glm::u8vec2 pos) = 0;
};
} // namespace openblack

/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <stdexcept>
#include <type_traits>
#include "3D/LandIslandInterface.h"
#include "Resources/PWTextureOverrides.h"

namespace openblack
{
/// Default Island when none have been loaded that just throws errors when accessed
class UnloadedIsland final: public LandIslandInterface
{
public:
	[[nodiscard]] float GetHeightAt(glm::vec2) const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] glm::vec3 GetNormalAt(glm::vec2) const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const LandBlock* GetBlock(const glm::u8vec2&) const
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const lnd::LNDCell& GetCell(const glm::u16vec2&) const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] std::vector<LandBlock>& GetBlocks() override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const std::vector<LandBlock>& GetBlocks() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const std::vector<lnd::LNDCountry>& GetCountries() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const graphics::Texture2d& GetAlbedoArray() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	// The editor can query layer availability before an island is loaded.
	[[nodiscard]] unsigned PWLayerCount() const override { return 0; }
	[[nodiscard]] const std::string& PWLandscapeName() const override
	{
		static const std::string empty;
		return empty;
	}
	[[nodiscard]] pw::Image PWLayerImage(unsigned, bool) const override
	{
		throw std::runtime_error("No landscape loaded");
	}
	[[nodiscard]] bool PWLayerReplaced(unsigned) const override { return false; }
	bool PWChangeLayer(unsigned, const std::filesystem::path&, PWLayerAction, std::string& error) override
	{
		error = "Load a landscape before editing its terrain layers";
		return false;
	}

	[[nodiscard]] const graphics::Texture2d& GetBump() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const graphics::Texture2d& GetHeightMap() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] const graphics::FrameBuffer& GetFootprintFramebuffer() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] glm::mat4 GetOrthoView() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] glm::mat4 GetOrthoProj() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] U16Extent2 GetIndexExtent() const override
	{
		throw std::runtime_error("Cannot get landscape before any are loaded");
	}

	[[nodiscard]] Extent2 GetExtent() const override { throw std::runtime_error("Cannot get landscape before any are loaded"); }

	uint8_t GetNoise(glm::u8vec2) override { throw std::runtime_error("Cannot get landscape before any are loaded"); }
};
static_assert(!std::is_abstract_v<UnloadedIsland>, "Unloaded island must implement the landscape interface");
} // namespace openblack

/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#define LOCATOR_IMPLEMENTATIONS
#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "LandIsland.h"
#include "Resources/PWTextureOverrides.h"
#include "Resources/PWShoreFoam.h"

#include <cstring>
#include <algorithm>
#include <limits>

#include <stdexcept>

#include <BulletDynamics/Dynamics/btRigidBody.h>
#include <LNDFile.h>
#include <glm/ext/vector_uint2_sized.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/transform.hpp>
#include <spdlog/spdlog.h>
#include <stb_image_write.h>

#include "3D/LandBlock.h"
#include "Dynamics/LandBlockBulletMeshInterface.h"
#include "FileSystem/FileSystemInterface.h"
#include "Graphics/FrameBuffer.h"
#include "Graphics/Mesh.h"
#include "Graphics/RendererInterface.h"
#include "Graphics/Texture2d.h"
#include "Locator.h"

using namespace openblack;
using namespace openblack::graphics;

const uint8_t LandIslandInterface::k_CellCount = 16;
const float LandIslandInterface::k_HeightUnit = 0.67f;
const float LandIslandInterface::k_CellSize = 10.0f;

LandIsland::LandIsland(const std::filesystem::path& path)
{
	LoadFromFile(path);
}

LandIsland::~LandIsland() noexcept = default;

void LandIsland::LoadFromFile(const std::filesystem::path& path)
{
	SPDLOG_LOGGER_DEBUG(spdlog::get("game"), "Loading Land from file: {}", path.string());
	lnd::LNDFile lnd;

	const auto result = lnd.ReadFile(*Locator::filesystem::value().GetData(path));
	if (result != lnd::LNDResult::Success)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("game"), "Failed to open lnd file from filesystem {}: {}", path.string(),
		                    lnd::ResultToStr(result));
		throw lnd::ResultToStr(result);
	}

	_blockIndexLookup = lnd.GetHeader().lookUpTable;

	const auto& lndBlocks = lnd.GetBlocks();
	SPDLOG_LOGGER_DEBUG(spdlog::get("game"), "[LandIsland] loading {} blocks", lndBlocks.size());
	_landBlocks.resize(lndBlocks.size());
	for (size_t i = 0; i < _landBlocks.size(); i++)
	{
		_landBlocks[i].SetLndBlock(lndBlocks[i]);
	}

	_extentIndexMin.x = std::numeric_limits<uint16_t>::max();
	_extentIndexMin.y = std::numeric_limits<uint16_t>::max();
	_extentIndexMax.x = 0;
	_extentIndexMax.y = 0;
	for (auto& b : _landBlocks)
	{
		if (_extentIndexMin.x > b.GetLndBlock()->blockX)
		{
			_extentIndexMin.x = static_cast<uint16_t>(b.GetLndBlock()->blockX);
			_extentMin.x = b.GetMapPosition().x;
		}
		if (_extentIndexMax.x < b.GetLndBlock()->blockX)
		{
			_extentIndexMax.x = static_cast<uint16_t>(b.GetLndBlock()->blockX);
			_extentMax.x = b.GetMapPosition().x;
		}
		if (_extentIndexMin.y > b.GetLndBlock()->blockZ)
		{
			_extentIndexMin.y = static_cast<uint16_t>(b.GetLndBlock()->blockZ);
			_extentMin.y = b.GetMapPosition().y;
		}
		if (_extentIndexMax.y < b.GetLndBlock()->blockZ)
		{
			_extentIndexMax.y = static_cast<uint16_t>(b.GetLndBlock()->blockZ);
			_extentMax.y = b.GetMapPosition().y;
		}
	}
	_extentMax += k_CellSize * k_CellCount;

	auto& renderer = Locator::rendererInterface::value();

	const auto indexSize = _extentIndexMax - _extentIndexMin + glm::u16vec2(1, 1);

	const auto heightMapData = CreateHeightMap();
	_heightMap = renderer.CreateTexture2d("Height Map", heightMapData,
	                                      indexSize * static_cast<uint16_t>(k_CellCount) + glm::u16vec2(1, 1), 1,
	                                      graphics::TextureFormat::R8, Wrapping::ClampEdge, Filter::Linear);

	const auto res = indexSize * glm::u16vec2(lnd::LNDMaterial::k_Width, lnd::LNDMaterial::k_Height);
	_footprintFrameBuffer = renderer.CreateFrameBuffer("Footprints", res, graphics::TextureFormat::RGBA8);

	_proj = glm::ortho(_extentMin.x, _extentMax.x, _extentMin.y, _extentMax.y);
	_view = glm::rotate(glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));

	SPDLOG_LOGGER_DEBUG(spdlog::get("game"), "[LandIsland] loading {} countries", lnd.GetCountries().size());
	_countries = lnd.GetCountries();

	auto materialCount = static_cast<uint16_t>(lnd.GetMaterials().size());
	SPDLOG_LOGGER_DEBUG(spdlog::get("game"), "[LandIsland] loading {} textures", materialCount);
	std::vector<uint16_t> rgba5TextureData;
	rgba5TextureData.resize(lnd::LNDMaterial::k_Width * lnd::LNDMaterial::k_Height * lnd.GetMaterials().size());
	for (size_t i = 0; i < lnd.GetMaterials().size(); i++)
	{
		std::memcpy(&rgba5TextureData[lnd::LNDMaterial::k_Width * lnd::LNDMaterial::k_Height * i],
		            lnd.GetMaterials()[i].texels.data(),
		            sizeof(lnd.GetMaterials()[i].texels[0]) * lnd.GetMaterials()[i].texels.size());
	}
	const auto materialArrayMem = std::span(reinterpret_cast<const uint8_t*>(rgba5TextureData.data()),
	                                        rgba5TextureData.size() * sizeof(rgba5TextureData[0]));
	_materialArray.reset();
	_pwOriginalMaterialArray = renderer.CreateTexture2d("LandIslandMaterialArray", materialArrayMem,
	                                          glm::u16vec2(lnd::LNDMaterial::k_Width, lnd::LNDMaterial::k_Height),
	                                          materialCount, TextureFormat::BGR5A1, Wrapping::ClampEdge, Filter::Linear);

    // Keep original disk-derived pixels for reversible live terrain edits.
    _pwOriginalLayers=std::move(rgba5TextureData);
    _pwLandscape=path.stem().string();
    _pwVegetation={};
    PWInvalidateVegetation();
    pw::LoadVegetation(PWVegetationPath(),_pwVegetation);
    _pwTiling={};
    std::string tilingError;
    if(!pw::LoadTerrainTiling(PWTilingPath(),_pwTiling,tilingError))
        SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW terrain tiling ignored: {}",tilingError);
    _pwAppliedLayers.assign(materialCount,false);
    _pwVegetationAlbedo.clear();
    for(unsigned i=0;i<materialCount;++i){
        constexpr auto w=lnd::LNDMaterial::k_Width,h=lnd::LNDMaterial::k_Height;
        _pwVegetationAlbedo.push_back(pw::ResizeRGBA(pw::ExpandTerrain(_pwOriginalLayers.data()+size_t(i)*w*h,w,h,w),32));
    }
    try
    {
        std::vector<bool> applied;
        std::vector<pw::Image> proxy;
        auto hd=BuildPWArray(std::numeric_limits<unsigned>::max(),nullptr,false,applied,proxy);
        if(hd){_materialArray=std::move(hd);_pwAppliedLayers=std::move(applied);_pwVegetationAlbedo=std::move(proxy);}
    }
    catch(const std::exception& ex)
    {
        SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW landscape overrides unavailable: {}",ex.what());
    }
    if(!_materialArray&&!_pwOriginalMaterialArray) throw std::runtime_error("Unable to allocate terrain material array");
    const auto bumpMapResolution = glm::u16vec2(lnd::LNDBumpMap::k_Width, lnd::LNDBumpMap::k_Height);

	// read noise map into Texture2D
	_noiseMap = lnd.GetExtra().noise.texels;
	_textureNoiseMap = renderer.CreateTexture2d("LandIslandNoiseMap", _noiseMap, bumpMapResolution, 1, TextureFormat::R8,
	                                            Wrapping::ClampEdge, Filter::Linear);

	// read bump map into Texture2D
	_textureBumpMap = renderer.CreateTexture2d("LandIslandBumpMap", lnd.GetExtra().bump.texels, bumpMapResolution, 1,
	                                           TextureFormat::R8, Wrapping::Repeat, Filter::Linear);

	// build the meshes (we could move this elsewhere)
	for (auto& block : _landBlocks)
	{
		block.BuildMesh(*this);
	}
    // The legacy terrain has no true negative bathymetry. Derive the coast from
    // the same triangle alpha values used by the actual terrain renderer.
    _pwShoreField.reset();_pwShoreBounds=glm::vec4(0);
    try {
        std::vector<pw::GrassSegment> edges;
        for(const auto& block:_landBlocks){
            const auto map=block.GetMapPosition();
            for(const auto& t:block.PWVegetationTriangles()){
                if(t.dry)continue;
                std::array<pw::GrassPoint,3> points{};
                for(unsigned k=0;k<3;++k)points[k]={t.positions[k].x+map.x,t.positions[k].z+map.y};
                pw::GrassSegment edge;
                if(pw::GrassContour(points,t.coastAlpha,0.5f,edge)&&edge.a!=edge.b)edges.push_back(edge);
            }
        }
        if(!edges.empty()){
            auto field=pw::BuildShoreField({_extentMin.x,_extentMin.y},{_extentMax.x,_extentMax.y},edges);
            if(!field.pixels.empty()){
                auto texture=renderer.CreateTexture2d("PW Shoreline Distance",field.pixels,
                    glm::u16vec2(field.width,field.height),1,TextureFormat::R8,Wrapping::ClampEdge,Filter::Linear);
                if(texture){
                    _pwShoreBounds={field.origin[0],field.origin[1],field.width*pw::kShorePixel,field.height*pw::kShorePixel};
                    _pwShoreField=std::move(texture);
                }
            }
        }
    }catch(const std::exception& ex){
        SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW shoreline foam unavailable: {}",ex.what());
    }
}

float LandIsland::GetHeightAt(glm::vec2 vec) const
{
	return GetCell(vec * 0.1f).altitude * LandIsland::k_HeightUnit;
}

glm::vec3 LandIsland::GetNormalAt(glm::vec2 vec) const
{
	const auto delta = 0.1f;
	const auto posLeft = vec - glm::vec2(delta, 0.0f);
	const auto posRight = vec + glm::vec2(delta, 0.0f);
	const auto posBack = vec - glm::vec2(0.0f, delta);
	const auto posForward = vec + glm::vec2(0.0f, delta);

	const auto heightLeft = GetHeightAt(posLeft);
	const auto heightRight = GetHeightAt(posRight);
	const auto heightBack = GetHeightAt(posBack);
	const auto heightForward = GetHeightAt(posForward);

	const auto slopeLeftRight = glm::vec3(2.0f * delta, heightRight - heightLeft, 0.0f);
	const auto slopeBackForward = glm::vec3(0.0f, heightForward - heightBack, 2.0f * delta);

	auto normal = glm::cross(slopeBackForward, slopeLeftRight);
	normal = glm::normalize(normal);

	if (normal.y < 0)
	{
		normal = -normal;
	}

	return normal;
}

uint8_t LandIsland::GetNoise(glm::u8vec2 pos)
{
	return _noiseMap.at(pos.x * 256 + pos.y);
}

const LandBlock* LandIsland::GetBlock(const glm::u8vec2& coordinates) const
{
	// our blocks can only be between [0-31, 0-31]
	if (coordinates.x > 32 || coordinates.y > 32)
	{
		return nullptr;
	}

	const uint8_t blockIndex = _blockIndexLookup.at(coordinates.x * 32 + coordinates.y);
	if (blockIndex == 0)
	{
		return nullptr;
	}

	return &_landBlocks[blockIndex - 1];
}

constexpr lnd::LNDCell EmptyCell() noexcept
{
	lnd::LNDCell cell {};
	cell.properties.fullWater = true;
	return cell;
}

constexpr lnd::LNDCell k_EmptyCell = EmptyCell();

const lnd::LNDCell& LandIsland::GetCell(const glm::u16vec2& coordinates) const
{
	if (coordinates.x > 511 || coordinates.y > 511)
	{
		return k_EmptyCell;
	}

	const auto mapCoordinates = coordinates >> static_cast<uint16_t>(0x4);
	const auto cellCoordinates = static_cast<glm::u8vec2>(coordinates) & static_cast<uint8_t>(0xF);
	const auto lookupIndex = mapCoordinates.x << 5u | mapCoordinates.y;
	const auto cellIndex = cellCoordinates.x * 0x11u + cellCoordinates.y;

	const uint8_t blockIndex = _blockIndexLookup.at(lookupIndex);

	if (blockIndex == 0)
	{
		return k_EmptyCell;
	}
	assert(_landBlocks.size() >= blockIndex);
	return _landBlocks[blockIndex - 1].GetCells()[cellIndex];
}

std::vector<uint8_t> LandIsland::CreateHeightMap() const
{
	// 16x16 cells but the last is shared
	// max of 32x32 block grid
	// max of 512 x 512 pixels
	// extra pixel at the end of the map
	std::vector<uint8_t> data;
	const auto extentSize = _extentIndexMax - _extentIndexMin + glm::u16vec2(1, 1);
	const auto resolution = extentSize * static_cast<uint16_t>(k_CellCount) + static_cast<uint16_t>(1);
	data.resize(resolution.x * resolution.y, 0);

	for (const auto& block : _landBlocks)
	{
		const auto blockOffset = static_cast<glm::u16vec2>(block.GetBlockPosition() * 16);
		const auto mapPos = block.GetBlockPosition() - static_cast<glm::ivec2>(_extentIndexMin);
		for (int y = 0; y < k_CellCount; y++)
		{
			for (int x = 0; x < k_CellCount; x++)
			{
				const auto offset = glm::u16vec2(x, y);
				const auto cellPos = mapPos * static_cast<int>(k_CellCount) + static_cast<glm::ivec2>(offset);
				const auto& cell = GetCell(blockOffset + offset);
				if ((cellPos.y * resolution.x) + cellPos.x < static_cast<int>(data.size()))
				{
					data.at((cellPos.y * resolution.x) + cellPos.x) = cell.altitude;
				}
			}
		}
	}
	return data;
}

unsigned LandIsland::PWLayerCount() const
{
    return static_cast<unsigned>(_pwOriginalLayers.size()/(lnd::LNDMaterial::k_Width*lnd::LNDMaterial::k_Height));
}
std::filesystem::path LandIsland::PWLayerPath(unsigned layer) const
{
    const auto root=pw::Root();
    return root.empty()?std::filesystem::path{}:root/"terrain"/_pwLandscape/(pw::HexId(layer)+".png");
}
std::filesystem::path LandIsland::PWVegetationPath() const
{
    const auto p=PWTilingPath();
    return p.empty()?std::filesystem::path{}:p.parent_path()/"vegetation.cfg";
}
bool LandIsland::PWSaveVegetation(std::string& error)
{
    return pw::SaveVegetation(PWVegetationPath(),_pwVegetation,error);
}
bool LandIsland::PWReloadVegetation(std::string& error)
{
    if(!pw::LoadVegetation(PWVegetationPath(),_pwVegetation)){error="No valid saved island vegetation";return false;}
    error.clear();return true;
}
std::filesystem::path LandIsland::PWVegetationPresetDirectory() const
{
    const auto p=PWVegetationPath();
    return p.empty()?std::filesystem::path{}:p.parent_path()/"vegetation-presets";
}
std::filesystem::path LandIsland::PWTilingPath() const
{
    const auto root=pw::Root();
    return root.empty()?std::filesystem::path{}:root/"terrain"/_pwLandscape/"layer-tiling.cfg";
}
float LandIsland::PWLayerTiling(unsigned layer) const
{
    return layer<_pwTiling.size()&&layer<PWLayerCount()?_pwTiling[layer]:pw::kTerrainInherit;
}
bool LandIsland::PWSetLayerTiling(unsigned layer,float value,std::string& error)
{
    if(layer>=_pwTiling.size()||layer>=PWLayerCount()||!pw::ValidTerrainTiling(value))
    {error="Invalid terrain layer mapping";return false;}
    if(_pwTiling[layer]==value){error.clear();return true;}
    auto candidate=_pwTiling;candidate[layer]=value;
    if(!pw::SaveTerrainTiling(PWTilingPath(),candidate,error)) return false;
    _pwTiling=candidate;PWInvalidateVegetation();return true;
}
bool LandIsland::PWLayerReplaced(unsigned layer) const
{
    return layer<_pwAppliedLayers.size()&&_pwAppliedLayers[layer];
}
pw::Image LandIsland::PWLayerImage(unsigned layer,bool original) const
{
    if(layer>=PWLayerCount()) throw std::runtime_error("Terrain layer no longer available");
    constexpr auto w=lnd::LNDMaterial::k_Width,h=lnd::LNDMaterial::k_Height;
    if(!original&&PWLayerReplaced(layer))
    {
        pw::Image image;
        std::string error;
        if(!pw::ReadPNG(PWLayerPath(layer),image,error)||!pw::ValidTerrainDimensions(image.width,image.height))
            throw std::runtime_error("Saved terrain PNG unavailable; reload or restore it");
        return image.width==GetAlbedoArray().resolution.x?image:pw::ResizeRGBA(image,GetAlbedoArray().resolution.x);
    }
    return pw::ExpandTerrain(_pwOriginalLayers.data()+size_t(layer)*w*h,w,h,original?w:GetAlbedoArray().resolution.x);
}
graphics::Texture2dUniquePtr LandIsland::BuildPWArray(unsigned layer,const pw::Image* replacement,bool skip,std::vector<bool>& applied,std::vector<pw::Image>& albedoProxy) const
{
    const unsigned count=PWLayerCount();
    if(!pw::TerrainArraySize(count,256)) throw std::runtime_error("Terrain material array exceeds memory budget");
    std::vector<pw::Image> images(count);
    unsigned largest=256;
    applied.assign(count,false);
    for(unsigned i=0;i<count;++i)
    {
        if(i==layer&&skip) continue;
        if(i==layer&&replacement) images[i]=*replacement;
        else
        {
            const auto path=PWLayerPath(i);
            std::string error;
            if(!path.empty()) pw::ReadPNG(path,images[i],error);
            if(!error.empty()) SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW ignored {}: {}",path.string(),error);
        }
        if(!pw::ValidTerrainDimensions(images[i].width,images[i].height)){images[i]={};continue;}
        largest=std::max(largest,images[i].width);
        const auto cap=pw::TerrainArraySize(count,images[i].width);
        if(images[i].width>cap) images[i]=pw::ResizeRGBA(images[i],cap);
        applied[i]=true;
    }
    const unsigned size=pw::TerrainArraySize(count,largest);
    std::vector<uint8_t> pixels;
    pixels.reserve(size_t(count)*size*size*4);
    albedoProxy.clear();albedoProxy.reserve(count);
    constexpr auto w=lnd::LNDMaterial::k_Width,h=lnd::LNDMaterial::k_Height;
    for(unsigned i=0;i<count;++i)
    {
        auto& image=images[i];
        if(!applied[i]) image=pw::ExpandTerrain(_pwOriginalLayers.data()+size_t(i)*w*h,w,h,size);
        else if(image.width!=size) image=pw::ResizeRGBA(image,size);
        albedoProxy.push_back(pw::ResizeRGBA(image,32));
        pixels.insert(pixels.end(),image.rgba.begin(),image.rgba.end());
        image={};
    }
    return Locator::rendererInterface::value().CreateTexture2d("PW Landscape Materials",pixels,glm::u16vec2(size,size),
        static_cast<uint16_t>(count),TextureFormat::RGBA8,Wrapping::Repeat,Filter::TerrainMipmap);
}
bool LandIsland::PWChangeLayer(unsigned layer,const std::filesystem::path& source,PWLayerAction action,std::string& error)
{
    std::filesystem::path temp;
    try
    {
        if(layer>=PWLayerCount()) throw std::runtime_error("Terrain layer no longer available");
        const auto dest=PWLayerPath(layer);
        if(dest.empty()) throw std::runtime_error("Texture override directory is not configured");
        pw::Image image;
        const bool restore=action==PWLayerAction::Restore;
        if(!restore)
        {
            auto input=action==PWLayerAction::Reload?dest:source;
            if(input.empty()) throw std::runtime_error("Select a PNG file");
            if(action==PWLayerAction::Import&&std::filesystem::absolute(input).lexically_normal()!=std::filesystem::absolute(dest).lexically_normal())
            {
                if(!std::filesystem::is_regular_file(input)||std::filesystem::file_size(input)>64u*1024u*1024u)
                    throw std::runtime_error("PNG is missing or too large");
                std::filesystem::create_directories(dest.parent_path());
                temp=dest;temp+=".pw-import.tmp";
                std::filesystem::remove(temp);
                std::filesystem::copy_file(input,temp);
                input=temp;
            }
            if(!pw::ReadPNG(input,image,error)) throw std::runtime_error(error.empty()?"PNG not found":error);
            if(!pw::ValidTerrainDimensions(image.width,image.height)) throw std::runtime_error("Terrain PNG must be square, 64 to 2048 pixels");
        }
        std::vector<bool> applied;
        std::vector<pw::Image> proxy;
        auto candidate=BuildPWArray(layer,restore?nullptr:&image,restore,applied,proxy);
        if(!candidate) throw std::runtime_error("Terrain GPU upload failed; previous array retained");
        if(!temp.empty()) std::filesystem::rename(temp,dest);
        if(restore&&std::filesystem::exists(dest))
        {
            auto backup=dest;backup+=".disabled";
            for(unsigned i=1;std::filesystem::exists(backup);++i) backup=dest.string()+".disabled."+std::to_string(i);
            std::filesystem::rename(dest,backup);
        }
        _materialArray=std::move(candidate);
        _pwAppliedLayers=std::move(applied);
        _pwVegetationAlbedo=std::move(proxy);
        PWInvalidateVegetation();
        error.clear();
        return true;
    }
    catch(const std::exception& ex)
    {
        std::error_code ec;
        if(!temp.empty()) std::filesystem::remove(temp,ec);
        error=ex.what();return false;
    }
}

/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "RendererSdl3Gpu.h"

#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <array>
#include <limits>
#include <new>
#include <tuple>
#include <utility>
#include <vector>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

#include "3D/AllMeshes.h"
#include "3D/L3DMesh.h"
#include "3D/L3DSubMesh.h"
#include "3D/LandBlock.h"
#include "3D/LandIslandInterface.h"
#include "3D/OceanInterface.h"
#include "3D/SkyInterface.h"
#include "Camera/Camera.h"
#include "Debug/DebugGuiInterface.h"
#include "ECS/Components/Sprite.h"
#include "ECS/Components/Hand.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/RenderingSystemInterface.h"
#include "FrameBuffer.h"
#include "GraphicsHandleSdl3Gpu.h"
#include "IndexBuffer.h"
#include "Locator.h"
#include "Mesh.h"
#include "Profiler.h"
#include "Resources/ResourcesInterface.h"
#include "Texture2d.h"
#include "VertexBuffer.h"
#include "Resources/PWAutoLOD.h"
#include "Resources/PWObjImport.h"
#include "Resources/PWTextureOverrides.h"
#include <fstream>
#include "Resources/PWMipChain.h"
#include "Resources/PWShadowPolicy.h"
#include "EngineConfig.h"
#include "generated/shaders/post.slang.spv.h"
#include "generated/shaders/finalaa.slang.spv.h"
#include "generated/shaders/rain.slang.spv.h"
#include "generated/shaders/footprint.slang.spv.h"
#include "generated/shaders/line.slang.spv.h"
#include "generated/shaders/object.slang.spv.h"
#include "generated/shaders/sky.slang.spv.h"
#include "generated/shaders/sprite.slang.spv.h"
#include "generated/shaders/terrain.slang.spv.h"
#include "generated/shaders/vegetation.slang.spv.h"
#include "generated/shaders/water.slang.spv.h"

using namespace openblack::graphics;

namespace
{
enum class AdditiveBlend
{
	Disabled,
	Color,
	ColorAndAlpha,
};

struct MeshCamera
{
	glm::mat4 viewProjection;
	glm::vec4 islandExtent;
	glm::uvec4 offsets;
};

template <typename T, auto Release>
struct GpuResourceDeleter
{
	SDL_GPUDevice* device;
	void operator()(T* resource) const noexcept { Release(device, resource); }
};

template <typename T, auto Release>
using GpuResource = std::unique_ptr<T, GpuResourceDeleter<T, Release>>;

using TransferBuffer = GpuResource<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer>;
using GpuBuffer = GpuResource<SDL_GPUBuffer, SDL_ReleaseGPUBuffer>;
using GpuTexture = GpuResource<SDL_GPUTexture, SDL_ReleaseGPUTexture>;
using GpuFence = GpuResource<SDL_GPUFence, SDL_ReleaseGPUFence>;
using GpuSampler = GpuResource<SDL_GPUSampler, SDL_ReleaseGPUSampler>;

TransferBuffer CreateTransferBuffer(SDL_GPUDevice* device, std::span<const uint8_t> memory)
{
	const SDL_GPUTransferBufferCreateInfo info = {
	    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
	    .size = static_cast<uint32_t>(memory.size_bytes()),
	};
	TransferBuffer transfer {SDL_CreateGPUTransferBuffer(device, &info), {device}};
	if (!transfer)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create upload buffer: {}", SDL_GetError());
		return transfer;
	}
	auto* mapped = SDL_MapGPUTransferBuffer(device, transfer.get(), false);
	if (mapped == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to map upload buffer: {}", SDL_GetError());
		return {nullptr, {device}};
	}
	std::memcpy(mapped, memory.data(), memory.size_bytes());
	SDL_UnmapGPUTransferBuffer(device, transfer.get());
	return transfer;
}

uint16_t ReadU16(const uint8_t* data)
{
	return static_cast<uint16_t>(data[0] | (data[1] << 8));
}

uint32_t ReadU32(const uint8_t* data)
{
	return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) | (static_cast<uint32_t>(data[2]) << 16) |
	       (static_cast<uint32_t>(data[3]) << 24);
}

std::array<uint8_t, 4> ExpandRgb565(uint16_t color)
{
	const auto r = static_cast<uint8_t>((color >> 11) & 0x1F);
	const auto g = static_cast<uint8_t>((color >> 5) & 0x3F);
	const auto b = static_cast<uint8_t>(color & 0x1F);
	return {static_cast<uint8_t>((r << 3) | (r >> 2)), static_cast<uint8_t>((g << 2) | (g >> 4)),
	        static_cast<uint8_t>((b << 3) | (b >> 2)), 0xFF};
}

// Decodes the 8 byte color part of a BC1/BC2/BC3 block into 16 RGBA texels
void DecodeColorBlock(const uint8_t* block, bool allowPunchThrough, std::array<std::array<uint8_t, 4>, 16>& texels)
{
	const auto c0 = ReadU16(block);
	const auto c1 = ReadU16(block + 2);
	std::array<std::array<uint8_t, 4>, 4> palette {ExpandRgb565(c0), ExpandRgb565(c1)};
	const bool fourColor = !allowPunchThrough || c0 > c1;
	for (size_t i = 0; i < 3; ++i)
	{
		const auto a = palette[0].at(i);
		const auto b = palette[1].at(i);
		if (fourColor)
		{
			palette[2].at(i) = static_cast<uint8_t>((2 * a + b) / 3);
			palette[3].at(i) = static_cast<uint8_t>((a + 2 * b) / 3);
		}
		else
		{
			palette[2].at(i) = static_cast<uint8_t>((a + b) / 2);
			palette[3].at(i) = 0;
		}
	}
	palette[2][3] = 0xFF;
	palette[3][3] = fourColor ? 0xFF : 0;
	const auto indices = ReadU32(block + 4);
	for (size_t i = 0; i < texels.size(); ++i)
	{
		texels.at(i) = palette.at((indices >> (2 * i)) & 0x3);
	}
}

// Mobile GPUs such as Mali cannot sample BC textures, so those are expanded to RGBA8 on upload
std::vector<uint8_t> DecodeBlockCompressed(SDL_GPUTextureFormat format, std::span<const uint8_t> memory, uint16_t width,
                                           uint16_t height, uint16_t layers)
{
	const size_t blockSize = format == SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM ? 8 : 16;
	const size_t blocksX = (width + 3) / 4;
	const size_t blocksY = (height + 3) / 4;
	const size_t layerStride = static_cast<size_t>(width) * height * 4;
	std::vector<uint8_t> result(layerStride * layers);
	std::array<std::array<uint8_t, 4>, 16> texels {};
	const auto* block = memory.data();
	for (size_t layer = 0; layer < layers; ++layer)
	{
		for (size_t by = 0; by < blocksY; ++by)
		{
			for (size_t bx = 0; bx < blocksX; ++bx, block += blockSize)
			{
				if (format == SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM)
				{
					DecodeColorBlock(block, true, texels);
				}
				else
				{
					DecodeColorBlock(block + 8, false, texels);
					if (format == SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM)
					{
						for (size_t i = 0; i < texels.size(); ++i)
						{
							const auto alpha = static_cast<uint8_t>((block[i / 2] >> (4 * (i % 2))) & 0xF);
							texels.at(i)[3] = static_cast<uint8_t>(alpha * 0x11);
						}
					}
					else
					{
						const auto a0 = block[0];
						const auto a1 = block[1];
						std::array<uint8_t, 8> alphas {a0, a1, 0, 0, 0, 0, 0, 0xFF};
						const size_t steps = a0 > a1 ? 7 : 5;
						for (size_t i = 1; i < steps; ++i)
						{
							alphas.at(i + 1) = static_cast<uint8_t>(((steps - i) * a0 + i * a1) / steps);
						}
						uint64_t indices = 0;
						for (size_t i = 0; i < 6; ++i)
						{
							indices |= static_cast<uint64_t>(block[2 + i]) << (8 * i);
						}
						for (size_t i = 0; i < texels.size(); ++i)
						{
							texels.at(i)[3] = alphas.at((indices >> (3 * i)) & 0x7);
						}
					}
				}
				for (size_t i = 0; i < texels.size(); ++i)
				{
					const size_t x = bx * 4 + i % 4;
					const size_t y = by * 4 + i / 4;
					if (x < width && y < height)
					{
						std::memcpy(&result[layer * layerStride + (y * width + x) * 4], texels.at(i).data(), 4);
					}
				}
			}
		}
	}
	return result;
}
} // namespace

void RendererSdl3Gpu::SdlGpuDeleter::operator()(SDL_GPUDevice* device) const noexcept
{
	if (device != nullptr)
	{
		if (window != nullptr)
		{
			SDL_ReleaseWindowFromGPUDevice(device, window);
		}
		SDL_DestroyGPUDevice(device);
	}
}

SDL_GPUGraphicsPipeline* CreatePipeline(SDL_GPUDevice* device, SDL_GPUTextureFormat targetFormat,
                                        const SDL_GPUShaderCreateInfo& vertexShaderCreateinfo,
                                        const SDL_GPUShaderCreateInfo& fragmentShaderCreateinfo,
                                        const SDL_GPUVertexInputState& vertexInputState,
                                        SDL_GPUTextureFormat depthStencilFormat = SDL_GPU_TEXTUREFORMAT_INVALID,
                                        bool alphaBlend = false, SDL_GPUCullMode cullMode = SDL_GPU_CULLMODE_NONE,
                                        bool depthWrite = true, AdditiveBlend additiveBlend = AdditiveBlend::Disabled,
                                        SDL_GPUPrimitiveType primitiveType = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST)
{

	const SDL_GPUColorTargetDescription colorTargetDescriptions = {
	    .format = targetFormat,
	    .blend_state =
	        {
	            .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
	            .dst_color_blendfactor = additiveBlend != AdditiveBlend::Disabled ? SDL_GPU_BLENDFACTOR_ONE
	                                                                              : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
	            .color_blend_op = SDL_GPU_BLENDOP_ADD,
	            .src_alpha_blendfactor =
	                additiveBlend == AdditiveBlend::ColorAndAlpha ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE,
	            .dst_alpha_blendfactor = additiveBlend == AdditiveBlend::ColorAndAlpha
	                                         ? SDL_GPU_BLENDFACTOR_ONE
	                                         : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
	            .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
	            .enable_blend = alphaBlend,
	            .enable_color_write_mask = false,
	        },
	};

	const GpuResource<SDL_GPUShader, SDL_ReleaseGPUShader> vs {SDL_CreateGPUShader(device, &vertexShaderCreateinfo), {device}};
	if (!vs)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create vertex shader: {}", SDL_GetError());
		return nullptr;
	}
	const GpuResource<SDL_GPUShader, SDL_ReleaseGPUShader> fs {SDL_CreateGPUShader(device, &fragmentShaderCreateinfo),
	                                                           {device}};
	if (!fs)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create fragment shader: {}", SDL_GetError());
		return nullptr;
	}
	const SDL_GPUGraphicsPipelineCreateInfo createInfo = {
	    .vertex_shader = vs.get(),
	    .fragment_shader = fs.get(),
	    .vertex_input_state = vertexInputState,
	    .primitive_type = primitiveType,
	    .rasterizer_state =
	        {
	            .cull_mode = cullMode,
	            .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE,
	            .enable_depth_bias = false,
	            .enable_depth_clip = true,
	        },
	    .multisample_state =
	        {
	            .sample_count = SDL_GPU_SAMPLECOUNT_1,
	            .sample_mask = 0,
	            .enable_mask = false,
	        },
	    .depth_stencil_state =
	        {
	            .compare_op = SDL_GPU_COMPAREOP_GREATER,
	            .enable_depth_test = depthStencilFormat != SDL_GPU_TEXTUREFORMAT_INVALID,
	            .enable_depth_write = depthWrite && depthStencilFormat != SDL_GPU_TEXTUREFORMAT_INVALID,
	        },
	    .target_info =
	        {
	            .color_target_descriptions = &colorTargetDescriptions,
	            .num_color_targets = 1,
	            .depth_stencil_format = depthStencilFormat,
	            .has_depth_stencil_target = depthStencilFormat != SDL_GPU_TEXTUREFORMAT_INVALID,
	        },
	};
	auto* result = SDL_CreateGPUGraphicsPipeline(device, &createInfo);
	if (result == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create graphics pipeline: {}", SDL_GetError());
	}
	return result;
}

void RendererSdl3Gpu::Pipelines::Release(SDL_GPUDevice* device) noexcept
{
	const auto release = [device](SDL_GPUGraphicsPipeline*& pipeline) {
		if (pipeline != nullptr)
		{
			SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
			pipeline = nullptr;
		}
	};
	release(sky);
	release(water);
	release(terrain);
	release(sprites);
	release(footprints);
	release(lines);
    release(rain);
	for (auto& pipeline : objects)
	{
		release(pipeline);
	}
	for (auto& pipeline : vegetation)
	{
		release(pipeline);
	}
}

std::unique_ptr<RendererInterface> RendererSdl3Gpu::Create(bool vsync) noexcept
{
	const bool debugMode =
#ifdef OPENBLACK_DEBUG
	    true;
#else
	    false;
#endif
	const SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
	SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, debugMode);
	SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan");
	SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
	auto gpuDevice = std::unique_ptr<SDL_GPUDevice, SdlGpuDeleter> {SDL_CreateGPUDeviceWithProperties(props), {}};
	SDL_DestroyProperties(props);
	if (gpuDevice == nullptr)
	{
		SPDLOG_LOGGER_CRITICAL(spdlog::get("graphics"), "Failed to create SDL3 GPU device: {}", SDL_GetError());
		return nullptr;
	}

	const auto& window = Locator::windowing::value();

	if (!SDL_ClaimWindowForGPUDevice(gpuDevice.get(), reinterpret_cast<SDL_Window*>(window.GetHandle())))
	{
		SPDLOG_LOGGER_CRITICAL(spdlog::get("graphics"), "Failed to claim window for GPU device: {}", SDL_GetError());
		return nullptr;
	}
	auto* sdlWindow = static_cast<SDL_Window*>(window.GetHandle());
	gpuDevice.get_deleter().window = sdlWindow;
	const auto presentMode =
	    !vsync && SDL_WindowSupportsGPUPresentMode(gpuDevice.get(), sdlWindow, SDL_GPU_PRESENTMODE_IMMEDIATE)
	        ? SDL_GPU_PRESENTMODE_IMMEDIATE
	        : SDL_GPU_PRESENTMODE_VSYNC;
	if (!SDL_SetGPUSwapchainParameters(gpuDevice.get(), sdlWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, presentMode))
	{
		SPDLOG_LOGGER_CRITICAL(spdlog::get("graphics"), "Failed to configure swapchain: {}", SDL_GetError());
		return nullptr;
	}

	std::array<Pipelines, static_cast<size_t>(RenderPass::_count)> pipelines {};
	const auto depthFormat = GetSupportedDepthStencilFormat(gpuDevice.get(), TextureFormat::Depth24Stencil8);
	const auto mainColorFormat = SDL_GetGPUSwapchainTextureFormat(gpuDevice.get(), sdlWindow);
	auto& main = pipelines[static_cast<size_t>(RenderPass::Main)];
	main = {
	    .sky = CreatePipeline(gpuDevice.get(), mainColorFormat, k_SkyVertexShaderCreateInfo, k_SkyFragmentShaderCreateInfo,
	                          k_SkyVertexInputStateByVertex, depthFormat),
	    .water = CreatePipeline(gpuDevice.get(), mainColorFormat, k_WaterVertexShaderCreateInfo,
	                            k_WaterFragmentShaderCreateInfo, k_WaterVertexInputStateByVertex, depthFormat),
	    .terrain =
	        CreatePipeline(gpuDevice.get(), mainColorFormat, k_TerrainVertexShaderCreateInfo, k_TerrainFragmentShaderCreateInfo,
	                       k_TerrainVertexInputStateByVertex, depthFormat, true, SDL_GPU_CULLMODE_BACK),
	    .sprites = CreatePipeline(gpuDevice.get(), mainColorFormat, k_SpriteVertexShaderCreateInfo,
	                              k_SpriteFragmentShaderCreateInfo, k_SpriteVertexInputStateByVertex, depthFormat, true,
	                              SDL_GPU_CULLMODE_NONE, false, AdditiveBlend::ColorAndAlpha),
	    .lines = CreatePipeline(gpuDevice.get(), mainColorFormat, k_LineVertexShaderCreateInfo, k_LineFragmentShaderCreateInfo,
	                            k_LineVertexInputStateByVertex, depthFormat, false, SDL_GPU_CULLMODE_NONE, true,
	                            AdditiveBlend::Disabled, SDL_GPU_PRIMITIVETYPE_LINELIST),
	};
	main.rain=CreatePipeline(gpuDevice.get(),mainColorFormat,k_RainVertexShaderCreateInfo,k_RainFragmentShaderCreateInfo,
        k_RainVertexInputStateByVertex,depthFormat,true,SDL_GPU_CULLMODE_NONE,false,AdditiveBlend::ColorAndAlpha);
	auto& reflection = pipelines[static_cast<size_t>(RenderPass::Reflection)];
	reflection.sky = CreatePipeline(gpuDevice.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, k_SkyVertexShaderCreateInfo,
	                                k_SkyFragmentShaderCreateInfo, k_SkyVertexInputStateByVertex, depthFormat);
	reflection.terrain = CreatePipeline(gpuDevice.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, k_TerrainVertexShaderCreateInfo,
	                                    k_TerrainFragmentShaderCreateInfo, k_TerrainVertexInputStateByVertex, depthFormat, true,
	                                    SDL_GPU_CULLMODE_FRONT);
	reflection.sprites = CreatePipeline(gpuDevice.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, k_SpriteVertexShaderCreateInfo,
	                                    k_SpriteFragmentShaderCreateInfo, k_SpriteVertexInputStateByVertex, depthFormat, true,
	                                    SDL_GPU_CULLMODE_NONE, false, AdditiveBlend::ColorAndAlpha);
	auto& footprints = pipelines[static_cast<size_t>(RenderPass::Footprint)].footprints;
	footprints = CreatePipeline(gpuDevice.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, k_FootprintVertexShaderCreateInfo,
	                            k_FootprintFragmentShaderCreateInfo, k_FootprintVertexInputStateByVertex,
	                            SDL_GPU_TEXTUREFORMAT_INVALID, true, SDL_GPU_CULLMODE_BACK, false);
	bool meshPipelinesValid = true;
	for (auto viewId : {RenderPass::Main, RenderPass::Reflection})
	{
		auto& pass = pipelines.at(static_cast<size_t>(viewId));
		const auto format = viewId == RenderPass::Main ? mainColorFormat : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
		for (size_t blend = 0; blend < 3; ++blend)
		{
			for (size_t depthWrite = 0; depthWrite < 2; ++depthWrite)
			{
				auto*& pipeline = pass.objects.at(blend * 2 + depthWrite);
				pipeline =
				    CreatePipeline(gpuDevice.get(), format, k_ObjectVertexShaderCreateInfo, k_ObjectFragmentShaderCreateInfo,
				                   k_ObjectVertexInputStateByVertex, depthFormat, blend != 0, SDL_GPU_CULLMODE_NONE,
				                   depthWrite != 0, blend == 2 ? AdditiveBlend::Color : AdditiveBlend::Disabled);
				meshPipelinesValid &= pipeline != nullptr;
				auto*& treePipeline = pass.vegetation.at(blend * 2 + depthWrite);
				treePipeline = CreatePipeline(gpuDevice.get(), format, k_VegetationVertexShaderCreateInfo,
				                              k_VegetationFragmentShaderCreateInfo, k_VegetationVertexInputStateByVertex,
				                              depthFormat, blend != 0, SDL_GPU_CULLMODE_NONE, depthWrite != 0,
				                              blend == 2 ? AdditiveBlend::Color : AdditiveBlend::Disabled);
				meshPipelinesValid &= treePipeline != nullptr;
			}
		}
	}
	auto& viewer = pipelines[static_cast<size_t>(RenderPass::MeshViewer)];
	viewer.lines = CreatePipeline(gpuDevice.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, k_LineVertexShaderCreateInfo,
	                              k_LineFragmentShaderCreateInfo, k_LineVertexInputStateByVertex, depthFormat, false,
	                              SDL_GPU_CULLMODE_NONE, true, AdditiveBlend::Disabled, SDL_GPU_PRIMITIVETYPE_LINELIST);
	const std::array requiredPipelines {main.sky,       main.water,         main.terrain,       main.sprites, main.lines,
	                                    reflection.sky, reflection.terrain, reflection.sprites, footprints,   viewer.lines};
	if (std::ranges::any_of(requiredPipelines, [](const auto* pipeline) { return pipeline == nullptr; }) || !meshPipelinesValid)
	{
		for (auto& pass : pipelines)
		{
			pass.Release(gpuDevice.get());
		}
		return nullptr;
	}

	auto renderer = std::unique_ptr<RendererSdl3Gpu> {new (std::nothrow) RendererSdl3Gpu(std::move(gpuDevice), pipelines)};
	if (renderer == nullptr)
	{
		SPDLOG_LOGGER_CRITICAL(spdlog::get("graphics"), "Failed to allocate RendererSdl3Gpu");
		return nullptr;
	}
	{
		struct Vertex
		{
			glm::vec2 position;
		};
		static constexpr std::array<Vertex, 6> k_Vertices {{{{-1, -1}}, {{1, 1}}, {{-1, 1}}, {{-1, -1}}, {{1, -1}}, {{1, 1}}}};
		VertexDecl decl;
		decl.emplace_back(VertexAttrib::Attribute::Position, 2, VertexAttrib::Type::Float);
		const auto bytes = std::span<const uint8_t> {reinterpret_cast<const uint8_t*>(k_Vertices.data()), sizeof(k_Vertices)};
		auto buffer = renderer->CreateVertexBuffer("Sprite quad", bytes, decl);
		if (!buffer)
		{
			return nullptr;
		}
		renderer->_spriteQuad = std::make_unique<Mesh>(std::move(buffer));
	}

	const std::array<uint8_t, 4> white {255, 255, 255, 255};
	renderer->_whiteTexture = renderer->CreateTexture2d("Untextured objects", white, {1, 1}, 1, TextureFormat::RGBA8,
	                                                    Wrapping::ClampEdge, Filter::Nearest);
	if (!renderer->_whiteTexture)
	{
		return nullptr;
	}
	renderer->_postPipeline=CreatePipeline(renderer->_gpuDevice.get(),mainColorFormat,k_PostVertexShaderCreateInfo,
	    k_PostFragmentShaderCreateInfo,k_PostVertexInputStateByVertex);
	if(!renderer->_postPipeline) SPDLOG_LOGGER_WARN(spdlog::get("graphics"),"PW post-processing unavailable; using direct rendering");
    renderer->_finalAAPipeline=CreatePipeline(renderer->_gpuDevice.get(),mainColorFormat,k_FinalaaVertexShaderCreateInfo,
        k_FinalaaFragmentShaderCreateInfo,k_FinalaaVertexInputStateByVertex);
    if(!renderer->_finalAAPipeline) SPDLOG_LOGGER_WARN(spdlog::get("graphics"),"PW final AA unavailable; using legacy FXAA");

	{
		auto* device=renderer->_gpuDevice.get();
		constexpr auto format=SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
		if(SDL_GPUTextureSupportsFormat(device,format,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_COLOR_TARGET|SDL_GPU_TEXTUREUSAGE_SAMPLER))
		{
			auto& hdr=renderer->_hdrPipelines;
			hdr = {
	    .sky = CreatePipeline(device, format, k_SkyVertexShaderCreateInfo, k_SkyFragmentShaderCreateInfo,
	                          k_SkyVertexInputStateByVertex, depthFormat),
	    .water = CreatePipeline(device, format, k_WaterVertexShaderCreateInfo,
	                            k_WaterFragmentShaderCreateInfo, k_WaterVertexInputStateByVertex, depthFormat),
	    .terrain =
	        CreatePipeline(device, format, k_TerrainVertexShaderCreateInfo, k_TerrainFragmentShaderCreateInfo,
	                       k_TerrainVertexInputStateByVertex, depthFormat, true, SDL_GPU_CULLMODE_BACK),
	    .sprites = CreatePipeline(device, format, k_SpriteVertexShaderCreateInfo,
	                              k_SpriteFragmentShaderCreateInfo, k_SpriteVertexInputStateByVertex, depthFormat, true,
	                              SDL_GPU_CULLMODE_NONE, false, AdditiveBlend::ColorAndAlpha),
	    .lines = CreatePipeline(device, format, k_LineVertexShaderCreateInfo, k_LineFragmentShaderCreateInfo,
	                            k_LineVertexInputStateByVertex, depthFormat, false, SDL_GPU_CULLMODE_NONE, true,
	                            AdditiveBlend::Disabled, SDL_GPU_PRIMITIVETYPE_LINELIST),
	};
			hdr.rain=CreatePipeline(device,format,k_RainVertexShaderCreateInfo,k_RainFragmentShaderCreateInfo,
                k_RainVertexInputStateByVertex,depthFormat,true,SDL_GPU_CULLMODE_NONE,false,AdditiveBlend::ColorAndAlpha);
            bool meshPipelinesValid=true;
					for (size_t blend = 0; blend < 3; ++blend)
		{
			for (size_t depthWrite = 0; depthWrite < 2; ++depthWrite)
			{
				auto*& pipeline = hdr.objects.at(blend * 2 + depthWrite);
				pipeline =
				    CreatePipeline(device, format, k_ObjectVertexShaderCreateInfo, k_ObjectFragmentShaderCreateInfo,
				                   k_ObjectVertexInputStateByVertex, depthFormat, blend != 0, SDL_GPU_CULLMODE_NONE,
				                   depthWrite != 0, blend == 2 ? AdditiveBlend::Color : AdditiveBlend::Disabled);
				meshPipelinesValid &= pipeline != nullptr;
				auto*& treePipeline = hdr.vegetation.at(blend * 2 + depthWrite);
				treePipeline = CreatePipeline(device, format, k_VegetationVertexShaderCreateInfo,
				                              k_VegetationFragmentShaderCreateInfo, k_VegetationVertexInputStateByVertex,
				                              depthFormat, blend != 0, SDL_GPU_CULLMODE_NONE, depthWrite != 0,
				                              blend == 2 ? AdditiveBlend::Color : AdditiveBlend::Disabled);
				meshPipelinesValid &= treePipeline != nullptr;
			}
		}
			renderer->_hdrAvailable=meshPipelinesValid&&hdr.sky&&hdr.water&&hdr.terrain&&hdr.sprites&&hdr.lines;
			if(!renderer->_hdrAvailable) hdr.Release(device);
		}
		if(!renderer->_hdrAvailable) SPDLOG_LOGGER_INFO(spdlog::get("graphics"),"PW HDR target unavailable; using SDR scene target");
	}
	return renderer;
}

RendererSdl3Gpu::RendererSdl3Gpu(std::unique_ptr<SDL_GPUDevice, SdlGpuDeleter>&& device,
                                 const std::array<Pipelines, static_cast<size_t>(RenderPass::_count)>& pipelines) noexcept
    : _gpuDevice(std::move(device))
    , _pipelines(pipelines)
{
}

RendererSdl3Gpu::~RendererSdl3Gpu() noexcept
{
	_postScene.reset();
    _finalAAScene.reset();
    if(_finalAAPipeline) SDL_ReleaseGPUGraphicsPipeline(_gpuDevice.get(),_finalAAPipeline);
	_shadowColor.reset();
	if(_shadowDepth) SDL_ReleaseGPUTexture(_gpuDevice.get(),_shadowDepth);
	_hdrPipelines.Release(_gpuDevice.get());
	if(_postPipeline) SDL_ReleaseGPUGraphicsPipeline(_gpuDevice.get(),_postPipeline);
	for (auto* fence : _pendingUploads)
	{
		SDL_ReleaseGPUFence(_gpuDevice.get(), fence);
	}
	if (_sceneMatrices != nullptr)
	{
		SDL_ReleaseGPUBuffer(_gpuDevice.get(), _sceneMatrices);
	}
	if (_depthStencil != nullptr)
	{
		SDL_ReleaseGPUTexture(_gpuDevice.get(), _depthStencil);
	}
	for (auto& pass : _pipelines)
	{
		pass.Release(_gpuDevice.get());
	}
}

bool RendererSdl3Gpu::ResizeDepthStencil(glm::uvec2 resolution) noexcept
{
	if (_depthStencil != nullptr && _depthStencilResolution == resolution)
	{
		return true;
	}
	const auto format=GetSupportedDepthStencilFormat(_gpuDevice.get(),TextureFormat::Depth24Stencil8);
	const auto sampledUsage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET|SDL_GPU_TEXTUREUSAGE_SAMPLER;
	const bool sampleable=SDL_GPUTextureSupportsFormat(_gpuDevice.get(),format,SDL_GPU_TEXTURETYPE_2D,sampledUsage);
	SDL_GPUTextureCreateInfo info {
	    .type = SDL_GPU_TEXTURETYPE_2D,
	    .format = format,
	    .usage = sampleable ? sampledUsage : SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
	    .width = resolution.x,
	    .height = resolution.y,
	    .layer_count_or_depth = 1,
	    .num_levels = 1,
	    .sample_count = SDL_GPU_SAMPLECOUNT_1,
	};
	auto* texture = SDL_CreateGPUTexture(_gpuDevice.get(), &info);
	bool sampled=sampleable;
	if(!texture && sampleable)
	{
		info.usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
		texture=SDL_CreateGPUTexture(_gpuDevice.get(),&info);
		sampled=false;
	}
	if (texture == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create main depth/stencil target: {}", SDL_GetError());
		return false;
	}
	SDL_SetGPUTextureName(_gpuDevice.get(), texture, "Main_depthStencil");
	if (_depthStencil != nullptr)
	{
		SDL_ReleaseGPUTexture(_gpuDevice.get(), _depthStencil);
	}
	_depthStencil = texture;
	_depthSampleable=sampled;
	_depthStencilResolution = resolution;
	return true;
}

bool RendererSdl3Gpu::PrepareShadowTarget(unsigned size,TextureFormat colorFormat) noexcept
{
	if(_shadowColor&&_shadowDepth&&_shadowColor->resolution.x==size&&_shadowColor->colorFormat==colorFormat) return true;
	_shadowColor.reset();
	if(_shadowDepth) {SDL_ReleaseGPUTexture(_gpuDevice.get(),_shadowDepth);_shadowDepth=nullptr;}
	if(!size) return false;
	const auto depthFormat=GetSupportedDepthStencilFormat(_gpuDevice.get(),TextureFormat::Depth24Stencil8);
	const auto usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET|SDL_GPU_TEXTUREUSAGE_SAMPLER;
	if(!SDL_GPUTextureSupportsFormat(_gpuDevice.get(),depthFormat,SDL_GPU_TEXTURETYPE_2D,usage)) return false;
	const SDL_GPUTextureCreateInfo info{
	    .type=SDL_GPU_TEXTURETYPE_2D,.format=depthFormat,.usage=usage,
	    .width=size,.height=size,.layer_count_or_depth=1,.num_levels=1,.sample_count=SDL_GPU_SAMPLECOUNT_1
	};
	_shadowDepth=SDL_CreateGPUTexture(_gpuDevice.get(),&info);
	if(!_shadowDepth) return false;
	SDL_SetGPUTextureName(_gpuDevice.get(),_shadowDepth,"PW directional shadow depth");
	// Reuse the existing opaque/alpha-tested scene pipelines for the first pass.
	_shadowColor=CreateFrameBuffer("PW shadow scratch color",glm::u16vec2(size,size),colorFormat,std::nullopt);
	if(!_shadowColor)
	{
		SDL_ReleaseGPUTexture(_gpuDevice.get(),_shadowDepth);_shadowDepth=nullptr;
		return false;
	}
	return true;
}

void RendererSdl3Gpu::PrepareFoamTexture() noexcept
{
    auto& cfg=Locator::config::value();
    if(!cfg.pwShoreFoam||!cfg.pwFoamTextured||cfg.pwOriginalComparison)return;
    if(_pwFoamAttempted&&_pwFoamReload==cfg.pwFoamReload&&_pwFoamOverride==cfg.pwFoamUseOverride)return;
    _pwFoamAttempted=true;_pwFoamReload=cfg.pwFoamReload;_pwFoamOverride=cfg.pwFoamUseOverride;
    try {
        const auto root=pw::Root();
        const auto custom=root.empty()?std::filesystem::path{}:root/"water"/"foam.png";
        const char* env=std::getenv("PW_FOAM_DEFAULT");
        const auto bundled=env&&*env?std::filesystem::path(env):std::filesystem::path("../share/pw/water/Foam2.png");
        std::string error,customError;
        auto load=[&](const std::filesystem::path& path){
            pw::Image im;
            if(!pw::ReadPNG(path,im,error,2048)||im.width!=im.height){if(error.empty())error="Missing or non-square PNG";return false;}
            // Data mipmaps preserve mask intensity rather than treating it as sRGB colour.
            auto candidate=CreateTexture2d("PW foam mask",im.rgba,glm::u16vec2(im.width,im.height),1,
                TextureFormat::RGBA8,Wrapping::Repeat,Filter::LinearDataMipmap);
            if(!candidate){error="GPU upload failed";return false;}
            _pwFoamTexture=std::move(candidate);
            return true;
        };
        if(cfg.pwFoamUseOverride&&!custom.empty()&&std::filesystem::exists(custom)){
            if(load(custom)){cfg.pwFoamTextureStatus="Custom foam.png loaded";return;}
            customError=error;
        }
        if(load(bundled)){
            cfg.pwFoamTextureStatus=customError.empty()?"Crest Foam2 loaded (MIT)":("Custom rejected: "+customError+"; using Crest");
            return;
        }
        _pwFoamTexture.reset();cfg.pwFoamTextureStatus="Foam texture unavailable; procedural fallback";
    }catch(const std::exception& e){_pwFoamTexture.reset();cfg.pwFoamTextureStatus=e.what();}
}

float RendererSdl3Gpu::WeatherLight() const noexcept
{
    return _pwWeather.active?1.0f-0.55f*_pwWeather.sample.darkness:1.0f;
}
float RendererSdl3Gpu::WeatherWetness() const noexcept
{
    const auto& cfg=Locator::config::value();
    return _pwWeather.active&&cfg.pwWetSurfaces?_pwStorm.wetness*cfg.pwWetnessStrength:0.0f;
}
void RendererSdl3Gpu::UpdateWeather() noexcept
{
    auto& cfg=Locator::config::value();
    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const float dt=_pwWeatherLastTime>0?float(std::clamp(now-_pwWeatherLastTime,0.0,0.25)):0.0f;
    _pwWeatherLastTime=now;
    const bool enabled=cfg.pwWeatherEnabled&&!cfg.pwOriginalComparison;
    if(enabled&&!_pwCloudAttempted){
        _pwCloudAttempted=true;
        try {
            auto pixels=pw::BuildCloudNoise();
            _pwCloudNoise=CreateTexture2d("PW periodic cloud noise",pixels,{256,256},1,
                TextureFormat::RGBA8,Wrapping::Repeat,Filter::LinearDataMipmap);
        }catch(const std::exception& e){
            SPDLOG_LOGGER_WARN(spdlog::get("graphics"),"PW cloud texture unavailable: {}",e.what());
        }
    }
    _pwWeather.Update(dt,enabled,cfg.pwWeatherAutomatic,cfg.pwWeatherPreset,uint32_t(cfg.pwWeatherSeed),
        cfg.pwWeatherTransition,cfg.pwWeatherInterval);
    if(cfg.pwWeatherApplyNow!=_pwWeatherApplyNow){_pwWeatherApplyNow=cfg.pwWeatherApplyNow;_pwWeather.Advance(cfg.pwWeatherTransition);}
    const float angle=cfg.pwWeatherWindAngle*0.0174532925f;
    if(enabled){
        const float rate=dt*cfg.pwCloudSpeed*(0.0015f+0.007f*_pwWeather.sample.wind);
        _pwCloudOffset+=glm::vec2(std::cos(angle),std::sin(angle))*rate;
        _pwCloudOffset=glm::vec2(_pwCloudOffset.x-std::floor(_pwCloudOffset.x),_pwCloudOffset.y-std::floor(_pwCloudOffset.y));
    }
    const bool test=cfg.pwTestLightning!=_pwTestLightning;
    _pwTestLightning=cfg.pwTestLightning;
    const bool thunder=_pwStorm.Update(dt,enabled,_pwWeather.sample.rain,_pwWeather.sample.rain*_pwWeather.sample.wind,
        cfg.pwLightning,uint32_t(cfg.pwWeatherSeed),test);
    if(thunder&&cfg.pwThunder)++cfg.pwThunderEvent;
    cfg.pwSurfaceWetness=WeatherWetness();
    cfg.pwWeatherCurrentTarget=_pwWeather.target;
    cfg.pwWeatherCoverage=_pwWeather.sample.coverage;cfg.pwWeatherWind=_pwWeather.sample.wind;cfg.pwWeatherRain=_pwWeather.sample.rain;
    cfg.pwWeatherCloudReady=bool(_pwCloudNoise);
}

void RendererSdl3Gpu::UpdateRain(const DrawSceneDesc& desc) noexcept
{
    auto& cfg=Locator::config::value();
    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const float dt=_pwRainLastTime>0?float(std::clamp(now-_pwRainLastTime,0.0,0.25)):0.0f;
    _pwRainLastTime=now;
    const float amount=_pwWeather.active?_pwWeather.sample.rain:0;
    cfg.pwRainStreakCount=cfg.pwRainSplashCount=0;
    if(amount<0.002f||!desc.camera||!desc.drawIsland||!Locator::terrainSystem::has_value()){
        _pwSplashes={};_pwSplashAccumulator=0;return;
    }
    _pwRainClock=std::fmod(_pwRainClock+dt,4096.0);
    cfg.pwRainStreakCount=cfg.pwRainStreaks?pw::RainStreakCount(amount,cfg.pwRainDensity):0;
    const auto& island=Locator::terrainSystem::value();
    const auto rev=island.PWVegetationRevision();
    if(rev!=_pwRainIslandRevision){_pwRainIslandRevision=rev;_pwSplashes={};_pwSplashAccumulator=0;}
    for(auto& s:_pwSplashes)s.age+=dt;
    if(!cfg.pwRainSplashes){_pwSplashes={};_pwSplashAccumulator=0;return;}
    const auto& cam=*desc.camera;
    const auto eye=cam.GetOrigin(Camera::Interpolation::Current);
    const auto center=cam.GetFocus(Camera::Interpolation::Current);
    const glm::vec2 focus(center.x,center.z);
    const auto viewProjection=cam.GetProjectionMatrix()*cam.GetViewMatrix(Camera::Interpolation::Current);
    const float radius=std::clamp(cfg.pwSplashRadius,15.0f,90.0f);
    _pwSplashAccumulator=std::min(12.0f,_pwSplashAccumulator+dt*180.0f*amount*std::clamp(cfg.pwSplashDensity,0.0f,1.0f));
    const unsigned attempts=unsigned(_pwSplashAccumulator);
    _pwSplashAccumulator-=attempts;
    if(attempts){
        // Only look for blocks when a spawn is due. Sample their exact rendered triangles.
        const float blockSize=LandIslandInterface::k_CellSize*LandIslandInterface::k_CellCount;
        std::array<const LandBlock*,16> near{};unsigned count=0;
        for(const auto& b:island.GetBlocks()){
            const auto map=b.GetMapPosition();
            const auto q=glm::clamp(focus,map,map+glm::vec2(blockSize));
            const auto delta=q-focus;
            if(glm::dot(delta,delta)<radius*radius&&count<near.size())near[count++]=&b;
        }
        for(unsigned j=0;j<attempts&&count;++j){
            auto free=std::find_if(_pwSplashes.begin(),_pwSplashes.end(),[](const auto& v){return v.age>=v.lifetime;});
            if(free==_pwSplashes.end())break;
            // Retry only a bounded number of random candidates; never simulate all drops.
            for(unsigned retry=0;retry<10;++retry){
                const uint32_t seed=pw::WeatherHash(++_pwSplashSeed);
                const float angle=pw::WeatherRandom(seed+1)*6.2831853f;
                const float distance=radius*std::sqrt(pw::WeatherRandom(seed+2));
                const glm::vec2 at=focus+glm::vec2(std::cos(angle),std::sin(angle))*distance;
                const LandBlock* block=nullptr;
                for(unsigned k=0;k<count;++k){
                    const auto map=near[k]->GetMapPosition();
                    if(at.x>=map.x&&at.y>=map.y&&at.x<map.x+blockSize&&at.y<map.y+blockSize){block=near[k];break;}
                }
                if(!block)continue;
                const auto local=at-block->GetMapPosition();
                bool placed=false;
                for(const auto& tri:block->PWVegetationTriangles()){
                    if(!tri.dry)continue;
                    const glm::vec2 a(tri.positions[0].x,tri.positions[0].z),b(tri.positions[1].x,tri.positions[1].z),c(tri.positions[2].x,tri.positions[2].z);
                    const auto ab=b-a,ac=c-a,q=local-a;
                    const float det=ab.x*ac.y-ab.y*ac.x;
                    if(std::abs(det)<0.001f)continue;
                    const float u=(q.x*ac.y-q.y*ac.x)/det,v=(ab.x*q.y-ab.y*q.x)/det;
                    if(u<0||v<0||u+v>1)continue;
                    auto normal=glm::normalize(glm::cross(tri.positions[1]-tri.positions[0],tri.positions[2]-tri.positions[0]));
                    if(normal.y<0)normal=-normal;if(normal.y<0.60f)break;
                    const float y=tri.positions[0].y*(1-u-v)+tri.positions[1].y*u+tri.positions[2].y*v;
                    const glm::vec3 pos(at.x,y,at.y);
                    const auto clip=viewProjection*glm::vec4(pos,1);
                    if(clip.w<=0||std::abs(clip.x)>clip.w||std::abs(clip.y)>clip.w)break;
                    const float size=std::clamp(glm::length(pos-eye)*0.010f,0.55f,1.35f)*(0.8f+0.4f*pw::WeatherRandom(seed+4));
                    *free={pos+normal*0.22f,normal,0,0.42f+0.28f*pw::WeatherRandom(seed+3),size};
                    placed=true;break;
                }
                if(placed)break;
            }
        }
    }
    for(const auto& s:_pwSplashes)if(s.age<s.lifetime)++cfg.pwRainSplashCount;
}
void RendererSdl3Gpu::DrawRain(SDL_GPUCommandBuffer* commandBuffer,SDL_GPURenderPass* pass,SDL_GPUGraphicsPipeline* pipeline,const Camera& cam) const
{
    if(!pipeline||!_pwWeather.active||_pwWeather.sample.rain<0.002f)return;
    const auto& cfg=Locator::config::value();
    const auto view=cam.GetViewMatrix(Camera::Interpolation::Current);
    const auto projection=cam.GetProjectionMatrix();
    const auto inverse=glm::inverse(view);
    struct RainData {
        glm::mat4 viewProjection;
        glm::vec4 right,up,mode;
        std::array<glm::vec4,96> centers,attributes;
    } data{};
    data.viewProjection=projection*view;data.right=inverse[0];data.up=inverse[1];
    const float day=Locator::skySystem::has_value()?Locator::skySystem::value().GetCurrentSkyType()*0.5f:1;
    const float amount=_pwWeather.sample.rain;
    const float angle=cfg.pwWeatherWindAngle*0.0174532925f;
    const glm::vec3 wind(std::cos(angle),0,std::sin(angle));
    const auto eye=cam.GetOrigin(Camera::Interpolation::Current);
    const auto focus=cam.GetFocus(Camera::Interpolation::Current);
    // Fixed world cells are seeded by their coordinates, not the screen or camera.
    const auto anchor=glm::mix(eye,focus,0.32f);
    const glm::ivec3 cell(glm::floor(anchor/pw::kRainChunk));
    unsigned count=0;
    if(cfg.pwRainStreaks){
        data.mode={0,0,day,0};
        data.up={glm::normalize(glm::vec3(0,1,0)-wind*_pwWeather.sample.wind*0.22f),0};
        const float density=std::clamp(amount*cfg.pwRainDensity,0.0f,2.0f);
        const unsigned candidates=density>1.0f?pw::kRainMaxPerChunk:pw::kRainBasePerChunk;
        auto flush=[&](){if(count){SDL_PushGPUVertexUniformData(commandBuffer,0,&data,sizeof(data));DrawGeometry(pass,pipeline,*_spriteQuad,count);count=0;}};
        for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){
            const auto c=cell+glm::ivec3(x,y,z);
            const uint32_t seed=pw::RainChunkSeed(c.x,c.y,c.z,uint32_t(cfg.pwWeatherSeed));
            for(unsigned k=0;k<candidates;++k){
                const uint32_t id=pw::WeatherHash(seed+k*31337u);
                const float chance=pw::RainCandidateChance(k,density);
                if(chance<=0||pw::WeatherRandom(id)>chance)continue;
                const float speed=0.8f+0.45f*pw::WeatherRandom(id+1);
                const double phase=_pwRainClock*speed+pw::WeatherRandom(id+2);
                const float cycle=float(phase-std::floor(phase));
                const glm::vec3 local(pw::WeatherRandom(id+3),1-cycle,pw::WeatherRandom(id+4));
                const auto pos=(glm::vec3(c)+local)*pw::kRainChunk+wind*(cycle*3.0f*_pwWeather.sample.wind);
                const float d=glm::length(pos-eye);
                const float fade=std::clamp((d-5.0f)/8.0f,0.0f,1.0f)*std::clamp((85-d)/15.0f,0.0f,1.0f)*std::min(1.0f,std::min(cycle,1-cycle)*16);
                if(fade<0.01f)continue;
                const auto clip=data.viewProjection*glm::vec4(pos,1);
                if(clip.w<=0||std::abs(clip.x)>clip.w*1.2f||std::abs(clip.y)>clip.w*1.2f)continue;
                data.centers[count]={pos,0.035f+0.018f*pw::WeatherRandom(id+5)};
                data.attributes[count]={0.48f+0.40f*pw::WeatherRandom(id+6),(0.22f+0.18f*pw::WeatherRandom(id+7))*fade*amount,0,0};
                if(++count==pw::kRainBatch)flush();
            }
        }
        flush();
    }
    count=0;data.mode={1,0,day,0};
    if(cfg.pwRainSplashes)for(const auto& s:_pwSplashes){
        if(s.age>=s.lifetime)continue;
        const float t=s.age/s.lifetime;
        const float opacity=std::min(1.0f,t*12.0f)*(1-t)*std::max(0.5f,amount)*1.25f;
        data.centers[count]={s.position,s.size*(0.65f+0.65f*t)};
        data.attributes[count]={s.normal.x,s.normal.z,t,opacity};++count;
    }
    if(count){SDL_PushGPUVertexUniformData(commandBuffer,0,&data,sizeof(data));DrawGeometry(pass,pipeline,*_spriteQuad,count);}
}

void RendererSdl3Gpu::DrawScene(const DrawSceneDesc& drawDesc) noexcept
{
    UpdateWeather();
    UpdateRain(drawDesc);
    if(drawDesc.drawWater)PrepareFoamTexture();
	auto& profiler = Locator::profiler::value();

	SDL_GPUCommandBuffer* cmdBufferMain = SDL_AcquireGPUCommandBuffer(_gpuDevice.get());
	if (cmdBufferMain == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to acquire command buffer: {}", SDL_GetError());
		return;
	}

	const auto& window = Locator::windowing::value();
	SDL_GPUTexture* swapchainTexture = nullptr;
	glm::uvec2 resolution {};
	if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmdBufferMain, reinterpret_cast<SDL_Window*>(window.GetHandle()),
	                                           &swapchainTexture, &resolution.x, &resolution.y))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to acquire swapchain texture: {}", SDL_GetError());
		SDL_CancelGPUCommandBuffer(cmdBufferMain);
		return;
	}
	// Minimized windows have no drawable swapchain texture. Submit the empty buffer
	// so it is retired without opening a render pass on a null target.
	if (swapchainTexture == nullptr)
	{
		SDL_SubmitGPUCommandBuffer(cmdBufferMain);
		return;
	}
	if (!ResizeDepthStencil(resolution))
	{
		SDL_SubmitGPUCommandBuffer(cmdBufferMain);
		return;
	}
	if ((drawDesc.drawEntities || drawDesc.drawIsland || drawDesc.drawVegetation || drawDesc.drawBoundingBoxes ||
	     drawDesc.drawFootpaths || drawDesc.drawStreams) &&
	    !UploadSceneMatrices(cmdBufferMain,drawDesc))
	{
		SDL_SubmitGPUCommandBuffer(cmdBufferMain);
		return;
	}
	DrawSceneDesc mainDesc = drawDesc;
	const auto& textures = Locator::resources::value().GetTextures();
	mainDesc.drawWater = drawDesc.drawWater && Locator::oceanSystem::has_value() &&
	                     textures.Contains(Locator::oceanSystem::value().GetDiffuseTexture()) &&
	                     textures.Contains(Locator::oceanSystem::value().GetAlphaTexture());
	if (mainDesc.drawIsland)
	{
		auto section = profiler.BeginScoped(Profiler::Stage::FootprintPass);
		const auto& island = Locator::terrainSystem::value();
		const auto& footprint = island.GetFootprintFramebuffer();
		const SDL_GPUColorTargetInfo target {
		    .texture = toSdl(footprint.colorAttachment),
		    .clear_color = {0, 0, 0, 0},
		    .load_op = SDL_GPU_LOADOP_CLEAR,
		    .store_op = SDL_GPU_STOREOP_STORE,
		    .cycle = true,
		};
		auto* pass = SDL_BeginGPURenderPass(cmdBufferMain, &target, 1, nullptr);
		if (pass == nullptr)
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin footprint pass: {}", SDL_GetError());
			SDL_SubmitGPUCommandBuffer(cmdBufferMain);
			return;
		}
		const auto& context = Locator::rendereringSystem::value().GetContext();
		const auto& meshes = Locator::resources::value().GetMeshes();
		const auto viewProjection = island.GetOrthoProj() * island.GetOrthoView();
		auto* const pipeline = _pipelines[static_cast<size_t>(RenderPass::Footprint)].footprints;
		if (!context.instancedDrawDescs.empty() || !context.treeInstancedDrawDescs.empty())
		{
			SDL_BindGPUVertexStorageBuffers(pass, 0, &_sceneMatrices, 1);
		}
		const auto drawFootprints = [&](entt::id_type meshId, const auto& instances, uint32_t matrixOffset) {
			if ((drawDesc.hideHand&&meshId==openblack::ecs::components::Hand::k_MeshId)||!meshes.Contains(meshId) || instances.count == 0)
			{
				return;
			}
			const auto mesh = meshes.Handle(meshId);
			if (!mesh->ContainsLandscapeFeature() || mesh->GetFootprints().empty())
			{
				return;
			}
			const auto& decal = mesh->GetFootprints().front();
			if (!decal.texture || !decal.mesh || !decal.mesh->HasVertexBuffer())
			{
				return;
			}
			const SDL_GPUTextureSamplerBinding binding {toSdl(decal.texture->handle), toSdl(decal.texture->samplerHandle)};
			SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
			struct FootprintData
			{
				glm::mat4 viewProjection;
				glm::uvec4 offsets;
			};
			const FootprintData data {viewProjection, {matrixOffset + instances.offset, 0, 0, 0}};
			SDL_PushGPUVertexUniformData(cmdBufferMain, 0, &data, sizeof(data));
			DrawGeometry(pass, pipeline, *decal.mesh, instances.count);
		};
		for (const auto& [key, instances] : context.instancedDrawDescs)
		{
			drawFootprints(key.meshId, instances, 0);
		}
		for (const auto& [meshId, instances] : context.treeInstancedDrawDescs)
		{
			drawFootprints(meshId, instances, _treeMatrixOffset);
		}
		SDL_EndGPURenderPass(pass);
	}
	if (mainDesc.drawWater)
	{
		auto section = profiler.BeginScoped(Profiler::Stage::ReflectionPass);
		const auto reflectedCamera = drawDesc.camera->Reflect();
		DrawSceneDesc reflectionDesc = mainDesc;
		reflectionDesc.viewId = RenderPass::Reflection;
		reflectionDesc.camera = reflectedCamera.get();
		reflectionDesc.frameBuffer = &Locator::oceanSystem::value().GetReflectionFramebuffer();
		reflectionDesc.drawWater = false;
		reflectionDesc.drawBoundingBoxes = false;
		reflectionDesc.cullBack = true;
		if (!DrawPass(reflectionDesc, cmdBufferMain, nullptr))
		{
			SDL_SubmitGPUCommandBuffer(cmdBufferMain);
			return;
		}
	}
	GpuTexture screenshotTexture {nullptr, {_gpuDevice.get()}};
	TransferBuffer screenshotTransfer {nullptr, {_gpuDevice.get()}};
	SDL_GPUTextureFormat screenshotFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
	// Swapchain textures are write-only. Capture from a matching render target.
	if (_screenshotPath)
	{
		screenshotFormat =
		    SDL_GetGPUSwapchainTextureFormat(_gpuDevice.get(), reinterpret_cast<SDL_Window*>(window.GetHandle()));
		const uint64_t size = static_cast<uint64_t>(resolution.x) * resolution.y * 4;
		if (size > std::numeric_limits<uint32_t>::max() || (screenshotFormat != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM &&
		                                                    screenshotFormat != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM))
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Unsupported screenshot format or dimensions");
			_screenshotPath.reset();
		}
		else
		{
			const SDL_GPUTextureCreateInfo textureInfo {
			    .type = SDL_GPU_TEXTURETYPE_2D,
			    .format = screenshotFormat,
			    .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
			    .width = resolution.x,
			    .height = resolution.y,
			    .layer_count_or_depth = 1,
			    .num_levels = 1,
			};
			const SDL_GPUTransferBufferCreateInfo transferInfo {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
			                                                    .size = static_cast<uint32_t>(size)};
			screenshotTexture.reset(SDL_CreateGPUTexture(_gpuDevice.get(), &textureInfo));
			screenshotTransfer.reset(SDL_CreateGPUTransferBuffer(_gpuDevice.get(), &transferInfo));
			if (!screenshotTexture || !screenshotTransfer)
			{
				SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to allocate screenshot buffers: {}", SDL_GetError());
				_screenshotPath.reset();
			}
		}
	}
	const bool capture = _screenshotPath.has_value();
	auto* output=capture?screenshotTexture.get():swapchainTexture;
	const auto config=PWRenderConfig(Locator::config::value());
	const float ao=_depthSampleable?std::clamp(config.pwContactAO,0.0f,1.0f):0.0f;
	const float dof=_depthSampleable?std::clamp(config.pwDistanceDOF,0.0f,1.0f):0.0f;
	const float haze=_depthSampleable?std::clamp(config.pwHaze,0.0f,1.0f):0.0f;
    const float lowFog=_depthSampleable&&_pwWeather.active?std::clamp(config.pwFogDensity*_pwWeather.sample.fog,0.0f,1.0f):0.0f;
    const float cloudShadow=_depthSampleable&&_pwWeather.active&&config.pwCloudShadows&&_pwCloudNoise?config.pwCloudShadowStrength*config.pwCloudOpacity:0.0f;
    const float lightning=_pwWeather.active&&config.pwLightning?_pwStorm.flash*config.pwLightningStrength:0.0f;
	const float grade=std::clamp(config.pwColorGrade,0.0f,1.0f);
	const float glow=std::clamp(config.pwGlow,0.0f,1.0f);
	const float contrast=std::clamp(config.pwContrast,-1.0f,1.0f);
	const float sky=Locator::skySystem::has_value()?Locator::skySystem::value().GetCurrentSkyType():2.0f;
	const unsigned shadowSize=pw::ShadowMapSize(config.pwShadowQuality);
	float shadowStrength=std::clamp(config.pwShadowStrength,0.0f,1.0f)*pw::ShadowDayStrength(sky)*WeatherLight();
	glm::mat4 lightViewProjection(1.0f);
	float shadowBias=0.0f, shadowGradientLimit=0.0f, shadowFallbackBias=0.0f, shadowTransition=0.0f;
	bool shadowReady=false;
	bool hdr=config.pwHDR&&_hdrAvailable;
	bool post=_postPipeline&&!mainDesc.frameBuffer&&(hdr||config.pwPostAA||ao>0.001f||haze>0.001f||lowFog>0.001f||cloudShadow>0.001f||lightning>0.001f||dof>0.001f||grade>0.001f||glow>0.001f||std::abs(contrast)>0.001f||std::abs(config.pwSaturation)>0.001f||std::abs(config.pwTemperature)>0.001f||config.pwVignette>0.001f||(shadowSize&&shadowStrength>0.001f))&&resolution.x<=65535&&resolution.y<=65535;
	const auto sdrFormat=fromSdl(SDL_GetGPUSwapchainTextureFormat(_gpuDevice.get(),reinterpret_cast<SDL_Window*>(window.GetHandle())));
	const auto sceneFormat=hdr?TextureFormat::RGBA16F:sdrFormat;
	if(post&&(!_postScene||glm::uvec2(_postScene->resolution)!=resolution||_postScene->colorFormat!=sceneFormat))
	{
		_postScene=CreateFrameBuffer("PW scene color",glm::u16vec2(resolution),sceneFormat,std::nullopt);
		if(!_postScene&&hdr)
		{
			_hdrAvailable=false; hdr=false;
			_postScene=CreateFrameBuffer("PW SDR scene color",glm::u16vec2(resolution),sdrFormat,std::nullopt);
		}
	}
	if(post&&!_postScene) post=false;
	hdr=hdr&&post;
	if(!post) _postScene.reset();
    bool finalAA=post&&config.pwPostAA&&config.pwFinalSceneAA&&_finalAAPipeline;
    if(finalAA&&(!_finalAAScene||glm::uvec2(_finalAAScene->resolution)!=resolution||_finalAAScene->colorFormat!=sdrFormat))
        _finalAAScene=CreateFrameBuffer("PW final AA input",glm::u16vec2(resolution),sdrFormat,std::nullopt);
    finalAA=finalAA&&bool(_finalAAScene);
    if(!finalAA)_finalAAScene.reset();
    Locator::config::value().pwAAActiveMode=!config.pwPostAA?0:(!post?3:(finalAA?2:1));
	if(post&&_depthSampleable&&shadowSize&&shadowStrength>0.001f&&mainDesc.drawIsland&&PrepareShadowTarget(shadowSize,sdrFormat))
	{
		const float radius=std::clamp(config.pwShadowRange,80.0f,480.0f);
		const float distance=radius+400.0f, nearPlane=1.0f, farPlane=distance*2.0f;
		const glm::vec3 sun=glm::normalize(glm::vec3(-0.55f,0.65f,-0.38f));
		const auto forward=-sun;
		const auto right=glm::normalize(glm::cross(glm::vec3(0,1,0),forward));
		const auto up=glm::cross(forward,right);
		auto center=drawDesc.camera->GetFocus(Camera::Interpolation::Current);
		// Stabilize the light camera against tiny camera movements.
		const float texel=2.0f*radius/float(shadowSize);
		auto snap=[&](const glm::vec3& axis) {
			const float v=glm::dot(center,axis);
			center+=axis*(std::round(v/texel)*texel-v);
		};
		snap(right);snap(up);
		Camera lightCamera;
		lightCamera.SetOrigin(center+sun*distance).SetFocus(center).SetProjectionMatrix(
		    glm::orthoLH_ZO(-radius,radius,-radius,radius,nearPlane,farPlane));
		lightViewProjection=lightCamera.GetViewProjectionMatrix(Camera::Interpolation::Current);
		shadowBias=pw::ShadowBias(radius,shadowSize,farPlane-nearPlane)*std::clamp(config.pwShadowBiasScale,0.5f,4.0f);
		shadowGradientLimit=pw::ShadowGradientLimit(radius,farPlane-nearPlane);
		shadowFallbackBias=pw::ShadowFallbackBias(radius,shadowSize,farPlane-nearPlane,config.pwShadowSoftness);
		shadowTransition=pw::ShadowTransition(radius,shadowSize,farPlane-nearPlane);
		DrawSceneDesc shadowDesc=mainDesc;
		shadowDesc.camera=&lightCamera;
		shadowDesc.viewId=RenderPass::Main;
		shadowDesc.frameBuffer=nullptr;
		shadowDesc.drawSky=false;shadowDesc.drawWater=false;shadowDesc.drawSprites=false;
		shadowDesc.drawIsland=pw::TerrainShadowCaster(mainDesc.drawIsland,config.pwTerrainCastsShadows);
		shadowDesc.drawBoundingBoxes=false;shadowDesc.drawFootpaths=false;shadowDesc.drawStreams=false;
		shadowReady=DrawPass(shadowDesc,cmdBufferMain,toSdl(_shadowColor->colorAttachment),_shadowDepth,false,true);
	}
	if(!shadowReady) shadowStrength=0.0f;
	if(!shadowSize) {
		_shadowColor.reset();
		if(_shadowDepth){SDL_ReleaseGPUTexture(_gpuDevice.get(),_shadowDepth);_shadowDepth=nullptr;}
	}
	{
		auto section = profiler.BeginScoped(Profiler::Stage::MainPass);
		if (!DrawPass(mainDesc,cmdBufferMain,post?toSdl(_postScene->colorAttachment):output,_depthStencil,hdr))
		{
			SDL_SubmitGPUCommandBuffer(cmdBufferMain);
			return;
		}
	}
	if(post)
	{
		const SDL_GPUColorTargetInfo target{.texture=finalAA?toSdl(_finalAAScene->colorAttachment):output,.load_op=SDL_GPU_LOADOP_DONT_CARE,.store_op=SDL_GPU_STOREOP_STORE};
		auto* pass=SDL_BeginGPURenderPass(cmdBufferMain,&target,1,nullptr);
		if(!pass)
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"),"PW post pass failed: {}",SDL_GetError());
			SDL_SubmitGPUCommandBuffer(cmdBufferMain);
			return;
		}
		const auto& cloudShadowTex=_pwCloudNoise?*_pwCloudNoise:*_whiteTexture;
        const SDL_GPUTextureSamplerBinding bindings[4]={
		    {toSdl(_postScene->colorAttachment),toSdl(_postScene->colorSampler)},
		    {_depthSampleable?_depthStencil:toSdl(_whiteTexture->handle),toSdl(_whiteTexture->samplerHandle)},
		    {shadowReady?_shadowDepth:toSdl(_whiteTexture->handle),toSdl(_whiteTexture->samplerHandle)},
            {toSdl(cloudShadowTex.handle),toSdl(cloudShadowTex.samplerHandle)}
		};
		SDL_BindGPUFragmentSamplers(pass,0,bindings,4);
		const auto& proj=drawDesc.camera->GetProjectionMatrix();
		const auto inverseView=glm::inverse(drawDesc.camera->GetViewMatrix(Camera::Interpolation::Current));
		const std::array<glm::vec4,22> settings{{
		    {1.0f/resolution.x,1.0f/resolution.y,config.pwPostAA&&!finalAA?1.0f:0.0f,ao},
		    {proj[2][2],proj[3][2],proj[2][3],proj[3][3]},
		    {haze,std::clamp(config.pwHazeDistance,50.0f,2000.0f),grade,glow},
		    {Locator::skySystem::has_value()?Locator::skySystem::value().GetCurrentSkyType():2.0f,config.pwWideAO?1.0f:0.0f,hdr?1.0f:0.0f,std::clamp(config.pwExposure,-2.0f,2.0f)},
		    {inverseView[0].y,inverseView[1].y,inverseView[2].y,inverseView[3].y},
		    {proj[0][0],proj[1][1],config.pwCoastalAOProtection?1.0f:0.0f,mainDesc.drawWater?1.0f:0.0f},
		    {shadowStrength,shadowReady?1.0f/float(shadowSize):0.0f,shadowBias,std::clamp(config.pwShadowSoftness,0.5f,3.0f)},
		    {contrast,config.pwShadowQuality>=2?1.0f:0.0f,shadowGradientLimit,shadowFallbackBias},
		    inverseView[0],inverseView[1],inverseView[2],inverseView[3],
		    lightViewProjection[0],lightViewProjection[1],lightViewProjection[2],lightViewProjection[3],
		    {shadowTransition,config.pwShadowDebug&&shadowReady?1.0f:0.0f,config.pwTerrainCastsShadows?1.0f:0.0f,config.pwShadowQuality>=3?1.0f:0.0f},
		    {config.pwSaturation,config.pwTemperature,config.pwVignette,0.0f},
		    {dof,std::clamp(config.pwDOFStart,50.0f,1500.0f),std::clamp(config.pwDOFRange,100.0f,2000.0f),0.0f},
            {lowFog,std::clamp(config.pwFogHeight,5.0f,150.0f),0.0f,std::clamp(config.pwFogDistance,40.0f,600.0f)},
            {cloudShadow,_pwWeather.sample.coverage,config.pwCloudAltitude,config.pwCloudScale},
            {_pwCloudOffset.x,_pwCloudOffset.y,lightning,0}
		}};
		SDL_PushGPUFragmentUniformData(cmdBufferMain,0,settings.data(),sizeof(settings));
		DrawGeometry(pass,_postPipeline,*_spriteQuad);
		SDL_EndGPURenderPass(pass);
        if(finalAA){
            const SDL_GPUColorTargetInfo aaTarget{.texture=output,.load_op=SDL_GPU_LOADOP_DONT_CARE,.store_op=SDL_GPU_STOREOP_STORE};
            auto* aaPass=SDL_BeginGPURenderPass(cmdBufferMain,&aaTarget,1,nullptr);
            if(!aaPass){SPDLOG_LOGGER_ERROR(spdlog::get("graphics"),"PW final AA pass failed: {}",SDL_GetError());SDL_SubmitGPUCommandBuffer(cmdBufferMain);return;}
            const SDL_GPUTextureSamplerBinding binding{toSdl(_finalAAScene->colorAttachment),toSdl(_finalAAScene->colorSampler)};
            SDL_BindGPUFragmentSamplers(aaPass,0,&binding,1);
            const glm::vec4 data{1.0f/resolution.x,1.0f/resolution.y,std::clamp(config.pwFinalAAStrength,0.0f,1.0f),config.pwAAEdgeDebug?1.0f:0.0f};
            SDL_PushGPUFragmentUniformData(cmdBufferMain,0,&data,sizeof(data));
            DrawGeometry(aaPass,_finalAAPipeline,*_spriteQuad);
            SDL_EndGPURenderPass(aaPass);
        }
	}

	if (!capture)
	{
		auto section = profiler.BeginScoped(Profiler::Stage::GuiDraw);
		Locator::debugGui::value().Draw(cmdBufferMain, swapchainTexture);
		if (!SDL_SubmitGPUCommandBuffer(cmdBufferMain))
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to submit frame: {}", SDL_GetError());
		}
		return;
	}
	auto* copyPass = SDL_BeginGPUCopyPass(cmdBufferMain);
	if (copyPass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin screenshot readback: {}", SDL_GetError());
		SDL_SubmitGPUCommandBuffer(cmdBufferMain);
		_screenshotPath.reset();
		return;
	}
	const SDL_GPUTextureLocation source {.texture = screenshotTexture.get()};
	const SDL_GPUTextureLocation destination {.texture = swapchainTexture};
	SDL_CopyGPUTextureToTexture(copyPass, &source, &destination, resolution.x, resolution.y, 1, false);
	const SDL_GPUTextureRegion region {.texture = screenshotTexture.get(), .w = resolution.x, .h = resolution.y, .d = 1};
	const SDL_GPUTextureTransferInfo download {.transfer_buffer = screenshotTransfer.get()};
	SDL_DownloadFromGPUTexture(copyPass, &region, &download);
	SDL_EndGPUCopyPass(copyPass);
	const GpuFence fence {SDL_SubmitGPUCommandBufferAndAcquireFence(cmdBufferMain), {_gpuDevice.get()}};
	auto* fenceHandle = fence.get();
	const auto path = std::move(*_screenshotPath);
	_screenshotPath.reset();
	if (!fence || !SDL_WaitForGPUFences(_gpuDevice.get(), true, &fenceHandle, 1))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to complete screenshot readback: {}", SDL_GetError());
		return;
	}
	auto* pixels = static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(_gpuDevice.get(), screenshotTransfer.get(), false));
	if (pixels == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to map screenshot pixels: {}", SDL_GetError());
		return;
	}
	// Screenshots are opaque regardless of the alpha written by scene materials.
	for (uint64_t i = 3; i < static_cast<uint64_t>(resolution.x) * resolution.y * 4; i += 4)
	{
		pixels[i] = 255;
	}
	const auto format =
	    screenshotFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ? SDL_PIXELFORMAT_BGRA32 : SDL_PIXELFORMAT_RGBA32;
	std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface {
	    SDL_CreateSurfaceFrom(static_cast<int>(resolution.x), static_cast<int>(resolution.y), format, pixels,
	                          static_cast<int>(resolution.x * 4)),
	    SDL_DestroySurface};
	const auto filename = path.string();
	const bool saved = surface && SDL_SavePNG(surface.get(), filename.c_str());
	if (!saved)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to save screenshot at {}: {}", filename, SDL_GetError());
	}
	surface.reset();
	SDL_UnmapGPUTransferBuffer(_gpuDevice.get(), screenshotTransfer.get());
	if (!saved)
	{
		return;
	}
	SPDLOG_LOGGER_INFO(spdlog::get("graphics"), "Screenshot ({}x{}) saved at {}", resolution.x, resolution.y, filename);
}

bool RendererSdl3Gpu::DrawPass(const DrawSceneDesc& desc, SDL_GPUCommandBuffer* commandBuffer, SDL_GPUTexture* defaultTarget,
                               SDL_GPUTexture* defaultDepthStencil, bool hdr, bool shadow) const noexcept
{
	auto& profiler = Locator::profiler::value();
	const auto& camera = *desc.camera;
	const auto& textures = Locator::resources::value().GetTextures();
	const auto& pipelines = hdr ? _hdrPipelines : _pipelines.at(static_cast<size_t>(desc.viewId));
	const bool isReflection = desc.viewId == RenderPass::Reflection;
	const auto* frameBuffer = desc.frameBuffer;
	const SDL_GPUColorTargetInfo colorTarget = {
	    .texture = frameBuffer != nullptr ? toSdl(frameBuffer->colorAttachment) : defaultTarget,
	    .clear_color = {0x27 / 255.0f, 0x46 / 255.0f, 0x59 / 255.0f, 1.0f},
	    .load_op = SDL_GPU_LOADOP_CLEAR,
	    .store_op = SDL_GPU_STOREOP_STORE,
	    .cycle = frameBuffer != nullptr,
	};
	SDL_GPUDepthStencilTargetInfo depthStencil {};
	auto* depthTexture = frameBuffer != nullptr ? toSdl(frameBuffer->depthStencilAttachment) : defaultDepthStencil;
	const bool hasDepthStencil = depthTexture != nullptr;
	if (hasDepthStencil)
	{
		depthStencil = {
		    .texture = depthTexture,
		    .clear_depth = 0.0f,
		    .load_op = SDL_GPU_LOADOP_CLEAR,
		    .store_op = SDL_GPU_STOREOP_STORE,
		    .stencil_load_op = SDL_GPU_LOADOP_CLEAR,
		    .stencil_store_op = SDL_GPU_STOREOP_STORE,
		    .cycle = true,
		    .clear_stencil = 0,
		};
	}
	auto* renderPass = SDL_BeginGPURenderPass(commandBuffer, &colorTarget, 1, hasDepthStencil ? &depthStencil : nullptr);
	if (renderPass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin {}: {}",
		                    k_RenderPassNames.at(static_cast<size_t>(desc.viewId)), SDL_GetError());
		return false;
	}

	auto view = camera.GetViewMatrix(Camera::Interpolation::Current);
	auto proj = camera.GetProjectionMatrix();
	auto viewProj = proj * view;

	{
		auto section =
		    profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawSky : Profiler::Stage::MainPassDrawSky);
		if (desc.drawSky)
		{
			DrawSky(commandBuffer, renderPass, pipelines.sky, camera);
		}
	}

	{
		auto section =
		    profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawWater : Profiler::Stage::MainPassDrawWater);
		if (desc.drawWater)
		{
			const auto& ocean = Locator::oceanSystem::value();
			const auto diffuse = textures.Handle(ocean.GetDiffuseTexture());
			const auto alpha = textures.Handle(ocean.GetAlphaTexture());
			const auto& reflection = ocean.GetReflectionFramebuffer();
            const auto config=PWRenderConfig(Locator::config::value());
            const auto* island=desc.drawIsland&&Locator::terrainSystem::has_value()?&Locator::terrainSystem::value():nullptr;
            const auto* shore=island&&config.pwShoreFoam?island->PWShoreField():nullptr;
            const auto& shoreTexture=shore?*shore:*_whiteTexture;
            const bool textured=shore&&config.pwFoamTextured&&bool(_pwFoamTexture);
            const auto& foamTexture=textured?*_pwFoamTexture:*_whiteTexture;
			const std::array<SDL_GPUTextureSamplerBinding, 5> bindings {{
			    {toSdl((Locator::config::value().pwOriginalComparison?*diffuse:diffuse->Active()).handle), toSdl((Locator::config::value().pwOriginalComparison?*diffuse:diffuse->Active()).samplerHandle)},
			    {toSdl((Locator::config::value().pwOriginalComparison?*alpha:alpha->Active()).handle), toSdl((Locator::config::value().pwOriginalComparison?*alpha:alpha->Active()).samplerHandle)},
			    {toSdl(reflection.colorAttachment), toSdl(reflection.colorSampler)},
                {toSdl(shoreTexture.handle),toSdl(shoreTexture.samplerHandle)},
                {toSdl(foamTexture.handle),toSdl(foamTexture.samplerHandle)},
			}};
			SDL_BindGPUFragmentSamplers(renderPass, 0, bindings.data(), static_cast<uint32_t>(bindings.size()));
			struct WaterCamera
			{
				glm::mat4 view;
				glm::mat4 viewProjection;
			};
			const WaterCamera waterCamera {view, viewProj};
			const float skyType = Locator::skySystem::value().GetCurrentSkyType()*WeatherLight();
			SDL_PushGPUVertexUniformData(commandBuffer, 0, &waterCamera, sizeof(waterCamera));
			const float time=static_cast<float>(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),4096.0));
            const std::array<glm::vec4,4> waterSettings{{
                {skyType,shore?std::clamp(config.pwFoamIntensity,0.0f,1.0f):0.0f,std::clamp(config.pwFoamWidth,3.0f,16.0f),time},
                shore?island->PWShoreFieldBounds():glm::vec4(0),
                {std::clamp(config.pwFoamSpeed,0.0f,2.0f),std::clamp(config.pwFoamBreakup,0.0f,1.0f),std::clamp(config.pwFoamWash,0.0f,1.0f),0},
                {textured?1.0f:0.0f,std::clamp(config.pwFoamTextureScale,3.0f,40.0f),std::clamp(config.pwFoamFlow*(_pwWeather.active?1.0f+0.65f*_pwWeather.sample.wind:1.0f),0.0f,2.0f),float(foamTexture.resolution.x)}
            }};
            SDL_PushGPUFragmentUniformData(commandBuffer,0,waterSettings.data(),sizeof(waterSettings));
			DrawGeometry(renderPass, pipelines.water, ocean.GetMesh());
		}
	}

	{
		auto section =
		    profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawIsland : Profiler::Stage::MainPassDrawIsland);
		if (desc.drawIsland)
		{
			const auto& island = Locator::terrainSystem::value();
			const auto smallBump = textures.Handle(LandIslandInterface::k_SmallBumpTextureId);
			const auto materialConfig=PWRenderConfig(Locator::config::value());
			const bool original=materialConfig.pwOriginalComparison;
			const auto& albedo = original?island.GetOriginalAlbedoArray():island.GetAlbedoArray();
			const auto& smallBumpTexture=original?*smallBump:smallBump->Active();
			const auto& bump = island.GetBump();
			const auto& footprint = island.GetFootprintFramebuffer();
			const auto& terrainHeight=island.GetHeightMap();
			const std::array<SDL_GPUTextureSamplerBinding, 5> bindings {{
			    {toSdl(albedo.handle), toSdl(albedo.samplerHandle)},
			    {toSdl(bump.handle), toSdl(bump.samplerHandle)},
			    {toSdl(smallBumpTexture.handle), toSdl(smallBumpTexture.samplerHandle)},
			    {toSdl(footprint.colorAttachment), toSdl(footprint.colorSampler)},
			    // Heightmap sampler is clamp-to-edge, linear, base level (legacy unique mapping).
			    {toSdl(albedo.handle), toSdl(terrainHeight.samplerHandle)},
			}};
			SDL_BindGPUFragmentSamplers(renderPass, 0, bindings.data(), static_cast<uint32_t>(bindings.size()));
			const std::array<glm::mat4, 2> cameraData {view, viewProj};
			const float softness=std::clamp(materialConfig.pwTerrainSoftness,0.0f,1.0f);
			const glm::vec4 skyAndBump {Locator::skySystem::value().GetCurrentSkyType()*WeatherLight(), shadow?0.0f:desc.bumpMapStrength*(1.0f-0.40f*softness)*materialConfig.pwTerrainBumpAmount,
			                            shadow?0.0f:desc.smallBumpMapStrength*(1.0f-0.75f*softness)*materialConfig.pwTerrainDetailAmount, shadow?0.0f:materialConfig.pwTerrainLight};
			SDL_PushGPUVertexUniformData(commandBuffer, 0, cameraData.data(), sizeof(cameraData));
			std::array<glm::vec4,75> terrainSettings{{skyAndBump,{camera.GetOrigin(),!shadow&&materialConfig.pwPBR?materialConfig.pwPBRStrength:0.0f},{materialConfig.pwPBRSpecular,materialConfig.pwTerrainNormalSmooth,!shadow?WeatherWetness():0.0f,0},
			    {std::clamp(materialConfig.pwTerrainTextureScale,0.25f,16.0f),std::clamp(materialConfig.pwTerrainBumpScale,0.25f,16.0f),std::clamp(materialConfig.pwTerrainDetailScale,1.0f,64.0f),0.0f}}};
			for(unsigned slot=0;slot<256;++slot)
				terrainSettings[4+slot/4][slot%4]=original?pw::kTerrainOriginal:island.PWLayerTiling(slot);
			// Distant grass is a terrain material effect, not additional geometry.
            // Pack 256 allowed layer bits into 16 exact integer-valued floats.
            const auto* vegetation=(!shadow&&!original&&desc.drawVegetation)?Locator::terrainSystem::value().PWVegetation():nullptr;
            if(vegetation&&vegetation->enabled&&vegetation->density>0&&pw::ValidVegetation(*vegetation)){
                const auto& v=*vegetation;
                const auto& cfg=Locator::config::value();
                const float actual=cfg.pwVegetationFarthest>0?std::min(v.range,cfg.pwVegetationFarthest):v.range;
                const bool exhausted=cfg.pwVegetationBudget>0&&cfg.pwVegetationInstances>=cfg.pwVegetationBudget;
                const float transition=exhausted?actual:v.range;
                terrainSettings[68]={v.surfaceDetail,std::max(5.0f,transition*0.30f),std::max(12.0f,transition*0.85f),v.minCoverage};
                terrainSettings[69]={std::cos(v.maxSlope*0.0174532925f),std::cos(v.minSlope*0.0174532925f),v.minAltitude,v.maxAltitude};
                terrainSettings[70]={v.clumpStrength,v.clumpSize,std::min(1.0f,v.density/8.0f),0};
                for(unsigned i=0;i<16;++i){unsigned mask=0;for(unsigned bit=0;bit<16;++bit)if(v.layers[i*16+bit])mask|=1u<<bit;
                    terrainSettings[71+i/4][i%4]=float(mask);}
            }
            SDL_PushGPUFragmentUniformData(commandBuffer,0,terrainSettings.data(),sizeof(terrainSettings));
			const SDL_GPUTextureSamplerBinding terrainHeightBinding{toSdl(terrainHeight.handle),toSdl(terrainHeight.samplerHandle)};
			SDL_BindGPUVertexSamplers(renderPass,0,&terrainHeightBinding,1);
			struct BlockData
			{
				glm::vec4 positionAndSize;
				glm::vec4 islandExtent;
				glm::vec4 heightGrid;
			};
			const auto extent = island.GetExtent();
			for (const auto& block : island.GetBlocks())
			{
				const BlockData data {glm::vec4(block.GetMapPosition(),
				                                LandIslandInterface::k_CellSize * LandIslandInterface::k_CellCount,
				                                LandIslandInterface::k_CellSize * LandIslandInterface::k_CellCount),
				                      glm::vec4(extent.minimum, extent.maximum),
				                      glm::vec4(float(terrainHeight.resolution.x),float(terrainHeight.resolution.y),LandIslandInterface::k_CellSize,255.0f*LandIslandInterface::k_HeightUnit)};
				SDL_PushGPUVertexUniformData(commandBuffer, 1, &data, sizeof(data));
				DrawGeometry(renderPass, pipelines.terrain, block.GetMesh());
			}
		}
	}

	const auto& context = Locator::rendereringSystem::value().GetContext();
	const auto& meshes = Locator::resources::value().GetMeshes();
	const auto drawMeshBatch = [&](entt::id_type meshId, const auto& instances, glm::uvec4 offsets, const auto& meshPipelines,
	                               bool vegetation) {
		if ((desc.hideHand&&meshId==openblack::ecs::components::Hand::k_MeshId)||instances.count == 0 || !meshes.Contains(meshId) || (!vegetation && !_entityBoneOffsets.contains(meshId)))
		{
			return;
		}
		const auto mesh = meshes.Handle(meshId);
		const auto& island = Locator::terrainSystem::value();
		const auto& heightMap = island.GetHeightMap();
		const auto extent = island.GetExtent();
		const SDL_GPUTextureSamplerBinding heightBinding {toSdl(heightMap.handle), toSdl(heightMap.samplerHandle)};
		SDL_BindGPUVertexSamplers(renderPass, 0, &heightBinding, 1);
		const std::array<SDL_GPUBuffer*, 2> buffers {_sceneMatrices, _sceneMatrices};
		SDL_BindGPUVertexStorageBuffers(renderPass, 0, buffers.data(), vegetation ? 2 : 1);
		if (!vegetation)
		{
			offsets.y = _entityBoneOffsets.at(meshId);
			offsets.z =
			    mesh->IsBoned() && !mesh->GetBoneMatrices().empty() ? static_cast<uint32_t>(mesh->GetBoneMatrices().size()) : 1;
		}
		auto submit=[&](uint32_t first,uint32_t count,bool reduced){
			auto batchOffsets=offsets;batchOffsets.x+=first;if(vegetation)batchOffsets.y+=first;
			const MeshCamera data {viewProj, glm::vec4(extent.minimum, extent.maximum), batchOffsets};
			SDL_PushGPUVertexUniformData(commandBuffer,0,&data,sizeof(data));
			DrawMeshPrimitives(commandBuffer,renderPass,*mesh,meshPipelines,count,std::numeric_limits<uint8_t>::max(),false,reduced,shadow,camera.GetOrigin(Camera::Interpolation::Current),vegetation);
		};
		const graphics::L3DSubMesh* lodPart=nullptr;
		if(!Locator::config::value().pwOriginalComparison&&mesh->IsPWCompleteModel()) for(const auto& part:mesh->GetSubMeshes()) if(part->HasReducedLOD()) {lodPart=part.get();break;}
		if(!lodPart){submit(0,instances.count,false);return;}
		const auto cameraPosition=glm::vec3(glm::inverse(view)[3]);
		const auto bounds=lodPart->PWBounds();
		const auto radius=glm::length(bounds.Size())*0.5f;
		auto far=[&](uint32_t i) {
			const auto index=instances.offset+i;
			const auto& m=vegetation?context.treeInstanceData.at(index).modelMatrix:context.instanceUniforms.at(index);
			const auto center=glm::vec3(m*glm::vec4(bounds.Center(),1.0f));
			const auto scale=std::max({glm::length(glm::vec3(m[0])),glm::length(glm::vec3(m[1])),glm::length(glm::vec3(m[2]))});
			const auto delta=center-cameraPosition;
			const float r=radius*scale;
			return pw::UseReducedLOD(glm::dot(delta,delta),r*r);
		};
		// Keep instancing efficient: split into at most eight contiguous LOD runs.
		struct Run{uint32_t first,count;bool reduced;};
		std::array<Run,8> runs{};size_t runCount=0;
		for(uint32_t i=0;i<instances.count;++i)
		{
			const bool reduced=far(i);
			if(runCount&&runs[runCount-1].reduced==reduced) ++runs[runCount-1].count;
			else if(runCount==runs.size()){submit(0,instances.count,false);return;}
			else runs[runCount++]={i,1,reduced};
		}
		for(size_t i=0;i<runCount;++i)submit(runs[i].first,runs[i].count,runs[i].reduced);
	};

	{
		auto section =
		    profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawModels : Profiler::Stage::MainPassDrawModels);
		if (desc.drawEntities)
		{
			for (const auto& [key, instances] : context.instancedDrawDescs)
			{
				drawMeshBatch(key.meshId, instances, {instances.offset, 0, 0, instances.morphWithTerrain ? 1u : 0u},
				              pipelines.objects, false);
			}
		}
	}
	{
		auto section = profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawVegetation
		                                                 : Profiler::Stage::MainPassDrawVegetation);
		if (desc.drawVegetation)
		{
			for (const auto& [meshId, instances] : context.treeInstancedDrawDescs)
			{
				drawMeshBatch(meshId, instances,
				              {_treeMatrixOffset + instances.offset, _treeSwayOffset + instances.offset, (!Locator::config::value().pwOriginalComparison&&Locator::config::value().pwGroundTrees)?2u:0u, 0},
				              pipelines.vegetation, true);
			}
            if(_pwGrassCount&&!shadow&&!isReflection&&desc.drawIsland&&(_pwGrassIsLocal||meshes.Contains(_pwGrassMesh))) {
                const auto& island=Locator::terrainSystem::value();
                const auto& heightMap=island.GetHeightMap();const auto extent=island.GetExtent();
                const SDL_GPUTextureSamplerBinding heightBinding{toSdl(heightMap.handle),toSdl(heightMap.samplerHandle)};
                SDL_BindGPUVertexSamplers(renderPass,0,&heightBinding,1);
                const std::array<SDL_GPUBuffer*,2> buffers{_sceneMatrices,_sceneMatrices};
                SDL_BindGPUVertexStorageBuffers(renderPass,0,buffers.data(),2);
                const MeshCamera data{viewProj,glm::vec4(extent.minimum,extent.maximum),{_pwGrassOffset,_pwGrassSwayOffset,1,_pwGrassTintOffset}};
                SDL_PushGPUVertexUniformData(commandBuffer,0,&data,sizeof(data));
                if(_pwGrassIsLocal) {
                    const auto config=PWRenderConfig(Locator::config::value());
                    for(const auto& batch:_pwGrassBatches){
                        if(!batch.count||!pw::IsLocalVegetation(batch.slot))continue;
                        const auto& asset=_pwLocalGrass[batch.slot-8];
                        if(!asset.geometry||!asset.texture)continue;
                        const auto& tex=*asset.texture;
                        const SDL_GPUTextureSamplerBinding bindings[2]{{toSdl(tex.handle),toSdl(tex.samplerHandle)},
                            {toSdl(_whiteTexture->handle),toSdl(_whiteTexture->samplerHandle)}};
                        SDL_BindGPUFragmentSamplers(renderPass,0,bindings,2);
                        const MeshCamera batchData{viewProj,glm::vec4(extent.minimum,extent.maximum),
                            {_pwGrassOffset+batch.first,_pwGrassSwayOffset+batch.first,1,_pwGrassTintOffset+batch.first}};
                        SDL_PushGPUVertexUniformData(commandBuffer,0,&batchData,sizeof(batchData));
                        const bool softEdge=config.pwCleanFoliage&&(config.pwFoliageEdgeSoftness>0.001f||config.pwFoliageCoverageDebug);
                        const std::array<glm::vec4,3> settings{{{Locator::skySystem::value().GetCurrentSkyType()*WeatherLight(),0.30f,config.pwSoftLighting,0.0f},
                            {camera.GetOrigin(Camera::Interpolation::Current),0.0f},{0,0,softEdge?(config.pwFoliageCoverageDebug?4.0f:2.0f)+std::clamp(config.pwFoliageEdgeSoftness,0.0f,1.0f):1.0f,asset.luma}}};
                        SDL_PushGPUFragmentUniformData(commandBuffer,0,settings.data(),sizeof(settings));
                        DrawGeometry(renderPass,pipelines.vegetation.at(softEdge?3:1),*asset.geometry,batch.count);
                    }
                }else {
                    const auto mesh=meshes.Handle(_pwGrassMesh);
                    DrawMeshPrimitives(commandBuffer,renderPass,*mesh,pipelines.vegetation,_pwGrassCount,
                        std::numeric_limits<uint8_t>::max(),false,false,false,camera.GetOrigin(Camera::Interpolation::Current),true);
                }
            }
		}
	}
	if (desc.viewId == RenderPass::Main)
	{
		const auto drawLines = [&](const Mesh* mesh, uint32_t offset, uint32_t count) {
			if (mesh == nullptr || !mesh->HasVertexBuffer() || count == 0)
			{
				return;
			}
			struct LineData
			{
				glm::mat4 viewProjection;
				glm::uvec4 offsets;
			};
			const LineData data {viewProj, {offset, 0, 0, 0}};
			SDL_PushGPUVertexUniformData(commandBuffer, 0, &data, sizeof(data));
			SDL_BindGPUVertexStorageBuffers(renderPass, 0, &_sceneMatrices, 1);
			DrawGeometry(renderPass, pipelines.lines, *mesh, count);
		};
		if (desc.drawBoundingBoxes && context.hasBoundingBoxes)
		{
			const auto objectCount = static_cast<uint32_t>(context.instanceUniforms.size() / 2);
			drawLines(context.boundingBox.get(), objectCount, objectCount);
			drawLines(context.boundingBox.get(), _treeMatrixOffset + context.treeInstanceCount, context.treeInstanceCount);
		}
		if (desc.drawFootpaths)
		{
			drawLines(context.footpaths.get(), _identityMatrixOffset, 1);
		}
		if (desc.drawStreams)
		{
			drawLines(context.streams.get(), _identityMatrixOffset, 1);
		}
	}
	{
		auto section =
		    profiler.BeginScoped(isReflection ? Profiler::Stage::ReflectionDrawSprites : Profiler::Stage::MainPassDrawSprites);
		if (desc.drawSprites)
		{
			const auto inverseView = glm::inverse(view);
			std::map<uint64_t, SDL_GPUTextureSamplerBinding> bindings;
			desc.entities.Each<const ecs::components::Sprite, const ecs::components::Transform>(
			    [&](const ecs::components::Sprite& sprite, const ecs::components::Transform& transform) {
				    auto [binding, inserted] = bindings.try_emplace(sprite.texture.id);
				    if (inserted)
				    {
					    textures.Each([&](entt::id_type, const auto& resource) {
						    if (resource && resource->handle.id == sprite.texture.id)
						    {
							    binding->second = {toSdl(resource->handle), toSdl(resource->samplerHandle)};
						    }
					    });
				    }
				    if (binding->second.texture == nullptr || binding->second.sampler == nullptr)
				    {
					    return;
				    }
				    glm::mat4 model {1.0f};
				    model = glm::translate(model, transform.position);
				    model *= glm::mat4(transform.rotation);
				    model = glm::scale(model, transform.scale);
				    struct SpriteData
				    {
					    glm::mat4 viewProjection;
					    glm::mat4 model;
					    glm::mat4 inverseView;
					    glm::vec4 sampleRect;
				    };
				    const SpriteData data {viewProj, model, inverseView, glm::vec4(sprite.uvExtent, sprite.uvMin)};
				    SDL_PushGPUVertexUniformData(commandBuffer, 0, &data, sizeof(data));
				    SDL_PushGPUFragmentUniformData(commandBuffer, 0, &sprite.tint, sizeof(sprite.tint));
				    SDL_BindGPUFragmentSamplers(renderPass, 0, &binding->second, 1);
				    DrawGeometry(renderPass, pipelines.sprites, *_spriteQuad);
			    });
		}
	}

    if(!shadow&&!isReflection&&desc.drawIsland&&hasDepthStencil&&desc.viewId==RenderPass::Main)
        DrawRain(commandBuffer,renderPass,pipelines.rain,camera);
	SDL_EndGPURenderPass(renderPass);
	return true;
}

bool RendererSdl3Gpu::LoadLocalVegetation(int slot,uint32_t reload,std::string& error)
{
    if(!pw::IsLocalVegetation(slot)){error="Invalid local vegetation slot";return false;}
    auto& asset=_pwLocalGrass[slot-8];
    if(asset.attempted&&asset.reload==reload){error=asset.status;return bool(asset.geometry&&asset.texture);}
    // Cache each requested slot independently; never reload on every frame.
    asset.attempted=true;asset.reload=reload;
    asset.geometry.reset();asset.texture.reset();
    try {
        const auto* name=pw::LocalVegetationFile(slot);
        const auto root=pw::Root();
        if(!name||root.empty())throw std::runtime_error("Local vegetation directory unavailable");
        const auto base=root/"vegetation"/name;
        auto obj=base;obj+=".obj";auto png=base;png+=".png";
        if(!std::filesystem::is_regular_file(obj)||!std::filesystem::is_regular_file(png))
            throw std::runtime_error("Missing local OBJ/PNG pair: "+base.string());
        if(std::filesystem::file_size(obj)>2*1024*1024)throw std::runtime_error("Vegetation OBJ exceeds 2 MiB");
        std::ifstream in(obj);const auto groups=pw::ReadOBJ(in);
        if(groups.size()!=1)throw std::runtime_error("Local vegetation OBJ requires one material");
        const auto& source=groups.begin()->second;
        if(source.empty()||source.size()>3072||source.size()%3)throw std::runtime_error("Local vegetation requires 1-1024 triangles");
        struct Vertex {glm::vec3 position;glm::vec2 uv;glm::vec3 normal;glm::i16vec2 bones;};
        static_assert(sizeof(Vertex)==36);
        std::vector<Vertex> vertices;vertices.reserve(source.size());
        glm::vec3 lo(std::numeric_limits<float>::max()),hi(-std::numeric_limits<float>::max());
        for(const auto& v:source) {
            const glm::vec3 position(v.p[0],v.p[1],v.p[2]);
            glm::vec3 normal(v.n[0],v.n[1],v.n[2]);
            if(glm::length(normal)<0.001f)throw std::runtime_error("Invalid vegetation normal");
            normal=glm::normalize(normal);
            lo=glm::min(lo,position);hi=glm::max(hi,position);
            vertices.push_back({position,{v.uv[0],v.uv[1]},normal,{0,0}});
        }
        if(hi.y-lo.y<0.001f)throw std::runtime_error("Vegetation mesh has no vertical height (export Y up)");
        pw::Image image;
        if(!pw::ReadPNG(png,image,error,2048))throw std::runtime_error(error);
        bool hasTransparent=false,hasOpaque=false;
        double lumaSum=0,alphaSum=0;
        for(size_t i=3;i<image.rgba.size();i+=4){
            hasTransparent|=image.rgba[i]<77;hasOpaque|=image.rgba[i]>=77;
            if(image.rgba[i]>=77){const double a=image.rgba[i]/255.0;lumaSum+=a*(0.299*image.rgba[i-3]+0.587*image.rgba[i-2]+0.114*image.rgba[i-1])/255.0;alphaSum+=a;}
        }
        asset.luma=alphaSum>0?std::max(0.05f,float(lumaSum/alphaSum)):0.5f;
        if(!hasTransparent||!hasOpaque)throw std::runtime_error("Vegetation PNG must have visible foliage and a transparent background");
        pw::PadTransparentRGB(image.rgba,image.width,image.height);
        VertexDecl decl;
        decl.emplace_back(VertexAttrib::Attribute::Position,3,VertexAttrib::Type::Float);
        decl.emplace_back(VertexAttrib::Attribute::TexCoord0,2,VertexAttrib::Type::Float);
        decl.emplace_back(VertexAttrib::Attribute::Normal,3,VertexAttrib::Type::Float);
        decl.emplace_back(VertexAttrib::Attribute::Indices,2,VertexAttrib::Type::Int16);
        auto vb=CreateVertexBuffer(name,{reinterpret_cast<const uint8_t*>(vertices.data()),vertices.size()*sizeof(Vertex)},decl);
        if(!vb)throw std::runtime_error("Vegetation vertex buffer failed");
        auto texture=CreateTexture2d(name,image.rgba,{static_cast<uint16_t>(image.width),static_cast<uint16_t>(image.height)},1,
            TextureFormat::RGBA8,Wrapping::ClampEdge,Filter::LinearMipmap);
        if(!texture)throw std::runtime_error("Vegetation texture upload failed");
        asset.geometry=std::make_unique<Mesh>(std::move(vb));
        asset.texture=std::move(texture);asset.low=lo;asset.high=hi;
        error=asset.status=std::string("Loaded ")+name+" ("+std::to_string(source.size()/3)+" triangles)";
        return true;
    }catch(const std::exception& e){error=asset.status=e.what();return false;}
}

bool RendererSdl3Gpu::UploadSceneMatrices(SDL_GPUCommandBuffer* commandBuffer, const DrawSceneDesc& desc) noexcept
{
	const auto& context = Locator::rendereringSystem::value().GetContext();
	_entityBoneOffsets.clear();
    _pwGrassCount=0;
    _pwGrassBatches={};
    _pwGrassIsLocal=false;
    auto& liveConfig=Locator::config::value();
    liveConfig.pwVegetationInstances=0;
    liveConfig.pwVegetationBudget=0;
    liveConfig.pwVegetationFarthest=0;liveConfig.pwVegetationCacheHit=false;liveConfig.pwVegetationScatterMs=0;
    auto& island=Locator::terrainSystem::value();
    auto* rules=desc.drawIsland&&desc.drawVegetation&&!Locator::config::value().pwOriginalComparison?island.PWVegetation():nullptr;
    const bool grass=rules&&rules->enabled&&pw::ValidVegetation(*rules)&&
        std::any_of(rules->layers.begin(),rules->layers.end(),[](bool v){return v;});
    if(!grass)_pwCacheValid=false;
	if (!grass&&context.instancedDrawDescs.empty() && context.treeInstancedDrawDescs.empty() && !context.footpaths && !context.streams)
	{
		return true;
	}
	// Keep each instance array in prepared batch order, then append rest-pose bones.
	// The footprint, main and reflection passes share this upload.
	std::vector<glm::mat4> matrices = context.instanceUniforms;
	_treeMatrixOffset = static_cast<uint32_t>(matrices.size());
	for (const auto& instance : context.treeInstanceData)
	{
		matrices.push_back(instance.modelMatrix);
	}
	const auto identityOffset = static_cast<uint32_t>(matrices.size());
	_identityMatrixOffset = identityOffset;
	matrices.emplace_back(1.0f);
	const auto& meshes = Locator::resources::value().GetMeshes();
    if(!liveConfig.pwOriginalComparison&&liveConfig.pwGroundTrees&&!context.treeInstanceData.empty()){
        // Use the exact rendered triangles (two per cell), not filtered heightmap texels.
        // One small lookup table per upload; no scan of all triangles per tree.
        const float cellSize=LandIslandInterface::k_CellSize,blockSize=cellSize*LandIslandInterface::k_CellCount;
        const auto origin=island.GetExtent().minimum;
        std::map<std::pair<int,int>,const LandBlock*> blocks;
        auto blockKey=[&](glm::vec2 p){return std::pair<int,int>{int(std::floor((p.x-origin.x)/blockSize)),int(std::floor((p.y-origin.y)/blockSize))};};
        for(const auto& block:island.GetBlocks())blocks.emplace(blockKey(block.GetMapPosition()+glm::vec2(0.01f)),&block);
        auto ground=[&](glm::vec2 pos,float& y){
            auto it=blocks.find(blockKey(pos));if(it==blocks.end())return false;
            const auto& block=*it->second;
            const auto local=pos-block.GetMapPosition();
            const int x=int(std::floor(local.x/cellSize)),z=int(std::floor(local.y/cellSize));
            if(x<0||z<0||x>=LandIslandInterface::k_CellCount||z>=LandIslandInterface::k_CellCount)return false;
            const auto& tris=block.PWVegetationTriangles();
            const size_t first=2*(size_t(x)*LandIslandInterface::k_CellCount+z);
            for(size_t j=first;j<std::min(first+2,tris.size());++j){
                const auto& t=tris[j];
                const glm::vec2 a(t.positions[0].x,t.positions[0].z),b(t.positions[1].x,t.positions[1].z),c(t.positions[2].x,t.positions[2].z);
                const auto ab=b-a,ac=c-a,q=local-a;
                const float det=ab.x*ac.y-ab.y*ac.x;if(std::abs(det)<0.001f)continue;
                const float u=(q.x*ac.y-q.y*ac.x)/det,v=(ab.x*q.y-ab.y*q.x)/det;
                if(u<-0.0001f||v<-0.0001f||u+v>1.0001f)continue;
                if(t.coastAlpha[0]*(1-u-v)+t.coastAlpha[1]*u+t.coastAlpha[2]*v<0.5f)return false;
                y=t.positions[0].y*(1-u-v)+t.positions[1].y*u+t.positions[2].y*v;return true;
            }
            return false;
        };
        for(const auto& [id,batch]:context.treeInstancedDrawDescs){
            if(!meshes.Contains(id))continue;
            const auto mesh=meshes.Handle(id);
            auto bounds=mesh->GetBoundingBox();
            if(mesh->IsPWCompleteModel())for(const auto& part:mesh->GetSubMeshes())if(part->HasPWGeometry()){bounds=part->PWBounds();break;}
            for(uint32_t i=0;i<batch.count;++i){
                const size_t index=_treeMatrixOffset+batch.offset+i;
                if(index>=matrices.size())continue;
                auto& m=matrices[index];const glm::vec2 pos(m[3].x,m[3].z);
                float y;if(!ground(pos,y))continue;
                // Small root footprint seats the trunk into a slope without tilting the canopy.
                const float scale=glm::length(glm::vec3(m[0]));
                const float radius=std::clamp(std::min(bounds.Size().x,bounds.Size().z)*scale*0.08f,0.3f,1.25f);
                for(const auto& offset:std::array<glm::vec2,4>{{{radius,0},{-radius,0},{0,radius},{0,-radius}}}){
                    float edge;if(ground(pos+offset,edge))y=std::min(y,edge);
                }
                const float rootOffset=bounds.minima.y*m[1].y;
                if(std::isfinite(rootOffset))m[3].y=y-std::clamp(rootOffset,-5.0f,5.0f)-0.15f;
            }
        }
    }
	for (const auto& [key, instances] : context.instancedDrawDescs)
	{
		if (_entityBoneOffsets.contains(key.meshId) || !meshes.Contains(key.meshId))
		{
			continue;
		}
		const auto mesh = meshes.Handle(key.meshId);
		const auto& bones = mesh->GetBoneMatrices();
		if (mesh->IsBoned() && !bones.empty())
		{
			_entityBoneOffsets.emplace(key.meshId, static_cast<uint32_t>(matrices.size()));
			matrices.insert(matrices.end(), bones.begin(), bones.end());
		}
		else
		{
			_entityBoneOffsets.emplace(key.meshId, identityOffset);
		}
	}
	// Render-only instances: no ECS, collisions, object footprints or save-game changes.
    std::vector<glm::vec4> grassSway,grassTint;
    const auto scatterStart=std::chrono::steady_clock::now();
    const double scatterTime=std::chrono::duration<double>(scatterStart.time_since_epoch()).count();
    auto& batches=_pwCachedGrass;
    const auto eyeForCache=grass?desc.camera->GetOrigin(Camera::Interpolation::Current):glm::vec3(0);
    const auto viewForCache=grass?desc.camera->GetViewMatrix(Camera::Interpolation::Current):glm::mat4(1);
    const glm::vec3 direction(viewForCache[0][2],viewForCache[1][2],viewForCache[2][2]);
    const auto projection=grass?desc.camera->GetProjectionMatrix():glm::mat4(1);
    const auto moved=eyeForCache-_pwCacheEye;
    const bool reuse=grass&&pw::IsLocalVegetation(rules->mesh)&&_pwCacheValid&&_pwCacheRules==*rules&&
        _pwCacheRevision==island.PWVegetationRevision()&&_pwCacheReload==liveConfig.pwVegetationReload&&
        _pwCacheTiling==liveConfig.pwTerrainTextureScale&&projection==_pwCacheProjection&&
        pw::GrassCacheReusable(scatterTime-_pwCacheTime,glm::dot(moved,moved),glm::dot(direction,_pwCacheDirection));
    unsigned accepted=0;
    float farthest=0;
    _pwGrassOffset=static_cast<uint32_t>(matrices.size());
    if(reuse){
        _pwGrassIsLocal=true;
        _pwGrassBatches[0].slot=rules->mesh;_pwGrassBatches[1].slot=rules->mixMesh2;_pwGrassBatches[2].slot=rules->mixMesh3;
        liveConfig.pwVegetationBudget=_pwCacheBudget;farthest=_pwCacheFarthest;
    }else{
        for(auto& batch:batches)batch.clear();
        _pwCacheValid=false;
    }
    if(grass&&!reuse) {
        const auto& s=*rules;
        _pwGrassIsLocal=pw::IsLocalVegetation(s.mesh);
        std::array<openblack::AxisAlignedBoundingBox,3> variantBounds{};
        std::array<int,3> slots{s.mesh,s.mixMesh2,s.mixMesh3};
        std::array<float,3> weights{1.0f,s.mixWeight2,s.mixWeight3};
        unsigned triangleCount=1;
        bool available=false;
        if(_pwGrassIsLocal) {
            liveConfig.pwVegetationStatus.clear();
            for(unsigned k=0;k<3;++k){
                if(weights[k]<=0)continue;
                std::string status;
                if(!LoadLocalVegetation(slots[k],liveConfig.pwVegetationReload,status))weights[k]=0;
                else {
                    const auto& asset=_pwLocalGrass[slots[k]-8];
                    variantBounds[k]={asset.low,asset.high};
                    triangleCount=std::max(triangleCount,asset.geometry->GetVertexBuffer().vertexCount/3);
                    available=true;
                }
                if(!liveConfig.pwVegetationStatus.empty())liveConfig.pwVegetationStatus+="; ";
                liveConfig.pwVegetationStatus+=status;
            }
        }else {
            weights={1,0,0};
            _pwGrassMesh=openblack::resources::HashIdentifier(static_cast<openblack::MeshId>(pw::kVegetationMeshes[s.mesh]));
            available=meshes.Contains(_pwGrassMesh);
            if(available)variantBounds[0]=meshes.Handle(_pwGrassMesh)->GetBoundingBox();
            liveConfig.pwVegetationStatus=available?"Legacy vegetation mesh":"Legacy mesh unavailable";
        }
        for(unsigned k=0;k<3;++k){
            const float h=variantBounds[k].Size().y;
            if(!std::isfinite(h)||h<0.001f)weights[k]=0;
            _pwGrassBatches[k].slot=slots[k];
        }
        if(available&&(weights[0]+weights[1]+weights[2]>0)) {
            const auto eye=desc.camera->GetOrigin(Camera::Interpolation::Current);
            const glm::vec2 eyeXZ{eye.x,eye.z};
            const float range2=s.range*s.range;
            const auto distance2=[&](glm::vec2 p){auto d=p-eyeXZ;return glm::dot(d,d);};
            struct Exclusion {glm::vec2 low,high;};
            std::vector<Exclusion> exclusions;
            // Conservative transformed bounds of static buildings/footprint-bearing props.
            for(const auto& [key,batch]:context.instancedDrawDescs) {
                if(!meshes.Contains(key.meshId))continue;
                const auto object=meshes.Handle(key.meshId);
                if(!object->GetDebugName().starts_with("Building")&&object->GetFootprints().empty())continue;
                const auto b=object->GetBoundingBox();
                for(uint32_t j=0;j<batch.count;++j) {
                    const auto& m=context.instanceUniforms.at(batch.offset+j);
                    const glm::vec2 center{m[3].x,m[3].z};
                    const float radius=glm::length(b.Size())*std::max({glm::length(glm::vec3(m[0])),glm::length(glm::vec3(m[1])),glm::length(glm::vec3(m[2]))})+2;
                    if(distance2(center)>(s.range+radius)*(s.range+radius))continue;
                    Exclusion box{glm::vec2(std::numeric_limits<float>::max()),glm::vec2(-std::numeric_limits<float>::max())};
                    for(unsigned c=0;c<8;++c){
                        auto p=m*glm::vec4(c&1?b.maxima.x:b.minima.x,c&2?b.maxima.y:b.minima.y,c&4?b.maxima.z:b.minima.z,1);
                        box.low=glm::min(box.low,glm::vec2(p.x,p.z));box.high=glm::max(box.high,glm::vec2(p.x,p.z));
                    }
                    box.low-=glm::vec2(0.5f);box.high+=glm::vec2(0.5f);exclusions.push_back(box);
                }
            }
            {
                const float blockSize=LandIslandInterface::k_CellSize*LandIslandInterface::k_CellCount;
                std::vector<const LandBlock*> nearby;
                for(const auto& block:island.GetBlocks()) {
                    const auto p=block.GetMapPosition();
                    const auto q=glm::clamp(eyeXZ,p,p+glm::vec2(blockSize));
                    if(distance2(q)<(s.range+s.bleedMargin+15)*(s.range+s.bleedMargin+15))nearby.push_back(&block);
                }
                const unsigned budget=std::min(s.instanceLimit,_pwGrassIsLocal?std::min(131072u,1200000u/triangleCount):32768u);
                liveConfig.pwVegetationBudget=budget;
                const auto* albedo=island.PWVegetationAlbedo();
                const auto extent=island.GetExtent();
                std::array<float,256> layerModes{};
                for(unsigned i=0;i<std::min(256u,island.PWLayerCount());++i)layerModes[i]=island.PWLayerTiling(i);
                const bool canTint=_pwGrassIsLocal&&s.groundTint>0&&albedo&&!albedo->empty();
                auto sampleLayer=[&](unsigned layer,glm::vec3 p,glm::vec2 map) {
                    if(!albedo||layer>=albedo->size())return glm::vec3(0.5f);
                    const auto& im=(*albedo)[layer];
                    const float mode=layerModes[layer];
                    glm::vec2 uv;
                    if(mode<-1.5f){const auto span=extent.maximum-extent.minimum;uv={(p.z-extent.minimum.y)/std::max(span.y,1.0f),(p.x-extent.minimum.x)/std::max(span.x,1.0f)};}
                    else if(mode<0)uv={(p.z-map.y)/blockSize,(p.x-map.x)/blockSize};
                    else {const float repeats=mode>0?mode:liveConfig.pwTerrainTextureScale;uv=glm::vec2(p.z,p.x)*(repeats/blockSize);}
                    const auto rgb=pw::SampleGrassAlbedo(im.rgba.data(),im.width,uv.x,uv.y,mode>=0);
                    return glm::vec3(rgb[0],rgb[1],rgb[2]);
                };
                // World-space coverage contours. Spatial bins bound the neighbour search even
                // when bleed crosses an entirely different terrain triangle or a block edge.
                const bool bleed=s.bleedMargin>0&&s.bleedStrength>0&&std::any_of(s.bleedLayers.begin(),s.bleedLayers.end(),[](bool v){return v;});
                std::map<std::pair<int,int>,std::vector<pw::GrassSegment>> contours;
                auto bin=[](float v){return int(std::floor(v/16.0f));};
                if(bleed)for(const auto* block:nearby){
                    const auto map=block->GetMapPosition();
                    for(const auto& t:block->PWVegetationTriangles()){
                        if(!t.dry)continue;
                        std::array<pw::GrassPoint,3> points{};
                        std::array<float,3> values{};
                        for(unsigned k=0;k<3;++k){
                            points[k]={t.positions[k].x+map.x,t.positions[k].z+map.y};
                            const float blend=t.blend[k]/255.0f;
                            values[k]=std::lerp(s.layers[t.first[k]]?1.0f:0.0f,s.layers[t.second[k]]?1.0f:0.0f,blend);
                        }
                        pw::GrassSegment edge;
                        if(!pw::GrassContour(points,values,s.minCoverage,edge))continue;
                        const int x0=bin(std::min(edge.a[0],edge.b[0])-s.bleedMargin),x1=bin(std::max(edge.a[0],edge.b[0])+s.bleedMargin);
                        const int z0=bin(std::min(edge.a[1],edge.b[1])-s.bleedMargin),z1=bin(std::max(edge.a[1],edge.b[1])+s.bleedMargin);
                        for(int x=x0;x<=x1;++x)for(int z=z0;z<=z1;++z)contours[{x,z}].push_back(edge);
                    }
                }
                auto boundaryDistance=[&](float x,float z){
                    float d2=s.bleedMargin*s.bleedMargin;
                    const auto found=contours.find({bin(x),bin(z)});
                    if(found!=contours.end())for(const auto& edge:found->second)d2=std::min(d2,pw::GrassSegmentDistance2({x,z},edge));
                    return std::sqrt(d2);
                };
                struct CandidateTriangle {float distance;const LandBlock* block;size_t index;};
                std::vector<CandidateTriangle> order;
                const auto viewProjection=desc.camera->GetProjectionMatrix()*desc.camera->GetViewMatrix(Camera::Interpolation::Current);
                for(const auto* block:nearby){
                    const auto map=block->GetMapPosition();
                    const auto& tris=block->PWVegetationTriangles();
                    for(size_t i=0;i<tris.size();++i){
                        const auto& t=tris[i];if(!t.dry)continue;
                        bool allowed=false,bleedTarget=false;
                        for(unsigned k=0;k<3;++k){
                            allowed|=s.layers[t.first[k]]||s.layers[t.second[k]];
                            bleedTarget|=bleed&&(s.bleedLayers[t.first[k]]||s.bleedLayers[t.second[k]]);
                        }
                        if(!allowed&&!bleedTarget)continue;
                        if(!allowed&&bleedTarget){
                            bool nearEdge=false;
                            const auto center=(t.positions[0]+t.positions[1]+t.positions[2])/3.0f+glm::vec3(map.x,0,map.y);
                            for(int x=bin(center.x-15);x<=bin(center.x+15);++x)for(int z=bin(center.z-15);z<=bin(center.z+15);++z)
                                nearEdge|=contours.contains({x,z});
                            if(!nearEdge)continue;
                        }
                        const auto c=(t.positions[0]+t.positions[1]+t.positions[2])/3.0f+glm::vec3(map.x,0,map.y);
                        const auto delta=c-eye;const float dist=glm::dot(delta,delta);
                        if(dist>(s.range+15)*(s.range+15))continue;
                        // Conservative clip test of the triangle plus vegetation extent: never reject
                        // a near/behind-camera vertex or anything overlapping the expanded frustum.
                        bool left=true,right=true,bottom=true,top=true;
                        for(const auto& vertex:t.positions)for(float y:{-s.maxHeight,s.maxHeight*2.0f}){
                            const auto clip=viewProjection*glm::vec4(vertex+glm::vec3(map.x,y,map.y),1);
                            if(clip.w<=0){left=right=bottom=top=false;continue;}
                            const float margin=clip.w*1.35f+10.0f;
                            left&=clip.x<-margin;right&=clip.x>margin;bottom&=clip.y<-margin;top&=clip.y>margin;
                        }
                        if(left||right||bottom||top)continue;
                        order.push_back({dist,block,i});
                    }
                }
                std::sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.distance<b.distance;});
                const float time=static_cast<float>(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),1000.0));
                for(const auto& entry:order) {
                        if(accepted>=budget)break;
                        const auto* block=entry.block;const auto i=entry.index;
                        const auto bp=block->GetBlockPosition();const auto map=block->GetMapPosition();
                        const auto& t=block->PWVegetationTriangles()[i];
                        auto n=glm::cross(t.positions[1]-t.positions[0],t.positions[2]-t.positions[0]);
                        const float length=glm::length(n);if(length<0.001f)continue;
                        const float projectedArea=std::abs(n.y)*0.5f;
                        n/=length;if(n.y<0)n=-n;
                        const float slope=std::acos(std::clamp(n.y,0.0f,1.0f))*57.2957795f;
                        if(slope<s.minSlope||slope>=s.maxSlope)continue;
                        const auto center=(t.positions[0]+t.positions[1]+t.positions[2])/3.0f;
                        if(distance2(glm::vec2(center.x+map.x,center.z+map.y))>(s.range+15)*(s.range+15))continue;
                        const uint32_t seed=pw::GrassHash(uint32_t(bp.x)*73856093u^uint32_t(bp.y)*19349663u^uint32_t(i)*83492791u);
                        const float lodDensity=pw::GrassDistanceDensity(std::sqrt(entry.distance),s.range);
                        // Reduce the candidate work itself instead of generating and rejecting distant tufts.
                        const unsigned candidates=pw::GrassCandidateCount(projectedArea,s.density*lodDensity,seed);
                        for(unsigned j=0;j<candidates&&accepted<budget;++j) {
                            const uint32_t id=pw::GrassHash(seed+j*31337u);
                            const auto w=pw::GrassWeights(id);
                            auto p=t.positions[0]*w[0]+t.positions[1]*w[1]+t.positions[2]*w[2];
                            p.x+=map.x;p.z+=map.y;
                            const float d2=distance2(glm::vec2(p.x,p.z))+(p.y-eye.y)*(p.y-eye.y);
                            if(d2>=range2)continue;
                            const float coverage=pw::Coverage(s,t.first,t.second,t.blend,w);
                            float chance=pw::Suitability(s,coverage,slope,p.y,t.dry);
                            bool spilling=false;
                            if(chance<=0&&bleed&&coverage<s.minCoverage&&p.y>=s.minAltitude&&p.y<=s.maxAltitude){
                                const float target=pw::LayerCoverage(s.bleedLayers,t.first,t.second,t.blend,w);
                                if(target>=0.5f){
                                    const float noise=pw::GrassNoise(p.x/s.bleedPatchSize+73,p.z/s.bleedPatchSize-29);
                                    chance=pw::GrassBleedChance(boundaryDistance(p.x,p.z),s.bleedMargin,s.bleedStrength,noise,target);
                                    chance*=std::clamp((s.maxSlope-slope)/10.0f,0.0f,1.0f);
                                    spilling=chance>0;
                                }
                            }
                            if(chance<=0||pw::GrassRandom(id+2)>=chance)continue;
                            if(pw::GrassRandom(id+7)>=pw::GrassClump(p.x,p.z,s.clumpSize,s.clumpStrength))continue;
                            if(std::any_of(exclusions.begin(),exclusions.end(),[&](const auto& b){return p.x>=b.low.x&&p.x<=b.high.x&&p.z>=b.low.y&&p.z<=b.high.y;}))continue;
                            const float fade=pw::GrassFade(std::sqrt(d2),s.range);
                            const float height=(s.minHeight+(s.maxHeight-s.minHeight)*pw::GrassRandom(id+3))*fade*(spilling?0.75f:1.0f);
                            const unsigned variant=pw::ChooseGrassVariant(weights,pw::GrassRandom(id+8));
                            const auto& bounds=variantBounds[variant];
                            const float modelHeight=bounds.Size().y;
                            const bool tintEnabled=canTint&&slots[variant]>=8&&slots[variant]<=10;
                            if(height<0.015f)continue;
                            auto m=glm::translate(glm::mat4(1),p+glm::vec3(0,0.015f,0));
                            auto axis=glm::cross(glm::vec3(0,1,0),n);
                            if(s.alignment>0&&glm::length(axis)>0.001f)m=glm::rotate(m,slope*0.0174532925f*s.alignment,glm::normalize(axis));
                            m=glm::rotate(m,pw::GrassRandom(id+4)*6.2831853f,glm::vec3(0,1,0));
                            const float scale=height/modelHeight;
                            const float width=s.width*(0.8f+0.4f*pw::GrassRandom(id+6));
                            m=glm::scale(m,glm::vec3(scale*width,scale,scale*width));
                            m=glm::translate(m,glm::vec3(-bounds.Center().x,-bounds.minima.y,-bounds.Center().z));
                            const glm::vec4 sway(s.wind,s.wind*0.35f,time*1.5f,pw::GrassRandom(id+5)*6.2831853f);
                            glm::vec3 tint(1.0f);
                            if(tintEnabled) {
                                tint=glm::vec3(0);
                                for(unsigned k=0;k<3;++k) {
                                    const float b=t.blend[k]/255.0f;
                                    if(w[k]<0.0001f)continue;
                                    const auto first=sampleLayer(t.first[k],p,map);
                                    const auto second=t.first[k]==t.second[k]?first:sampleLayer(t.second[k],p,map);
                                    tint+=glm::mix(first,second,b)*w[k];
                                }
                            }
                            batches[variant].push_back({m,sway,glm::vec4(tint,tintEnabled?s.groundTint:0.0f)});
                            ++accepted;
                            farthest=std::max(farthest,std::sqrt(d2));
                        }
                }
            }
        }
    }
    if(grass&&!reuse&&_pwGrassIsLocal){
        _pwCacheRules=*rules;_pwCacheRevision=island.PWVegetationRevision();_pwCacheReload=liveConfig.pwVegetationReload;
        _pwCacheTiling=liveConfig.pwTerrainTextureScale;_pwCacheEye=eyeForCache;_pwCacheDirection=direction;
        _pwCacheProjection=projection;_pwCacheTime=scatterTime;_pwCacheBudget=liveConfig.pwVegetationBudget;
        _pwCacheFarthest=farthest;_pwCacheValid=true;
    }
    // Each variant draws its own contiguous span, but all use one scatter and shared cap.
    const float windTime=static_cast<float>(std::fmod(scatterTime,1000.0))*1.5f;
    for(unsigned k=0;k<3;++k){
        _pwGrassBatches[k].first=static_cast<uint32_t>(grassSway.size());
        _pwGrassBatches[k].count=static_cast<uint32_t>(batches[k].size());
        for(const auto& instance:batches[k]){matrices.push_back(instance.matrix);auto sway=instance.sway;sway.z=windTime;
            if(_pwWeather.active){const float gust=1.0f+1.1f*_pwWeather.sample.wind;sway.x*=gust;sway.y*=gust;}grassSway.push_back(sway);grassTint.push_back(instance.tint);}
    }
    _pwGrassCount=static_cast<uint32_t>(grassSway.size());
    liveConfig.pwVegetationInstances=_pwGrassCount;
    liveConfig.pwVegetationFarthest=farthest;liveConfig.pwVegetationCacheHit=reuse;
    liveConfig.pwVegetationScatterMs=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-scatterStart).count();
    const auto matrixBytes = matrices.size() * sizeof(glm::mat4);
    const auto swayBytes = (context.treeInstanceData.size()+grassSway.size()+grassTint.size()) * sizeof(glm::vec4);
	if (matrixBytes > std::numeric_limits<uint32_t>::max() || swayBytes > std::numeric_limits<uint32_t>::max() - matrixBytes)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Scene matrix buffer is too large");
		return false;
	}
	// Bind this storage buffer as matrices and as vec4s; sway data follows the matrices.
	_treeSwayOffset = static_cast<uint32_t>(matrixBytes / sizeof(glm::vec4));
    _pwGrassSwayOffset=_treeSwayOffset+static_cast<uint32_t>(context.treeInstanceData.size());
    _pwGrassTintOffset=_pwGrassSwayOffset+static_cast<uint32_t>(grassSway.size());
	std::vector<uint8_t> memory(matrixBytes + swayBytes);
	std::memcpy(memory.data(), matrices.data(), matrixBytes);
	for (size_t i = 0; i < context.treeInstanceData.size(); ++i)
	{
		std::memcpy(memory.data() + matrixBytes + i * sizeof(glm::vec4), &context.treeInstanceData[i].swayParams,
		            sizeof(glm::vec4));
	}
    if(!grassSway.empty())std::memcpy(memory.data()+matrixBytes+context.treeInstanceData.size()*sizeof(glm::vec4),
                                      grassSway.data(),grassSway.size()*sizeof(glm::vec4));
    if(!grassTint.empty())std::memcpy(memory.data()+matrixBytes+(context.treeInstanceData.size()+grassSway.size())*sizeof(glm::vec4),grassTint.data(),grassTint.size()*sizeof(glm::vec4));
	if (memory.size() > _sceneMatrixCapacity)
	{
		const SDL_GPUBufferCreateInfo info {.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
		                                    .size = static_cast<uint32_t>(memory.size())};
		auto* buffer = SDL_CreateGPUBuffer(_gpuDevice.get(), &info);
		if (buffer == nullptr)
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create scene matrices: {}", SDL_GetError());
			return false;
		}
		if (_sceneMatrices != nullptr)
		{
			SDL_ReleaseGPUBuffer(_gpuDevice.get(), _sceneMatrices);
		}
		_sceneMatrices = buffer;
		_sceneMatrixCapacity = info.size;
		SDL_SetGPUBufferName(_gpuDevice.get(), buffer, "Scene instances, bones and tree sway");
	}
	auto transfer = CreateTransferBuffer(_gpuDevice.get(), memory);
	if (!transfer)
	{
		return false;
	}
	auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
	if (copyPass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin scene upload: {}", SDL_GetError());
		return false;
	}
	const SDL_GPUTransferBufferLocation source {.transfer_buffer = transfer.get()};
	const SDL_GPUBufferRegion destination {.buffer = _sceneMatrices, .size = static_cast<uint32_t>(memory.size())};
	// Cycle when prior frames still reference the buffer; all passes below use
	// this frame's matrices without overwriting an in-flight draw.
	SDL_UploadToGPUBuffer(copyPass, &source, &destination, true);
	SDL_EndGPUCopyPass(copyPass);
	return true;
}

void RendererSdl3Gpu::DrawSky(SDL_GPUCommandBuffer* commandBuffer, SDL_GPURenderPass* renderPass,
                              SDL_GPUGraphicsPipeline* pipeline, const Camera& camera) const
{
	const auto& sky = Locator::skySystem::value();
	const auto viewProjection = camera.GetViewProjectionMatrix(Camera::Interpolation::Current);
	const auto& cfg=Locator::config::value();
    const bool clouds=_pwWeather.active&&cfg.pwWeatherEnabled&&!cfg.pwOriginalComparison&&bool(_pwCloudNoise);
    const auto sample=clouds?_pwWeather.sample:pw::WeatherSample{};
    const std::array<glm::vec4,4> skyData{{
        {sky.GetCurrentSkyType(),cfg.skyAlignment+1.0f,clouds?cfg.pwCloudOpacity:0.0f,sample.coverage},
        {camera.GetOrigin(Camera::Interpolation::Current),cfg.pwCloudAltitude},
        {_pwCloudOffset.x,_pwCloudOffset.y,cfg.pwCloudScale,sample.darkness},
        {sample.fog,_pwWeather.active&&cfg.pwLightning?_pwStorm.flash*cfg.pwLightningStrength:0.0f,std::cos(_pwStorm.azimuth),std::sin(_pwStorm.azimuth)}
    }};
    const auto& texture=sky.GetTexture();
    const auto& cloudTexture=clouds?*_pwCloudNoise:*_whiteTexture;
    const SDL_GPUTextureSamplerBinding bindings[2]{{toSdl(texture.handle),toSdl(texture.samplerHandle)},
        {toSdl(cloudTexture.handle),toSdl(cloudTexture.samplerHandle)}};
    SDL_BindGPUFragmentSamplers(renderPass,0,bindings,2);
	SDL_PushGPUVertexUniformData(commandBuffer, 0, &viewProjection, sizeof(viewProjection));
	SDL_PushGPUFragmentUniformData(commandBuffer, 0, skyData.data(), sizeof(skyData));
	DrawGeometry(renderPass, pipeline, sky.GetMesh().GetSubMeshes()[0]->GetMesh());
}

void RendererSdl3Gpu::DrawGeometry(SDL_GPURenderPass* renderPass, SDL_GPUGraphicsPipeline* pipeline, const Mesh& mesh,
                                   uint32_t instanceCount) const
{
	{
		const SDL_GPUBufferBinding bindings = {
		    .buffer = toSdl(mesh.GetVertexBuffer().handle),
		    .offset = 0,
		};
		SDL_BindGPUVertexBuffers(renderPass, 0, &bindings, 1);
	}
	if (mesh.IsIndexed())
	{
		const SDL_GPUBufferBinding bindings = {
		    .buffer = toSdl(mesh.GetIndexBuffer().handle),
		    .offset = 0,
		};
		SDL_BindGPUIndexBuffer(renderPass, &bindings,
		                       mesh.GetIndexBuffer().type == IndexBuffer::Type::Uint16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT
		                                                                               : SDL_GPU_INDEXELEMENTSIZE_32BIT);
	}
	SDL_BindGPUGraphicsPipeline(renderPass, pipeline);
	if (mesh.IsIndexed())
	{
		SDL_DrawGPUIndexedPrimitives(renderPass, mesh.GetIndexBuffer().count, instanceCount, 0, 0, 0);
	}
	else
	{
		SDL_DrawGPUPrimitives(renderPass, mesh.GetVertexBuffer().vertexCount, instanceCount, 0, 0);
	}
}

void RendererSdl3Gpu::Frame() noexcept
{
	// DrawScene submits and waits for an available swapchain image.
}

void RendererSdl3Gpu::RequestScreenshot(const std::filesystem::path& filepath) noexcept
{
	if (filepath.extension() != ".png")
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Screenshot output must be a PNG file: {}", filepath.string());
		return;
	}
	_screenshotPath = filepath;
}

[[nodiscard]] bool RendererSdl3Gpu::GetDebug() const noexcept
{
	// TODO(bwrsandman): Implement debug mode
	return false;
}

void RendererSdl3Gpu::SetDebug([[maybe_unused]] bool value) noexcept
{
	// TODO(bwrsandman): Implement debug mode
}

[[nodiscard]] bool RendererSdl3Gpu::GetProfile() const noexcept
{
	// TODO(bwrsandman): Implement profiling
	return false;
}

void RendererSdl3Gpu::SetProfile([[maybe_unused]] bool value) noexcept
{
	// TODO(bwrsandman): Implement profiling
}

void RendererSdl3Gpu::DrawMeshPrimitives(SDL_GPUCommandBuffer* commandBuffer, SDL_GPURenderPass* renderPass,
                                         const L3DMesh& mesh, const std::array<SDL_GPUGraphicsPipeline*, 6>& pipelines,
                                         uint32_t instanceCount, uint8_t subMeshIndex, bool drawAll, bool reduced, bool shadow, glm::vec3 eye, bool placedVegetation) const
{
	const auto& textures = Locator::resources::value().GetTextures();
	const auto config=PWRenderConfig(Locator::config::value());
	const bool original=config.pwOriginalComparison;
	const bool complete=!original&&mesh.IsPWCompleteModel();
	for (size_t index = 0; const auto& subMesh : mesh.GetSubMeshes())
	{
		const auto currentIndex = index++;
		if (subMeshIndex != std::numeric_limits<uint8_t>::max() && currentIndex != subMeshIndex)
		{
			continue;
		}
		if (complete && !subMesh->HasPWGeometry()) continue;
		if (!complete && !drawAll && !(original?subMesh->DrawOriginalInWorld():subMesh->DrawInWorld()))
		{
			continue;
		}
		const auto& geometry = original?subMesh->OriginalMesh():subMesh->GetMesh();
		const SDL_GPUBufferBinding vertices {toSdl(geometry.GetVertexBuffer().handle), 0};
		const SDL_GPUBufferBinding indices {toSdl((original?geometry.GetIndexBuffer():subMesh->IndexForLOD(reduced)).handle), 0};
		SDL_BindGPUVertexBuffers(renderPass, 0, &vertices, 1);
		SDL_BindGPUIndexBuffer(renderPass, &indices, SDL_GPU_INDEXELEMENTSIZE_16BIT);
		for (const auto& primitive : (original?subMesh->OriginalPrimitives():subMesh->PrimitivesForLOD(reduced)))
		{
			const bool cutout=primitive.alphaTest||primitive.thresholdAlpha;
			const bool legacyClean=placedVegetation&&!original&&config.pwCleanFoliage&&primitive.depthWrite&&primitive.blend==L3DSubMesh::Primitive::BlendMode::Standard;
            // Legacy chroma and non-depth-writing alpha materials also need coverage filtering.
            // Do not reinterpret additive or unrelated opaque materials.
            const bool clean=shadow?legacyClean:(placedVegetation&&!original&&config.pwCleanFoliage&&
                primitive.blend!=L3DSubMesh::Primitive::BlendMode::Additive&&
                (cutout||primitive.blend==L3DSubMesh::Primitive::BlendMode::Standard));
            if(shadow&&(primitive.blend==L3DSubMesh::Primitive::BlendMode::Additive||
			    (!cutout&&!clean&&(!primitive.depthWrite||primitive.blend!=L3DSubMesh::Primitive::BlendMode::Disabled)))) continue;
			const Texture2d* texture = _whiteTexture.get();
			if (const auto skin = mesh.GetSkins().find(primitive.skinID); skin != mesh.GetSkins().end())
			{
				texture = skin->second.get();
			}
			else if (textures.Contains(primitive.skinID))
			{
				const auto source=textures.Handle(primitive.skinID);
				texture = original?&*source:&source->Active();
			}
			const bool pbr=!shadow&&config.pwPBR&&primitive.blend!=L3DSubMesh::Primitive::BlendMode::Additive;
			const bool hasMap=pbr&&texture->pwMaterial;
			const auto* material=hasMap?texture->pwMaterial.get():_whiteTexture.get();
			const SDL_GPUTextureSamplerBinding bindings[2]{
			    {toSdl(texture->handle),toSdl(texture->samplerHandle)},
			    {toSdl(material->handle),toSdl(material->samplerHandle)}};
			SDL_BindGPUFragmentSamplers(renderPass,0,bindings,2);
			const float authoredThreshold=primitive.thresholdAlpha?primitive.alphaCutoutThreshold:0.0f;
            const float threshold=clean?(shadow?std::max(authoredThreshold,config.pwFoliageCutoff):config.pwFoliageCutoff):authoredThreshold;
            const bool softEdge=clean&&!shadow&&(config.pwFoliageEdgeSoftness>0.001f||config.pwFoliageCoverageDebug);
            const float coverageMode=softEdge?(config.pwFoliageCoverageDebug?4.0f:2.0f)+std::clamp(config.pwFoliageEdgeSoftness,0.0f,1.0f):((cutout||clean)?1.0f:0.0f);
			const glm::vec4 skyAlpha {Locator::skySystem::value().GetCurrentSkyType()*WeatherLight(),
			                          shadow&&(cutout||clean)?std::max(0.25f,threshold):threshold,
			                          shadow?0.0f:config.pwSoftLighting,
			                          shadow?0.0f:config.pwSurfaceRelief};
			const std::array<glm::vec4,3> materialSettings{{skyAlpha,{eye,pbr?std::clamp(config.pwPBRStrength,0.0f,1.0f):0.0f},{hasMap?1.0f:0.0f,std::clamp(config.pwPBRSpecular,0.0f,1.0f),coverageMode,(!shadow&&!cutout&&!clean)?WeatherWetness():0.0f}}};
			SDL_PushGPUFragmentUniformData(commandBuffer,0,materialSettings.data(),sizeof(materialSettings));
			const auto pipelineIndex = softEdge?(primitive.depthWrite?size_t(3):size_t(2)):
                (shadow?size_t(1):(clean?(primitive.depthWrite?size_t(1):size_t(0)):static_cast<size_t>(primitive.blend)*2+(primitive.depthWrite?1:0)));
			SDL_BindGPUGraphicsPipeline(renderPass, pipelines.at(pipelineIndex));
			SDL_DrawGPUIndexedPrimitives(renderPass, primitive.indicesCount, instanceCount, primitive.indicesOffset, 0, 0);
		}
	}
}

void RendererSdl3Gpu::DrawMesh(const L3DMesh& mesh, const L3DMeshSubmitDesc& desc, uint8_t subMeshIndex) const noexcept
{
	if (desc.camera == nullptr || desc.frameBuffer == nullptr || !desc.frameBuffer->depthStencilFormat ||
	    desc.frameBuffer->colorFormat != TextureFormat::RGBA8 ||
	    toSdl(*desc.frameBuffer->depthStencilFormat) !=
	        GetSupportedDepthStencilFormat(_gpuDevice.get(), TextureFormat::Depth24Stencil8))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "DrawMesh requires a camera and an RGBA8 framebuffer with depth");
		return;
	}
	if (subMeshIndex != std::numeric_limits<uint8_t>::max() && subMeshIndex >= mesh.GetSubMeshes().size())
	{
		SPDLOG_LOGGER_WARN(spdlog::get("graphics"), "Submesh {} is out of range for {}", subMeshIndex, mesh.GetDebugName());
		return;
	}
	std::vector<glm::mat4> matrices {glm::mat4(1.0f), glm::mat4(1.0f)};
	uint32_t boneCount = 1;
	if (mesh.IsBoned())
	{
		if (desc.modelMatrices != nullptr && desc.matrixCount > 0)
		{
			matrices.resize(1);
			matrices.insert(matrices.end(), desc.modelMatrices, desc.modelMatrices + desc.matrixCount);
			boneCount = desc.matrixCount;
		}
		else if (!mesh.GetBoneMatrices().empty())
		{
			matrices.resize(1);
			matrices.insert(matrices.end(), mesh.GetBoneMatrices().begin(), mesh.GetBoneMatrices().end());
			boneCount = static_cast<uint32_t>(mesh.GetBoneMatrices().size());
		}
	}
	else if (desc.modelMatrices != nullptr && desc.matrixCount > 0)
	{
		matrices[0] = desc.modelMatrices[0];
	}
	const auto boxOffset = static_cast<uint32_t>(matrices.size());
	if (desc.boundingBox != nullptr)
	{
		const auto box = mesh.GetBoundingBox();
		matrices.push_back(matrices[0] * glm::scale(glm::translate(glm::mat4(1.0f), box.Center()), box.Size()));
	}
	const auto byteCount = static_cast<uint32_t>(matrices.size() * sizeof(glm::mat4));
	const SDL_GPUBufferCreateInfo bufferInfo {.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, .size = byteCount};
	const GpuBuffer buffer {SDL_CreateGPUBuffer(_gpuDevice.get(), &bufferInfo), {_gpuDevice.get()}};
	auto transfer = CreateTransferBuffer(_gpuDevice.get(), {reinterpret_cast<const uint8_t*>(matrices.data()), byteCount});
	if (!buffer || !transfer)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to upload mesh matrices: {}", SDL_GetError());
		return;
	}
	auto* commandBuffer = SDL_AcquireGPUCommandBuffer(_gpuDevice.get());
	if (commandBuffer == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to acquire mesh command buffer: {}", SDL_GetError());
		return;
	}
	auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
	if (copyPass == nullptr)
	{
		SDL_CancelGPUCommandBuffer(commandBuffer);
		return;
	}
	const SDL_GPUTransferBufferLocation source {.transfer_buffer = transfer.get()};
	const SDL_GPUBufferRegion destination {.buffer = buffer.get(), .size = byteCount};
	SDL_UploadToGPUBuffer(copyPass, &source, &destination, false);
	SDL_EndGPUCopyPass(copyPass);
	const SDL_GPUColorTargetInfo colorTarget {
	    .texture = toSdl(desc.frameBuffer->colorAttachment),
	    .clear_color = {0x27 / 255.0f, 0x46 / 255.0f, 0x59 / 255.0f, 1.0f},
	    .load_op = SDL_GPU_LOADOP_CLEAR,
	    .store_op = SDL_GPU_STOREOP_STORE,
	    .cycle = true,
	};
	const SDL_GPUDepthStencilTargetInfo depthTarget {
	    .texture = toSdl(desc.frameBuffer->depthStencilAttachment),
	    .clear_depth = 0.0f,
	    .load_op = SDL_GPU_LOADOP_CLEAR,
	    .store_op = SDL_GPU_STOREOP_DONT_CARE,
	    .stencil_load_op = SDL_GPU_LOADOP_CLEAR,
	    .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
	    .cycle = true,
	};
	auto* pass = SDL_BeginGPURenderPass(commandBuffer, &colorTarget, 1, &depthTarget);
	if (pass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin mesh pass: {}", SDL_GetError());
		SDL_CancelGPUCommandBuffer(commandBuffer);
		return;
	}
	// Reflection materials already target the same RGBA8/depth formats as the viewer.
	const auto& pipelines = _pipelines[static_cast<size_t>(RenderPass::Reflection)];
	const auto viewProjection = desc.camera->GetViewProjectionMatrix(Camera::Projection::ReversedZ);
	const auto& island = Locator::terrainSystem::value();
	const auto extent = island.GetExtent();
	const MeshCamera data {
	    viewProjection, glm::vec4(extent.minimum, extent.maximum), {0, 1, boneCount, desc.morphWithTerrain ? 1u : 0u}};
	SDL_PushGPUVertexUniformData(commandBuffer, 0, &data, sizeof(data));
	auto* storage = buffer.get();
	SDL_BindGPUVertexStorageBuffers(pass, 0, &storage, 1);
	const auto& heightMap = island.GetHeightMap();
	const SDL_GPUTextureSamplerBinding heightBinding {toSdl(heightMap.handle), toSdl(heightMap.samplerHandle)};
	SDL_BindGPUVertexSamplers(pass, 0, &heightBinding, 1);
	DrawMeshPrimitives(commandBuffer, pass, mesh, pipelines.objects, 1, subMeshIndex, desc.drawAll,false,false,desc.camera->GetOrigin());
	if (desc.boundingBox != nullptr)
	{
		struct LineData
		{
			glm::mat4 viewProjection;
			glm::uvec4 offsets;
		};
		const LineData lineData {viewProjection, {boxOffset, 0, 0, 0}};
		SDL_PushGPUVertexUniformData(commandBuffer, 0, &lineData, sizeof(lineData));
		DrawGeometry(pass, _pipelines[static_cast<size_t>(RenderPass::MeshViewer)].lines, *desc.boundingBox);
	}
	SDL_EndGPURenderPass(pass);
	if (!SDL_SubmitGPUCommandBuffer(commandBuffer))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to submit mesh pass: {}", SDL_GetError());
	}
}

bool RendererSdl3Gpu::SubmitUpload(SDL_GPUCommandBuffer* commandBuffer) const noexcept
{
	constexpr size_t k_MaxPendingUploads = 32;
	auto* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commandBuffer);
	if (fence == nullptr)
	{
		return false;
	}
	_pendingUploads.push_back(fence);
	if (_pendingUploads.size() > k_MaxPendingUploads)
	{
		auto* oldest = _pendingUploads.front();
		_pendingUploads.pop_front();
		SDL_WaitForGPUFences(_gpuDevice.get(), true, &oldest, 1);
		SDL_ReleaseGPUFence(_gpuDevice.get(), oldest);
	}
	return true;
}

SDL_GPUBuffer* RendererSdl3Gpu::UploadBuffer(const std::string& name, std::span<const uint8_t> memory,
                                             bool indexBuffer) const noexcept
{
	const SDL_GPUBufferCreateInfo info = {
	    .usage = indexBuffer ? SDL_GPU_BUFFERUSAGE_INDEX : SDL_GPU_BUFFERUSAGE_VERTEX,
	    .size = static_cast<uint32_t>(memory.size_bytes()),
	};
	GpuBuffer buffer {SDL_CreateGPUBuffer(_gpuDevice.get(), &info), {_gpuDevice.get()}};
	if (!buffer)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create buffer {}: {}", name, SDL_GetError());
		return nullptr;
	}
	SDL_SetGPUBufferName(_gpuDevice.get(), buffer.get(), name.c_str());
	// TODO(bwrsandman): Maintain a transfer buffer to batch uploads.
	auto transfer = CreateTransferBuffer(_gpuDevice.get(), memory);
	if (!transfer)
	{
		return nullptr;
	}
	auto* commandBuffer = SDL_AcquireGPUCommandBuffer(_gpuDevice.get());
	if (commandBuffer == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to acquire upload command buffer: {}", SDL_GetError());
		return nullptr;
	}
	auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
	if (copyPass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin buffer upload: {}", SDL_GetError());
		SDL_CancelGPUCommandBuffer(commandBuffer);
		return nullptr;
	}
	const SDL_GPUTransferBufferLocation location = {.transfer_buffer = transfer.get(), .offset = 0};
	const SDL_GPUBufferRegion region = {
	    .buffer = buffer.get(), .offset = 0, .size = static_cast<uint32_t>(memory.size_bytes())};
	SDL_UploadToGPUBuffer(copyPass, &location, &region, false);
	SDL_EndGPUCopyPass(copyPass);
	if (!SubmitUpload(commandBuffer))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to submit buffer upload: {}", SDL_GetError());
		return nullptr;
	}
	return buffer.release();
}

VertexBufferUniquePtr RendererSdl3Gpu::CreateVertexBuffer(std::string name, std::span<const uint8_t> memory,
                                                          VertexDecl decl) noexcept
{
	// Preserve the engine's packed vertex ABI: byte attributes occupy four bytes,
	// and short attributes occupy four or eight bytes.
	static constexpr std::array<std::array<uint32_t, 4>, 3> k_Strides = {{{4, 4, 4, 4}, {4, 4, 8, 8}, {4, 8, 12, 16}}};
	uint32_t stride = 0;
	for (const auto& attrib : decl)
	{
		if (attrib.num < 1 || attrib.num > 4 || static_cast<size_t>(attrib.type) >= k_Strides.size())
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid vertex declaration for {}", name);
			return nullptr;
		}
		stride += k_Strides.at(static_cast<size_t>(attrib.type)).at(attrib.num - 1);
	}
	if (stride == 0 || memory.empty() || memory.size_bytes() > std::numeric_limits<uint32_t>::max() ||
	    memory.size_bytes() % stride != 0)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid vertex data size for {}", name);
		return nullptr;
	}
	auto* buffer = UploadBuffer(name, memory, false);
	if (buffer == nullptr)
	{
		return nullptr;
	}
	auto* result = new (std::nothrow) VertexBuffer {std::move(name), static_cast<uint32_t>(memory.size_bytes() / stride),
	                                                stride, fromSdl<VertexBufferHandle>(buffer)};
	if (result == nullptr)
	{
		SDL_ReleaseGPUBuffer(_gpuDevice.get(), buffer);
		return nullptr;
	}
	return {result, [device = _gpuDevice.get()](VertexBuffer* vertexBuffer) {
		        SDL_ReleaseGPUBuffer(device, toSdl(vertexBuffer->handle));
		        delete vertexBuffer;
	        }};
}

IndexBufferUniquePtr RendererSdl3Gpu::CreateIndexBuffer(std::string name, std::span<const uint8_t> memory,
                                                        IndexBuffer::Type type) noexcept
{
	if (memory.empty() || memory.size_bytes() > std::numeric_limits<uint32_t>::max() ||
	    memory.size_bytes() % IndexBuffer::GetTypeSize(type) != 0)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid index data size for {}", name);
		return nullptr;
	}
	auto* buffer = UploadBuffer(name, memory, true);
	if (buffer == nullptr)
	{
		return nullptr;
	}
	auto* result = new (std::nothrow)
	    IndexBuffer {std::move(name), static_cast<uint32_t>(memory.size_bytes() / IndexBuffer::GetTypeSize(type)), type,
	                 fromSdl<IndexBufferHandle>(buffer)};
	if (result == nullptr)
	{
		SDL_ReleaseGPUBuffer(_gpuDevice.get(), buffer);
		return nullptr;
	}
	return {result, [device = _gpuDevice.get()](IndexBuffer* indexBuffer) {
		        SDL_ReleaseGPUBuffer(device, toSdl(indexBuffer->handle));
		        delete indexBuffer;
	        }};
}

Texture2dUniquePtr RendererSdl3Gpu::CreateTexture2d(std::string name, std::span<const uint8_t> memory, glm::u16vec2 resolution,
                                                    uint16_t layers, TextureFormat format, Wrapping wrapping,
                                                    Filter filter) noexcept
{
	if (resolution.x == 0 || resolution.y == 0 || layers == 0)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid texture dimensions for {}", name);
		return nullptr;
	}
	auto sdlFormat = toSdl(format);
	auto bytesPerLayer = SDL_CalculateGPUTextureFormatSize(sdlFormat, resolution.x, resolution.y, 1);
	const auto uploadSize = static_cast<uint64_t>(bytesPerLayer) * layers;
	if (bytesPerLayer == 0 || memory.size_bytes() < uploadSize || uploadSize > std::numeric_limits<uint32_t>::max())
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid texture data size for {}", name);
		return nullptr;
	}
	// DDS inputs may contain trailing mip data; the current texture has only its base level.
	memory = memory.first(static_cast<size_t>(uploadSize));
	const auto textureType = layers == 1 ? SDL_GPU_TEXTURETYPE_2D : SDL_GPU_TEXTURETYPE_2D_ARRAY;
	std::vector<uint8_t> decoded;
	const bool blockCompressed = sdlFormat == SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM ||
	                             sdlFormat == SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM ||
	                             sdlFormat == SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
	if (blockCompressed &&
	    !SDL_GPUTextureSupportsFormat(_gpuDevice.get(), sdlFormat, textureType, SDL_GPU_TEXTUREUSAGE_SAMPLER))
	{
		decoded = DecodeBlockCompressed(sdlFormat, memory, resolution.x, resolution.y, layers);
		sdlFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
		format = TextureFormat::RGBA8;
		bytesPerLayer = SDL_CalculateGPUTextureFormatSize(sdlFormat, resolution.x, resolution.y, 1);
		memory = decoded;
	}
	pw::MipChain mipChain;
	try
	{
		if(filter==Filter::TerrainMipmap&&format==TextureFormat::RGBA8)
			mipChain=pw::BuildRGBA8ArrayMipChain(memory,resolution.x,resolution.y,layers);
		else if((filter==Filter::LinearMipmap||filter==Filter::LinearDataMipmap)&&layers==1&&format==TextureFormat::RGBA8&&resolution.x<=2048&&resolution.y<=2048)
			mipChain=pw::BuildRGBA8MipChain(memory,resolution.x,resolution.y,filter!=Filter::LinearDataMipmap);
	}
	catch(const std::exception& e)
	{
		SPDLOG_LOGGER_WARN(spdlog::get("graphics"),"Mip generation fallback for {}: {}",name,e.what());
		mipChain={};
	}
	if(!mipChain.levels.empty()) memory=mipChain.pixels;
	else if(filter==Filter::TerrainMipmap)
		SPDLOG_LOGGER_WARN(spdlog::get("graphics"),"Terrain mip budget unavailable for {}; using base level",name);
	const uint32_t levels=std::max(1u,static_cast<uint32_t>(mipChain.levels.size()));
	const SDL_GPUTextureCreateInfo info = {
	    .type = textureType,
	    .format = sdlFormat,
	    .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
	    .width = resolution.x,
	    .height = resolution.y,
	    .layer_count_or_depth = layers,
	    .num_levels = levels,
	    .sample_count = SDL_GPU_SAMPLECOUNT_1,
	};
	GpuTexture texture {SDL_CreateGPUTexture(_gpuDevice.get(), &info), {_gpuDevice.get()}};
	if (!texture)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create texture {}: {}", name, SDL_GetError());
		return nullptr;
	}
	SDL_GPUSamplerCreateInfo samplerInfo = {
	    .min_filter = toSdl(filter),
	    .mag_filter = toSdl(filter),
	    .mipmap_mode = levels>1?SDL_GPU_SAMPLERMIPMAPMODE_LINEAR:SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
	    .address_mode_u = toSdl(wrapping),
	    .address_mode_v = toSdl(wrapping),
	    .address_mode_w = toSdl(wrapping),
	    .max_anisotropy = filter==Filter::TerrainMipmap&&levels>1?4.0f:1.0f,
	    .max_lod = static_cast<float>(levels-1),
	    .enable_anisotropy = filter==Filter::TerrainMipmap&&levels>1,
	};
	GpuSampler sampler {SDL_CreateGPUSampler(_gpuDevice.get(), &samplerInfo), {_gpuDevice.get()}};
	if(!sampler&&samplerInfo.enable_anisotropy)
	{
		samplerInfo.enable_anisotropy=false;samplerInfo.max_anisotropy=1.0f;
		sampler.reset(SDL_CreateGPUSampler(_gpuDevice.get(),&samplerInfo));
	}
	if (!sampler)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create sampler for {}: {}", name, SDL_GetError());
		return nullptr;
	}
	SDL_SetGPUTextureName(_gpuDevice.get(), texture.get(), name.c_str());
	auto transfer = CreateTransferBuffer(_gpuDevice.get(), memory);
	if (!transfer)
	{
		return nullptr;
	}
	auto* commandBuffer = SDL_AcquireGPUCommandBuffer(_gpuDevice.get());
	if (commandBuffer == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to acquire texture upload command buffer: {}", SDL_GetError());
		return nullptr;
	}
	auto* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
	if (copyPass == nullptr)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to begin texture upload: {}", SDL_GetError());
		SDL_CancelGPUCommandBuffer(commandBuffer);
		return nullptr;
	}
	SDL_GPUTextureTransferInfo location = {.transfer_buffer = transfer.get(), .offset = 0};
	SDL_GPUTextureRegion region = {.texture = texture.get(),
	                               .mip_level = 0,
	                               .layer = 0,
	                               .x = 0,
	                               .y = 0,
	                               .z = 0,
	                               .w = resolution.x,
	                               .h = resolution.y,
	                               .d = 1};
	const size_t layerStride=levels>1?mipChain.pixels.size()/layers:bytesPerLayer;
	for (uint16_t i = 0; i < layers; ++i)
	{
		region.layer=i;
		for(uint32_t level=0;level<levels;++level)
		{
			const auto offset=levels>1?mipChain.levels[level].offset:0;
			location.offset=static_cast<uint32_t>(size_t(i)*layerStride+offset);
			region.mip_level=level;
			region.w=levels>1?mipChain.levels[level].w:resolution.x;
			region.h=levels>1?mipChain.levels[level].h:resolution.y;
			SDL_UploadToGPUTexture(copyPass,&location,&region,false);
		}
	}
	SDL_EndGPUCopyPass(copyPass);
	if (!SubmitUpload(commandBuffer))
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to submit texture upload: {}", SDL_GetError());
		return nullptr;
	}
	auto* result = new (std::nothrow)
	    Texture2d {std::move(name), fromSdl(texture.get()), fromSdl(sampler.get()), resolution, layers, format};
	if (result == nullptr)
	{
		return nullptr;
	}
	std::ignore = texture.release();
	std::ignore = sampler.release();
	return {result, [device = _gpuDevice.get()](Texture2d* texture2d) {
		        SDL_ReleaseGPUSampler(device, toSdl(texture2d->samplerHandle));
		        SDL_ReleaseGPUTexture(device, toSdl(texture2d->handle));
		        delete texture2d;
	        }};
}

std::unique_ptr<FrameBuffer> RendererSdl3Gpu::CreateFrameBuffer(std::string name, glm::u16vec2 resolution,
                                                                TextureFormat colorFormat,
                                                                std::optional<TextureFormat> depthStencilFormat) noexcept
{
	if (resolution.x == 0 || resolution.y == 0)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Invalid render target dimensions for {}", name);
		return nullptr;
	}
	const SDL_GPUTextureCreateInfo info = {
	    .type = SDL_GPU_TEXTURETYPE_2D,
	    .format = toSdl(colorFormat),
	    .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
	    .width = resolution.x,
	    .height = resolution.y,
	    .layer_count_or_depth = 1,
	    .num_levels = 1,
	    .sample_count = SDL_GPU_SAMPLECOUNT_1,
	};
	GpuTexture texture {SDL_CreateGPUTexture(_gpuDevice.get(), &info), {_gpuDevice.get()}};
	if (!texture)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create render target {}: {}", name, SDL_GetError());
		return nullptr;
	}
	GpuTexture depthStencil {nullptr, {_gpuDevice.get()}};
	if (depthStencilFormat)
	{
		const auto format = GetSupportedDepthStencilFormat(_gpuDevice.get(), *depthStencilFormat);
		if (!SDL_GPUTextureSupportsFormat(_gpuDevice.get(), format, SDL_GPU_TEXTURETYPE_2D,
		                                  SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Unsupported depth/stencil format for {}", name);
			return nullptr;
		}
		auto depthInfo = info;
		depthInfo.format = format;
		depthInfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
		depthStencil.reset(SDL_CreateGPUTexture(_gpuDevice.get(), &depthInfo));
		if (!depthStencil)
		{
			SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create depth/stencil target {}: {}", name, SDL_GetError());
			return nullptr;
		}
		depthStencilFormat = fromSdl(format);
		SDL_SetGPUTextureName(_gpuDevice.get(), depthStencil.get(), (name + "_depthStencil").c_str());
	}
	const SDL_GPUSamplerCreateInfo samplerInfo = {
	    .min_filter = SDL_GPU_FILTER_LINEAR,
	    .mag_filter = SDL_GPU_FILTER_LINEAR,
	    .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
	    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
	    .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
	};
	GpuSampler sampler {SDL_CreateGPUSampler(_gpuDevice.get(), &samplerInfo), {_gpuDevice.get()}};
	if (!sampler)
	{
		SPDLOG_LOGGER_ERROR(spdlog::get("graphics"), "Failed to create render target sampler {}: {}", name, SDL_GetError());
		return nullptr;
	}
	SDL_SetGPUTextureName(_gpuDevice.get(), texture.get(), name.c_str());
	auto* color = texture.release();
	auto* colorSampler = sampler.release();
	auto* depth = depthStencil.release();
	return std::make_unique<FrameBuffer>(std::move(name), resolution, colorFormat, depthStencilFormat, fromSdl(color),
	                                     fromSdl(colorSampler), fromSdl(depth),
	                                     [device = _gpuDevice.get(), color, colorSampler, depth] {
		                                     SDL_ReleaseGPUSampler(device, colorSampler);
		                                     SDL_ReleaseGPUTexture(device, color);
		                                     if (depth != nullptr)
		                                     {
			                                     SDL_ReleaseGPUTexture(device, depth);
		                                     }
	                                     });
}

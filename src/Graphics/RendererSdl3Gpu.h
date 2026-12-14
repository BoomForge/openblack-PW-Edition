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
#include <deque>
#include <map>

#include <entt/fwd.hpp>

#include "Graphics/RendererInterface.h"
#include "Resources/PWVegetation.h"
#include "Resources/PWWeather.h"

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Locator interface implementations should only be included in Locator.cpp, use interface instead."
#endif

struct SDL_GPUDevice;
struct SDL_GPUCommandBuffer;
struct SDL_GPUGraphicsPipeline;
struct SDL_GPUSampler;
struct SDL_GPURenderPass;
struct SDL_GPUTexture;
struct SDL_GPUBuffer;
struct SDL_GPUFence;
struct SDL_Window;

namespace openblack::graphics
{
class L3DSubMesh;
class Mesh;

class RendererSdl3Gpu final: public RendererInterface
{
public:
	struct Pipelines
	{
		SDL_GPUGraphicsPipeline* sky;
		SDL_GPUGraphicsPipeline* water;
		SDL_GPUGraphicsPipeline* terrain;
		SDL_GPUGraphicsPipeline* sprites;
		SDL_GPUGraphicsPipeline* footprints;
		SDL_GPUGraphicsPipeline* lines;
        SDL_GPUGraphicsPipeline* rain=nullptr;
		std::array<SDL_GPUGraphicsPipeline*, 6> objects {}; // blend mode and depth writes
		std::array<SDL_GPUGraphicsPipeline*, 6> vegetation {};

		void Release(SDL_GPUDevice* device) noexcept;
	};

	static std::unique_ptr<RendererInterface> Create(bool vsync) noexcept;

	~RendererSdl3Gpu() noexcept final;

	[[nodiscard]] void* GetDevice() const noexcept final { return _gpuDevice.get(); }

	void DrawScene(const DrawSceneDesc& drawDesc) noexcept final;
	void Frame() noexcept final;
	void RequestScreenshot(const std::filesystem::path& filepath) noexcept final;
	[[nodiscard]] bool GetDebug() const noexcept final;
	void SetDebug(bool value) noexcept final;
	[[nodiscard]] bool GetProfile() const noexcept final;
	void SetProfile(bool value) noexcept final;

	void DrawMesh(const L3DMesh& mesh, const L3DMeshSubmitDesc& desc, uint8_t subMeshIndex) const noexcept final;

	[[nodiscard]] VertexBufferUniquePtr CreateVertexBuffer(std::string name, std::span<const uint8_t> memory,
	                                                       VertexDecl decl) noexcept final;
	[[nodiscard]] IndexBufferUniquePtr CreateIndexBuffer(std::string name, std::span<const uint8_t> memory,
	                                                     IndexBuffer::Type type) noexcept final;
	[[nodiscard]] Texture2dUniquePtr CreateTexture2d(std::string name, std::span<const uint8_t> memory, glm::u16vec2 resolution,
	                                                 uint16_t layers, TextureFormat format, Wrapping wrapping,
	                                                 Filter filter) noexcept final;

	[[nodiscard]] std::unique_ptr<FrameBuffer>
	CreateFrameBuffer(std::string name, glm::u16vec2 resolution, TextureFormat colorFormat,
	                  std::optional<TextureFormat> depthStencilFormat) noexcept final;

private:
	struct SdlGpuDeleter
	{
		SDL_Window* window = nullptr;
		void operator()(SDL_GPUDevice* device) const noexcept;
	};

	[[nodiscard]] SDL_GPUBuffer* UploadBuffer(const std::string& name, std::span<const uint8_t> memory,
	                                          bool indexBuffer) const noexcept;
	[[nodiscard]] bool SubmitUpload(SDL_GPUCommandBuffer* commandBuffer) const noexcept;
	[[nodiscard]] bool ResizeDepthStencil(glm::uvec2 resolution) noexcept;
	void DrawGeometry(SDL_GPURenderPass* renderPass, SDL_GPUGraphicsPipeline* pipeline, const Mesh& mesh,
	                  uint32_t instanceCount = 1) const;
	void DrawMeshPrimitives(SDL_GPUCommandBuffer* commandBuffer, SDL_GPURenderPass* renderPass, const L3DMesh& mesh,
	                        const std::array<SDL_GPUGraphicsPipeline*, 6>& pipelines, uint32_t instanceCount,
	                        uint8_t subMeshIndex, bool drawAll, bool reduced = false, bool shadow = false, glm::vec3 eye = glm::vec3(0), bool placedVegetation = false) const;
	[[nodiscard]] bool UploadSceneMatrices(SDL_GPUCommandBuffer* commandBuffer, const DrawSceneDesc& desc) noexcept;
	void DrawSky(SDL_GPUCommandBuffer* commandBuffer, SDL_GPURenderPass* renderPass, SDL_GPUGraphicsPipeline* pipeline,
	             const Camera& camera) const;
	[[nodiscard]] bool DrawPass(const DrawSceneDesc& desc, SDL_GPUCommandBuffer* commandBuffer, SDL_GPUTexture* defaultTarget,
	                            SDL_GPUTexture* defaultDepthStencil = nullptr, bool hdr = false, bool shadow = false) const noexcept;
	[[nodiscard]] bool PrepareShadowTarget(unsigned size, TextureFormat colorFormat) noexcept;

	RendererSdl3Gpu(std::unique_ptr<SDL_GPUDevice, SdlGpuDeleter>&& device,
	                const std::array<Pipelines, static_cast<size_t>(RenderPass::_count)>& pipelines) noexcept;
	std::unique_ptr<SDL_GPUDevice, SdlGpuDeleter> _gpuDevice;
	std::array<Pipelines, static_cast<size_t>(RenderPass::_count)> _pipelines;
	std::optional<std::filesystem::path> _screenshotPath;
	SDL_GPUBuffer* _sceneMatrices {};
	std::unique_ptr<Mesh> _spriteQuad;
	uint32_t _sceneMatrixCapacity {};
	uint32_t _treeMatrixOffset {};
	uint32_t _treeSwayOffset {};
    uint32_t _pwGrassOffset {},_pwGrassSwayOffset {},_pwGrassTintOffset {},_pwGrassCount {};
    entt::id_type _pwGrassMesh {};
    struct LocalGrassAsset {
        std::unique_ptr<Mesh> geometry;
        Texture2dUniquePtr texture;
        glm::vec3 low{},high{};
        uint32_t reload{};
        bool attempted=false;
        float luma=0.5f;
        std::string status;
    };
    std::array<LocalGrassAsset,8> _pwLocalGrass;
    struct GrassBatch {int slot=-1;uint32_t first=0,count=0;};
    std::array<GrassBatch,3> _pwGrassBatches{};
    bool _pwGrassIsLocal {false};
    struct PendingGrass {glm::mat4 matrix;glm::vec4 sway,tint;};
    std::array<std::vector<PendingGrass>,3> _pwCachedGrass;
    pw::VegetationSettings _pwCacheRules;
    uint64_t _pwCacheRevision=0;
    uint32_t _pwCacheReload=0,_pwCacheBudget=0;
    float _pwCacheTiling=0,_pwCacheFarthest=0;
    double _pwCacheTime=0;
    glm::vec3 _pwCacheEye{},_pwCacheDirection{};
    glm::mat4 _pwCacheProjection{1};
    bool _pwCacheValid=false;
    bool LoadLocalVegetation(int slot,uint32_t reload,std::string& error);
	uint32_t _identityMatrixOffset {};
	std::map<entt::id_type, uint32_t> _entityBoneOffsets;
	Texture2dUniquePtr _whiteTexture;
    Texture2dUniquePtr _pwFoamTexture;
    uint32_t _pwFoamReload=0;
    bool _pwFoamAttempted=false,_pwFoamOverride=false;
    void PrepareFoamTexture() noexcept;
    Texture2dUniquePtr _pwCloudNoise;
    bool _pwCloudAttempted=false;
    pw::WeatherController _pwWeather;
    pw::StormEffects _pwStorm;
    uint32_t _pwTestLightning=0;
    float WeatherWetness() const noexcept;
    double _pwWeatherLastTime=0;
    glm::vec2 _pwCloudOffset{0};
    uint32_t _pwWeatherApplyNow=0;
    void UpdateWeather() noexcept;
    float WeatherLight() const noexcept;
    struct RainSplash {glm::vec3 position{},normal{0,1,0};float age=1,lifetime=0,size=0;};
    std::array<RainSplash,pw::kRainSplashCap> _pwSplashes{};
    uint32_t _pwSplashSeed=0;
    float _pwSplashAccumulator=0;
    double _pwRainLastTime=0,_pwRainClock=0;
    uint64_t _pwRainIslandRevision=0;
    void UpdateRain(const DrawSceneDesc& desc) noexcept;
    void DrawRain(SDL_GPUCommandBuffer*,SDL_GPURenderPass*,SDL_GPUGraphicsPipeline*,const Camera&) const;
	SDL_GPUTexture* _depthStencil {};
	bool _depthSampleable {};
	SDL_GPUGraphicsPipeline* _postPipeline {};
    SDL_GPUGraphicsPipeline* _finalAAPipeline {};
    std::unique_ptr<FrameBuffer> _finalAAScene;
	std::unique_ptr<FrameBuffer> _postScene;
	std::unique_ptr<FrameBuffer> _shadowColor;
	SDL_GPUTexture* _shadowDepth {};
	Pipelines _hdrPipelines {};
	bool _hdrAvailable {};
	glm::uvec2 _depthStencilResolution {};
	mutable std::deque<SDL_GPUFence*> _pendingUploads;
};
} // namespace openblack::graphics

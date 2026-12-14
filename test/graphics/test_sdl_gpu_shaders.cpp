/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include <cstdio>
#include <cstdlib>
#include <array>
#include <cstring>
#include <cstdint>

#include <SDL3/SDL.h>

#include "generated/shaders/footprint.slang.spv.h"
#include "generated/shaders/line.slang.spv.h"
#include "generated/shaders/post.slang.spv.h"
#include "generated/shaders/finalaa.slang.spv.h"
#include "generated/shaders/rain.slang.spv.h"
#include "generated/shaders/terrain.slang.spv.h"
#include "generated/shaders/sky.slang.spv.h"
#include "generated/shaders/sprite.slang.spv.h"
#include "generated/shaders/vegetation.slang.spv.h"

static_assert(k_TerrainVertexShaderCreateInfo.num_samplers == 1);
static_assert(k_TerrainFragmentShaderCreateInfo.num_samplers == 5);
static_assert(k_TerrainFragmentShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_RainVertexBufferDescriptionByVertex.pitch == 8);
static_assert(k_RainVertexShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_RainFragmentShaderCreateInfo.num_samplers == 0);
static_assert(k_RainFragmentShaderCreateInfo.num_uniform_buffers == 0);
static_assert(k_FinalaaVertexBufferDescriptionByVertex.pitch == 8);
static_assert(k_FinalaaFragmentShaderCreateInfo.num_samplers == 1);
static_assert(k_FinalaaFragmentShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_PostVertexBufferDescriptionByVertex.pitch == 8);
static_assert(k_PostFragmentShaderCreateInfo.num_samplers == 4);
static_assert(k_PostFragmentShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_SkyVertexBufferDescriptionByVertex.pitch == 36);
static_assert(k_SkyVertexAttributes[3].offset == 32);
static_assert(k_SpriteVertexBufferDescriptionByVertex.pitch == 8);
static_assert(k_SpriteVertexShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_SpriteFragmentShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_SpriteFragmentShaderCreateInfo.num_samplers == 1);
static_assert(k_FootprintVertexBufferDescriptionByVertex.pitch == 16);
static_assert(k_FootprintVertexAttributes[1].offset == 8);
static_assert(k_FootprintVertexShaderCreateInfo.num_storage_buffers == 1);
static_assert(k_FootprintVertexShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_FootprintFragmentShaderCreateInfo.num_samplers == 1);
static_assert(k_VegetationVertexBufferDescriptionByVertex.pitch == 36);
static_assert(k_VegetationVertexAttributes[3].offset == 32);
static_assert(k_VegetationVertexShaderCreateInfo.num_storage_buffers == 2);
static_assert(k_VegetationVertexShaderCreateInfo.num_samplers == 1);
static_assert(k_VegetationVertexShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_VegetationFragmentShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_VegetationFragmentShaderCreateInfo.num_samplers == 2);
static_assert(k_LineVertexBufferDescriptionByVertex.pitch == 32);
static_assert(k_LineVertexAttributes[1].offset == 16);
static_assert(k_LineVertexShaderCreateInfo.num_storage_buffers == 1);
static_assert(k_LineVertexShaderCreateInfo.num_uniform_buffers == 1);
static_assert(k_LineFragmentShaderCreateInfo.num_samplers == 0);
static_assert(k_LineFragmentShaderCreateInfo.num_uniform_buffers == 0);

bool CheckPipeline(SDL_GPUDevice* device, const char* name, const SDL_GPUShaderCreateInfo& vertexInfo,
                   const SDL_GPUShaderCreateInfo& fragmentInfo, const SDL_GPUVertexInputState& inputState,
                   SDL_GPUPrimitiveType primitiveType = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST)
{
	auto* vs = SDL_CreateGPUShader(device, &vertexInfo);
	auto* fs = SDL_CreateGPUShader(device, &fragmentInfo);
	if (vs == nullptr || fs == nullptr)
	{
		std::fprintf(stderr, "%s shader create: %s\n", name, SDL_GetError());
		if (vs != nullptr)
		{
			SDL_ReleaseGPUShader(device, vs);
		}
		if (fs != nullptr)
		{
			SDL_ReleaseGPUShader(device, fs);
		}
		return false;
	}
	const SDL_GPUColorTargetDescription target = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
	const SDL_GPUGraphicsPipelineCreateInfo pipelineInfo = {
	    .vertex_shader = vs,
	    .fragment_shader = fs,
	    .vertex_input_state = inputState,
	    .primitive_type = primitiveType,
	    .rasterizer_state = {.enable_depth_clip = true},
	    .multisample_state = {.sample_count = SDL_GPU_SAMPLECOUNT_1},
	    .target_info = {.color_target_descriptions = &target, .num_color_targets = 1},
	};
	auto* pipeline = SDL_CreateGPUGraphicsPipeline(device, &pipelineInfo);
	if (pipeline == nullptr)
	{
		std::fprintf(stderr, "%s pipeline create: %s\n", name, SDL_GetError());
	}
	else
	{
		SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
		std::printf("SDL GPU %s shaders and pipeline: PASS\n", name);
	}
	SDL_ReleaseGPUShader(device, vs);
	SDL_ReleaseGPUShader(device, fs);
	return pipeline != nullptr;
}

// Draw an actual synthetic dark staircase edge through the final AA shader,
// then download the result. Pipeline creation alone cannot detect a no-op filter.
bool CheckFinalAAPixels(SDL_GPUDevice* device)
{
    constexpr unsigned side=32,bytes=side*side*4;
    std::array<uint8_t,bytes> source{};
    for(unsigned y=0;y<side;++y)for(unsigned x=0;x<side;++x){
        const uint8_t value=x>=y?72:24;
        const unsigned k=(y*side+x)*4;
        source[k]=source[k+1]=source[k+2]=value;source[k+3]=255;
    }
    const float verts[]={-1,-1,1,-1,1,1,-1,-1,1,1,-1,1};
    SDL_GPUTextureCreateInfo ti{};
    ti.type=SDL_GPU_TEXTURETYPE_2D;ti.format=SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.width=side;ti.height=side;ti.layer_count_or_depth=1;ti.num_levels=1;ti.sample_count=SDL_GPU_SAMPLECOUNT_1;
    ti.usage=SDL_GPU_TEXTUREUSAGE_SAMPLER;
    auto* input=SDL_CreateGPUTexture(device,&ti);
    ti.usage=SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    auto* output=SDL_CreateGPUTexture(device,&ti);
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter=si.mag_filter=SDL_GPU_FILTER_LINEAR;
    si.address_mode_u=si.address_mode_v=si.address_mode_w=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    auto* sampler=SDL_CreateGPUSampler(device,&si);
    SDL_GPUBufferCreateInfo bi{};bi.usage=SDL_GPU_BUFFERUSAGE_VERTEX;bi.size=sizeof(verts);
    auto* vb=SDL_CreateGPUBuffer(device,&bi);
    SDL_GPUTransferBufferCreateInfo ui{};ui.usage=SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;ui.size=bytes+sizeof(verts);
    auto* upload=SDL_CreateGPUTransferBuffer(device,&ui);
    ui.usage=SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;ui.size=bytes;
    auto* download=SDL_CreateGPUTransferBuffer(device,&ui);
    auto* vs=SDL_CreateGPUShader(device,&k_FinalaaVertexShaderCreateInfo);
    auto* fs=SDL_CreateGPUShader(device,&k_FinalaaFragmentShaderCreateInfo);
    SDL_GPUColorTargetDescription td{};td.format=ti.format;
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.vertex_shader=vs;pi.fragment_shader=fs;pi.vertex_input_state=k_FinalaaVertexInputStateByVertex;
    pi.primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;pi.rasterizer_state.enable_depth_clip=true;
    pi.multisample_state.sample_count=SDL_GPU_SAMPLECOUNT_1;
    pi.target_info.color_target_descriptions=&td;pi.target_info.num_color_targets=1;
    auto* pipeline=vs&&fs?SDL_CreateGPUGraphicsPipeline(device,&pi):nullptr;
    auto run=[&](float strength,std::array<uint8_t,bytes>& pixels,bool first){
        auto* cmd=SDL_AcquireGPUCommandBuffer(device);if(!cmd)return false;
        if(first){
            auto* data=static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(device,upload,false));
            if(!data){SDL_CancelGPUCommandBuffer(cmd);return false;}
            std::memcpy(data,source.data(),bytes);std::memcpy(data+bytes,verts,sizeof(verts));SDL_UnmapGPUTransferBuffer(device,upload);
            auto* copy=SDL_BeginGPUCopyPass(cmd);if(!copy){SDL_CancelGPUCommandBuffer(cmd);return false;}
            SDL_GPUTextureTransferInfo src{};src.transfer_buffer=upload;
            SDL_GPUTextureRegion region{};region.texture=input;region.w=side;region.h=side;region.d=1;
            SDL_UploadToGPUTexture(copy,&src,&region,false);
            SDL_GPUTransferBufferLocation vsrc{};vsrc.transfer_buffer=upload;vsrc.offset=bytes;
            SDL_GPUBufferRegion dst{};dst.buffer=vb;dst.size=sizeof(verts);
            SDL_UploadToGPUBuffer(copy,&vsrc,&dst,false);SDL_EndGPUCopyPass(copy);
        }
        SDL_GPUColorTargetInfo target{};target.texture=output;target.load_op=SDL_GPU_LOADOP_DONT_CARE;target.store_op=SDL_GPU_STOREOP_STORE;
        auto* pass=SDL_BeginGPURenderPass(cmd,&target,1,nullptr);if(!pass){SDL_CancelGPUCommandBuffer(cmd);return false;}
        SDL_BindGPUGraphicsPipeline(pass,pipeline);
        const SDL_GPUBufferBinding vertex{vb,0};SDL_BindGPUVertexBuffers(pass,0,&vertex,1);
        const SDL_GPUTextureSamplerBinding binding{input,sampler};SDL_BindGPUFragmentSamplers(pass,0,&binding,1);
        const float settings[]={1.0f/side,1.0f/side,strength,0};
        SDL_PushGPUFragmentUniformData(cmd,0,settings,sizeof(settings));SDL_DrawGPUPrimitives(pass,6,1,0,0);
        SDL_EndGPURenderPass(pass);
        auto* copy=SDL_BeginGPUCopyPass(cmd);if(!copy){SDL_CancelGPUCommandBuffer(cmd);return false;}
        SDL_GPUTextureRegion region{};region.texture=output;region.w=side;region.h=side;region.d=1;
        SDL_GPUTextureTransferInfo dst{};dst.transfer_buffer=download;SDL_DownloadFromGPUTexture(copy,&region,&dst);SDL_EndGPUCopyPass(copy);
        auto* fence=SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);if(!fence)return false;
        bool ok=SDL_WaitForGPUFences(device,true,&fence,1);SDL_ReleaseGPUFence(device,fence);
        if(!ok)return false;
        auto* data=SDL_MapGPUTransferBuffer(device,download,false);if(!data)return false;
        std::memcpy(pixels.data(),data,bytes);SDL_UnmapGPUTransferBuffer(device,download);return true;
    };
    std::array<uint8_t,bytes> off{},on{};
    bool ok=input&&output&&sampler&&vb&&upload&&download&&pipeline&&run(0,off,true)&&run(1,on,false);
    unsigned corrected=0,flatErrors=0,intermediate=0;
    if(ok){
        for(unsigned y=0;y<side;++y)for(unsigned x=0;x<side;++x){
            unsigned i=(y*side+x)*4;
            if(off[i]!=source[i])ok=false;
            if(x+4<y||y+4<x){if(on[i]!=off[i])++flatErrors;}
            else {if(std::abs(int(on[i])-int(off[i]))>=3)++corrected;if(on[i]>24&&on[i]<72)++intermediate;}
        }
        ok=ok&&corrected>=16&&intermediate>=16&&flatErrors==0;
    }
    std::printf("Final AA pixel regression: corrected=%u intermediate=%u flatErrors=%u %s\n",corrected,intermediate,flatErrors,ok?"PASS":"FAIL");
    if(pipeline)SDL_ReleaseGPUGraphicsPipeline(device,pipeline);
    if(vs)SDL_ReleaseGPUShader(device,vs);if(fs)SDL_ReleaseGPUShader(device,fs);
    if(upload)SDL_ReleaseGPUTransferBuffer(device,upload);if(download)SDL_ReleaseGPUTransferBuffer(device,download);
    if(vb)SDL_ReleaseGPUBuffer(device,vb);if(sampler)SDL_ReleaseGPUSampler(device,sampler);
    if(input)SDL_ReleaseGPUTexture(device,input);if(output)SDL_ReleaseGPUTexture(device,output);
    return ok;
}

int main()
{
	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		std::fprintf(stderr, "SDL init: %s\n", SDL_GetError());
		return 77;
	}
	auto* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
	if (device == nullptr)
	{
		std::fprintf(stderr, "GPU create: %s\n", SDL_GetError());
		SDL_Quit();
		return 77;
	}
	const bool sky =
	    CheckPipeline(device, "sky", k_SkyVertexShaderCreateInfo, k_SkyFragmentShaderCreateInfo, k_SkyVertexInputStateByVertex);
	const bool sprite = CheckPipeline(device, "sprite", k_SpriteVertexShaderCreateInfo, k_SpriteFragmentShaderCreateInfo,
	                                  k_SpriteVertexInputStateByVertex);
	const bool footprint = CheckPipeline(device, "footprint", k_FootprintVertexShaderCreateInfo,
	                                     k_FootprintFragmentShaderCreateInfo, k_FootprintVertexInputStateByVertex);
	const bool vegetation = CheckPipeline(device, "vegetation", k_VegetationVertexShaderCreateInfo,
	                                      k_VegetationFragmentShaderCreateInfo, k_VegetationVertexInputStateByVertex);
	const bool lines = CheckPipeline(device, "lines", k_LineVertexShaderCreateInfo, k_LineFragmentShaderCreateInfo,
	                                 k_LineVertexInputStateByVertex, SDL_GPU_PRIMITIVETYPE_LINELIST);
	const bool finalAA=CheckPipeline(device,"finalaa",k_FinalaaVertexShaderCreateInfo,k_FinalaaFragmentShaderCreateInfo,k_FinalaaVertexInputStateByVertex);
	const bool post=CheckPipeline(device,"post",k_PostVertexShaderCreateInfo,k_PostFragmentShaderCreateInfo,k_PostVertexInputStateByVertex);
	const bool terrain=CheckPipeline(device,"terrain",k_TerrainVertexShaderCreateInfo,k_TerrainFragmentShaderCreateInfo,k_TerrainVertexInputStateByVertex);
	const bool rain=CheckPipeline(device,"rain",k_RainVertexShaderCreateInfo,k_RainFragmentShaderCreateInfo,k_RainVertexInputStateByVertex);
	const bool finalPixels=finalAA&&CheckFinalAAPixels(device);
	SDL_DestroyGPUDevice(device);
	SDL_Quit();
	return sky && sprite && footprint && vegetation && lines && post && terrain && rain && finalAA && finalPixels ? EXIT_SUCCESS : EXIT_FAILURE;
}

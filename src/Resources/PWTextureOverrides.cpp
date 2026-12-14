// PW Remastered extension for OpenBlack. GPL-3.0-or-later.
#include "PWTextureOverrides.h"
#include "PWMaterialMap.h"
#include "PWMipChain.h"
#include <atomic>
#include <spdlog/spdlog.h>

#include <array>
#include <fstream>
#include <memory>
#include <stdexcept>
#include "Graphics/RendererInterface.h"
#include "Graphics/Texture2d.h"
#include "Locator.h"

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace pw
{
bool ReadPNG(const std::filesystem::path& path, Image& out, std::string& error, unsigned maxSize)
{
    out = {};
    error.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
    {
        if (ec) error = ec.message();
        return false;
    }
    const auto bytes = std::filesystem::file_size(path, ec);
    constexpr std::array<uint8_t, 8> signature {137, 80, 78, 71, 13, 10, 26, 10};
    if (ec || bytes < signature.size() || bytes > 64u * 1024u * 1024u)
    {
        error = "Unreadable, truncated or oversized PNG";
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    std::vector<uint8_t> data(static_cast<size_t>(bytes));
    if (!stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
    {
        error = "PNG read failed";
        return false;
    }
    for (size_t i = 0; i < signature.size(); ++i)
    {
        if (data[i] != signature[i])
        {
            error = "Invalid PNG signature";
            return false;
        }
    }
    int w = 0, h = 0, channels = 0;
    const auto length = static_cast<int>(data.size());
    if (!stbi_info_from_memory(data.data(), length, &w, &h, &channels) ||
        w <= 0 || h <= 0 || static_cast<unsigned>(w) > maxSize || static_cast<unsigned>(h) > maxSize)
    {
        error = "Invalid PNG header or dimensions exceed limit";
        return false;
    }
    const auto expectedW = w, expectedH = h;
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(data.data(), length, &w, &h, &channels, STBI_rgb_alpha), &stbi_image_free);
    if (!pixels || w != expectedW || h != expectedH)
    {
        error = "PNG decode failed";
        return false;
    }
    Image candidate;
    candidate.width = static_cast<unsigned>(w);
    candidate.height = static_cast<unsigned>(h);
    const auto count = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    candidate.rgba.assign(pixels.get(), pixels.get() + count);
    out = std::move(candidate);
    return true;
}

std::filesystem::path PackedPath(uint32_t id)
{
    const auto root = Root();
    return root.empty() ? std::filesystem::path{} : root / "meshes" / (HexId(id) + ".png");
}

std::filesystem::path OverridePath(const openblack::graphics::Texture2d& texture)
{
    if(texture.pwPackId) return PackedPath(*texture.pwPackId);
    const auto root=Root();
    if(root.empty()||texture.pwRawSource.empty()) return {};
    const auto name=std::filesystem::path(texture.name).filename().string();
    if(name.empty()||name=="."||name=="..") return {};
    return root/"raw"/(name+".png");
}

std::filesystem::path MaterialPath(uint32_t id,const char* suffix)
{
    const auto root=Root();
    return root.empty()?std::filesystem::path{}:root/"meshes"/(HexId(id)+"_"+suffix+".png");
}
namespace {
std::atomic_size_t materialBytes{0};
constexpr size_t materialBudget=48u*1024u*1024u;
struct MaterialAllocation {
    openblack::graphics::Texture2dUniquePtr resource;
    size_t bytes;
    MaterialAllocation(openblack::graphics::Texture2dUniquePtr r,size_t b):resource(std::move(r)),bytes(b){}
    ~MaterialAllocation(){materialBytes.fetch_sub(bytes);}
};
}
bool BuildPackedMaterial(openblack::graphics::Texture2d& target,const Image& base,uint32_t id,bool authored)
{
    using namespace openblack;
    using namespace openblack::graphics;
    Image normal,rough,metal;
    std::string error;
    auto read=[&](const char* suffix,Image& image){
        const auto path=MaterialPath(id,suffix);
        if(!authored||path.empty()||!std::filesystem::exists(path)) return false;
        if(ReadPNG(path,image,error)) return true;
        SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW material {} ignored: {}",path.string(),error);
        return false;
    };
    const bool n=read("normal",normal),r=read("roughness",rough),m=read("metallic",metal);
    const auto map=BuildMaterialMap(base,(n||r||m)?512u:128u,n?&normal:nullptr,r?&rough:nullptr,m?&metal:nullptr);
    if(map.rgba.empty()) return false;
    const size_t bytes=map.rgba.size()*2;
    if(materialBytes.fetch_add(bytes)+bytes>materialBudget){materialBytes.fetch_sub(bytes);return false;}
    std::shared_ptr<MaterialAllocation> allocation;
    try {
        auto resource=Locator::rendererInterface::value().CreateTexture2d(
            target.name+" PW material",map.rgba,glm::u16vec2(map.width,map.height),1,TextureFormat::RGBA8,
            Wrapping::Repeat,Filter::LinearDataMipmap);
        if(!resource){materialBytes.fetch_sub(bytes);return false;}
        allocation=std::make_shared<MaterialAllocation>(std::move(resource),bytes);
    } catch(...){materialBytes.fetch_sub(bytes);throw;}
    target.pwMaterial=std::shared_ptr<Texture2d>(allocation,allocation->resource.get());
    target.pwAuthoredMaterialMaps=unsigned(n)+unsigned(r)+unsigned(m);
    return true;
}

bool ApplyTexture(openblack::graphics::Texture2d& original, const std::filesystem::path& source,
                 bool persist, std::string& error)
{
    using namespace openblack;
    using namespace openblack::graphics;
    std::filesystem::path temporary;
    try
    {
        if (!original.pwPackId && original.pwRawSource.empty()) throw std::runtime_error("Texture has no supported source");
        const auto destination = OverridePath(original);
        if (destination.empty()) throw std::runtime_error("Texture override directory is not configured");
        if (source.empty()) throw std::runtime_error("Enter a PNG file path");
        auto input = source;
        if (persist && std::filesystem::absolute(source).lexically_normal() != std::filesystem::absolute(destination).lexically_normal())
        {
            if (!std::filesystem::is_regular_file(source) || std::filesystem::file_size(source) > 64u * 1024u * 1024u)
                throw std::runtime_error("PNG is missing or too large");
            std::filesystem::create_directories(destination.parent_path());
            temporary = destination;
            temporary += ".pw-import.tmp";
            std::filesystem::remove(temporary);
            std::filesystem::copy_file(source, temporary);
            input = temporary;
        }
        Image image;
        if (!ReadPNG(input, image, error))
            throw std::runtime_error(error.empty() ? "PNG file not found" : error);
        // Packed object UVs are normalized; non-square and changed aspect ratios are valid.
        // Preserve the artwork and its original UV mapping, rather than resampling the PNG.
        if (!ValidPackedDimensions(image.width, image.height))
            throw std::runtime_error("PNG must be between 1 and 2048 pixels on each axis");
        if(original.pwPackId)PadTransparentRGB(image.rgba,image.width,image.height);
        const bool singleChannel=!original.pwPackId&&original.format==TextureFormat::R8;
        std::vector<uint8_t> channel;
        if(singleChannel)
        {
            channel.resize(size_t(image.width)*image.height);
            for(size_t i=0;i<channel.size();++i) channel[i]=image.rgba[4*i];
        }
        auto replacement = Locator::rendererInterface::value().CreateTexture2d(
            original.name, singleChannel?channel:image.rgba, glm::u16vec2(image.width, image.height), 1,
            singleChannel?TextureFormat::R8:TextureFormat::RGBA8,
            Wrapping::Repeat, singleChannel?Filter::Linear:Filter::LinearMipmap);
        if (!replacement) throw std::runtime_error("GPU texture upload failed");
        std::shared_ptr<Texture2d> candidate(std::move(replacement));
        try { if(original.pwPackId) BuildPackedMaterial(*candidate,image,*original.pwPackId,true); }
        catch(const std::exception& ex) { SPDLOG_LOGGER_WARN(spdlog::get("game"),"PW material fallback: {}",ex.what()); }
        if (!temporary.empty()) std::filesystem::rename(temporary, destination);
        original.pwReplacement = std::move(candidate);
        error.clear();
        return true;
    }
    catch (const std::exception& ex)
    {
        std::error_code ec;
        if (!temporary.empty()) std::filesystem::remove(temporary, ec);
        error = ex.what();
        return false;
    }
}

bool RestoreTexture(openblack::graphics::Texture2d& original, std::string& error)
{
    try
    {
        const auto path = OverridePath(original);
        if (path.empty()) throw std::runtime_error("Texture override directory is not configured");
        if (std::filesystem::exists(path))
        {
            auto backup = path;
            backup += ".disabled";
            for (unsigned i = 1; std::filesystem::exists(backup); ++i)
                backup = path.string() + ".disabled." + std::to_string(i);
            std::filesystem::rename(path, backup);
        }
        original.pwReplacement.reset();
        error.clear();
        return true;
    }
    catch (const std::exception& ex)
    {
        error = ex.what();
        return false;
    }
}

bool ApplyPacked(openblack::graphics::Texture2d& original,const std::filesystem::path& source,bool persist,std::string& error)
{
    if(!original.pwPackId){error="Not a packed object texture";return false;}
    return ApplyTexture(original,source,persist,error);
}
bool RestorePacked(openblack::graphics::Texture2d& original,std::string& error)
{
    if(!original.pwPackId){error="Not a packed object texture";return false;}
    return RestoreTexture(original,error);
}
}

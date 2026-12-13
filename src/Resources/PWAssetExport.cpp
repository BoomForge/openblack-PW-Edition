// PW Editor local asset export. GPL-3.0-or-later.
#include "PWAssetExport.h"
#include "PWBCDecode.h"
#include "PWTextureOverrides.h"
#include "3D/L3DMesh.h"
#include "Common/Zip.h"
#include "FileSystem/FileSystemInterface.h"
#include "Graphics/Texture2d.h"
#include "Locator.h"

#include <PackFile.h>
#include <SDL3/SDL_misc.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <locale>
#include <stdexcept>
#include <initializer_list>
#include <stb_image_write.h> // implementation already compiled by LandIsland.cpp

namespace pw
{
using namespace openblack;
namespace
{
std::string SafeName(std::string value)
{
    for (auto& c : value)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) c = '_';
    if (value.size() > 100) value.resize(100);
    return value.empty() ? "asset" : value;
}
std::filesystem::path Unique(const std::filesystem::path& directory, const std::string& name, const std::string& ext)
{
    std::filesystem::create_directories(directory);
    auto path = directory / (SafeName(name) + ext);
    for (unsigned i = 1; std::filesystem::exists(path); ++i)
        path = directory / (SafeName(name) + "_" + std::to_string(i) + ext);
    return path;
}
void ReadPack(pack::PackFile& pack)
{
    auto& fs = Locator::filesystem::value();
    auto input = fs.GetData(fs.GetPath<filesystem::Path::Data>() / "AllMeshes.g3d");
    if (!input || pack.ReadFile(*input) != pack::PackResult::Success)
        throw std::runtime_error("Could not read original AllMeshes.g3d");
}
void SavePNG(const std::filesystem::path& path, unsigned w, unsigned h, const std::vector<uint8_t>& rgba)
{
    if (!w || !h || rgba.size() != size_t(w) * h * 4 ||
        !stbi_write_png(path.string().c_str(), static_cast<int>(w), static_cast<int>(h), 4, rgba.data(), static_cast<int>(w * 4)))
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        throw std::runtime_error("Could not write PNG");
    }
}
std::vector<uint8_t> ModelBytes(const graphics::L3DMesh& mesh)
{
    if (const auto index = mesh.GetPWPackIndex())
    {
        pack::PackFile pack;
        ReadPack(pack);
        if (*index >= pack.GetMeshes().size()) throw std::runtime_error("Packed model index no longer valid");
        return pack.GetMeshes()[*index];
    }
    const auto& path = mesh.GetPWSourcePath();
    if (path.empty()) throw std::runtime_error("Original model source is unavailable");
    auto& fs = Locator::filesystem::value();
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    if (ext == ".l3d") return fs.ReadAll(path);
    if (ext == ".zzz")
    {
        auto stream = fs.Open(path, filesystem::Stream::Mode::Read);
        if (!stream || stream->Size() < sizeof(uint32_t)) throw std::runtime_error("Invalid compressed model");
        uint32_t size = 0;
        stream->Read(&size, sizeof(size));
        if (!size || size > 128u * 1024u * 1024u) throw std::runtime_error("Model exceeds export limit");
        std::vector<uint8_t> data(stream->Size() - sizeof(uint32_t));
        stream->Read(data.data(), data.size());
        return zip::Inflate(data, size);
    }
    throw std::runtime_error("Unknown original model format");
}
}
std::filesystem::path ExportRoot()
{
    const auto root = Root();
    if (root.empty()) throw std::runtime_error("Texture override directory is not configured");
    return root.parent_path() / "asset-exports";
}
std::string Category(std::string_view name)
{
    std::string n(name);
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    auto has = [&](std::initializer_list<const char*> terms) {
        return std::any_of(terms.begin(), terms.end(), [&](const char* term){ return n.find(term) != std::string::npos; });
    };
    if (has({"interface","button","cursor","font","icon","symbol","scroll","gui","hud","menu","ui/"})) return "UI";
    if (has({"landscape","terrain","ground","water","ocean","seafoam","sand","bump","sky","cloud","weather"})) return "Landscape";
    if (has({"building","citadel","temple","house","roof","wall","workshop","fence","hut","wonder"})) return "Buildings";
    if (has({"tree","bush","leaf","leaves","plant","rock","stone","grass","flower","forest","palm","woodland"})) return "Nature";
    if (has({"animal","creature","tiger","lion","cow","horse","sheep","wolf","villager","person","human","hand","bird"})) return "Characters & creatures";
    if (has({"spell","miracle","magic","fire","smoke","spark","particle","glow"})) return "Effects";
    return "Unsorted";
}
std::filesystem::path ExportTexture(const openblack::graphics::Texture2d& texture, bool original)
{
    using namespace openblack::graphics;
    const auto id = texture.pwPackId;
    const auto label = id ? HexId(*id) + "_" + texture.name : texture.name;
    const auto destination = Unique(ExportRoot() / "textures" / Category(texture.name), label + (original ? "_original" : "_current"), ".png");
    if (!original && texture.pwReplacement && id)
    {
        std::filesystem::copy_file(PackedPath(*id), destination);
        return destination;
    }
    unsigned w = texture.resolution.x, h = texture.resolution.y;
    std::vector<uint8_t> rgba;
    if (id)
    {
        pack::PackFile pack;
        ReadPack(pack);
        const auto& textures = pack.GetTextures();
        const auto found = std::find_if(textures.begin(), textures.end(), [&](const auto& pair){ return pair.second.header.id == *id; });
        if (found == textures.end()) throw std::runtime_error("Original packed texture not found");
        const auto& source = found->second;
        w = source.ddsHeader.width; h = source.ddsHeader.height;
        const std::string cc(source.ddsHeader.format.fourCC.data(), 4);
        const unsigned kind = cc == "DXT1" ? 1 : cc == "DXT3" ? 2 : cc == "DXT5" ? 3 : 0;
        rgba = DecodeBC(source.ddsData, w, h, kind);
    }
    else if (!texture.pwRawSource.empty())
    {
        const auto bytes = Locator::filesystem::value().ReadAll(texture.pwRawSource);
        const auto count = size_t(w) * h;
        if (!count || (bytes.size() != count && bytes.size() != count * 3)) throw std::runtime_error("Unsupported raw texture layout");
        rgba.resize(count * 4);
        for (size_t i = 0; i < count; ++i)
        {
            for (unsigned c = 0; c < 3; ++c) rgba[i * 4 + c] = bytes.size() == count ? bytes[i] : bytes[i * 3 + c];
            rgba[i * 4 + 3] = 255;
        }
    }
    else throw std::runtime_error("This texture has no supported original source");
    SavePNG(destination, w, h, rgba);
    return destination;
}
std::filesystem::path ExportModel(const openblack::graphics::L3DMesh& mesh, bool obj)
{
    if (obj && mesh.IsBoned()) throw std::runtime_error("Rigged models require a rig-aware exporter; use native L3D for now");
    auto bytes = ModelBytes(mesh);
    if (bytes.empty()) throw std::runtime_error("Empty source model");
    const auto name = (mesh.GetPWPackIndex() ? std::to_string(*mesh.GetPWPackIndex()) + "_" : "") + mesh.GetDebugName();
    const auto destination = Unique(ExportRoot() / "models" / Category(mesh.GetDebugName()), name, obj ? ".obj" : ".l3d");
    if (!obj)
    {
        std::ofstream out(destination, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) throw std::runtime_error("Could not write L3D");
        return destination;
    }
    l3d::L3DFile source;
    if (source.Open(bytes) != l3d::L3DResult::Success) throw std::runtime_error("Could not parse original L3D");
    std::ofstream out(destination);
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << "# OpenBlack PW Editor; original geometry, UVs, normals; texture IDs in material names\n";
    size_t base = 1;
    for (size_t s = 0; s < source.GetSubmeshHeaders().size(); ++s)
    {
        if (source.GetSubmeshHeaders()[s].flags.isPhysics) continue;
        const auto vertices = source.GetVertexSpan(static_cast<uint32_t>(s));
        const auto indices = source.GetIndexSpan(static_cast<uint32_t>(s));
        const auto primitives = source.GetPrimitiveSpan(static_cast<uint32_t>(s));
        out << "o submesh_" << s << '\n';
        for (const auto& v : vertices) out << "v " << v.position.x << ' ' << v.position.y << ' ' << v.position.z << '\n';
        for (const auto& v : vertices) out << "vt " << v.texCoord.x << ' ' << 1.0f - v.texCoord.y << '\n';
        for (const auto& v : vertices) out << "vn " << v.normal.x << ' ' << v.normal.y << ' ' << v.normal.z << '\n';
        size_t vi = 0, ii = 0;
        for (const auto& primitive : primitives)
        {
            out << "usemtl texture_" << HexId(primitive.material.skinID) << '\n';
            const size_t count = size_t(primitive.numTriangles) * 3;
            if (vi + primitive.numVertices > vertices.size() || ii + count > indices.size())
                throw std::runtime_error("Model primitive exceeds source buffers");
            for (size_t j = 0; j < count; j += 3)
            {
                out << "f";
                for (unsigned k = 0; k < 3; ++k)
                {
                    if (indices[ii + j + k] >= primitive.numVertices) throw std::runtime_error("Invalid model index");
                    const auto v = base + vi + indices[ii + j + k];
                    out << ' ' << v << '/' << v << '/' << v;
                }
                out << '\n';
            }
            vi += primitive.numVertices; ii += count;
        }
        base += vertices.size();
    }
    if (!out) throw std::runtime_error("Could not write OBJ");
    return destination;
}
bool OpenLocal(const std::filesystem::path& path)
{
    std::string uri = "file://";
    const char* hex = "0123456789ABCDEF";
    for (unsigned char c : std::filesystem::absolute(path).generic_string())
    {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') uri += static_cast<char>(c);
        else { uri += '%'; uri += hex[c >> 4]; uri += hex[c & 15]; }
    }
    return SDL_OpenURL(uri.c_str());
}
}

// PW Editor local asset export. GPL-3.0-or-later.
#include "PWAssetExport.h"
#include "PWBCDecode.h"
#include "PWTextureOverrides.h"
#include "3D/L3DMesh.h"
#include "3D/LandIslandInterface.h"
#include "3D/L3DSubMesh.h"
#include "Resources/ResourcesInterface.h"
#include "PWObjImport.h"
#include <set>
#include <map>
#include <memory>
#include <spdlog/spdlog.h>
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
std::vector<uint8_t> ModelBytes(const graphics::L3DMesh& mesh, const pack::PackFile* existing = nullptr)
{
    if (const auto index = mesh.GetPWPackIndex())
    {
        pack::PackFile local;
        if (!existing) { ReadPack(local); existing = &local; }
        const auto& pack = *existing;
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
        stream->Read(&size);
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
std::filesystem::path ExportTerrainLayer(unsigned layer,bool original)
{
    auto& island=Locator::terrainSystem::value();
    const auto image=island.PWLayerImage(layer,original);
    const auto destination=Unique(ExportRoot()/"textures"/"Landscape",island.PWLandscapeName()+"_layer_"+HexId(layer)+(original?"_original":"_current"),".png");
    SavePNG(destination,image.width,image.height,image.rgba);
    return destination;
}
std::filesystem::path ExportTexture(const openblack::graphics::Texture2d& texture, bool original)
{
    using namespace openblack::graphics;
    const auto id = texture.pwPackId;
    const auto label = id ? HexId(*id) + "_" + texture.name : texture.name;
    const auto destination = Unique(ExportRoot() / "textures" / Category(texture.name), label + (original ? "_original" : "_current"), ".png");
    if (!original && texture.pwReplacement)
    {
        std::filesystem::copy_file(OverridePath(texture), destination);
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
namespace
{
std::filesystem::path BundleTexture(const l3d::L3DFile& source, const pack::PackFile& archive,
                                    uint32_t id, const std::filesystem::path& dir)
{
    const auto path = dir / ("texture_" + HexId(id) + ".png");
    if (std::filesystem::exists(path)) return path;
    const auto embedded = std::find_if(source.GetSkins().begin(),source.GetSkins().end(),[&](const auto& s){return s.id==id;});
    if (embedded != source.GetSkins().end())
    {
        std::vector<uint8_t> rgba;
        rgba.reserve(embedded->texels.size()*4);
        for (const auto& p:embedded->texels) { rgba.push_back(p.r*17); rgba.push_back(p.g*17); rgba.push_back(p.b*17); rgba.push_back(p.a*17); }
        SavePNG(path,l3d::L3DTexture::k_Width,l3d::L3DTexture::k_Height,rgba);
        return path;
    }
    const auto found=std::find_if(archive.GetTextures().begin(),archive.GetTextures().end(),[&](const auto& p){return p.second.header.id==id;});
    if (found==archive.GetTextures().end()) return {};
    const auto& textures=Locator::resources::value().GetTextures();
    if (textures.Contains(id) && textures.Handle(id)->pwReplacement)
    {
        Image image; std::string error;
        if (!ReadPNG(PackedPath(id),image,error)) throw std::runtime_error("Active replacement unavailable: "+HexId(id));
        SavePNG(path,image.width,image.height,image.rgba);
    }
    else
    {
        const auto& t=found->second;
        const std::string cc(t.ddsHeader.format.fourCC.data(),4);
        const auto kind=cc=="DXT1"?1:cc=="DXT3"?2:cc=="DXT5"?3:0;
        SavePNG(path,t.ddsHeader.width,t.ddsHeader.height,DecodeBC(t.ddsData,t.ddsHeader.width,t.ddsHeader.height,kind));
    }
    for(const char* suffix:{"normal","roughness","metallic"})
    {
        const auto authored=MaterialPath(id,suffix);
        if(!authored.empty()&&std::filesystem::is_regular_file(authored))
            std::filesystem::copy_file(authored,dir/("texture_"+HexId(id)+"_"+suffix+".png"));
    }
    return path;
}
}
std::filesystem::path ExportModel(const graphics::L3DMesh& mesh, bool obj)
{
    if (obj && mesh.IsBoned()) throw std::runtime_error("Rigged models require a rig-aware exporter; use native L3D for now");
    pack::PackFile archive; ReadPack(archive);
    auto bytes=ModelBytes(mesh,&archive);
    if (bytes.empty()) throw std::runtime_error("Empty source model");
    l3d::L3DFile source;
    if (source.Open(bytes)!=l3d::L3DResult::Success) throw std::runtime_error("Could not parse original L3D");
    const auto name=SafeName((mesh.GetPWPackIndex()?std::to_string(*mesh.GetPWPackIndex())+"_":"")+mesh.GetDebugName());
    const auto directory=Unique(ExportRoot()/"models"/Category(mesh.GetDebugName()),name,"");
    std::filesystem::create_directories(directory/"textures");
    try
    {
        const auto destination=directory/(name+(obj?".obj":".l3d"));
        std::map<uint32_t,std::filesystem::path> images;
        for (size_t s=0;s<source.GetSubmeshHeaders().size();++s)
        {
            if (source.GetSubmeshHeaders()[s].flags.isPhysics) continue;
            for(const auto& p:source.GetPrimitiveSpan(static_cast<uint32_t>(s)))
                if(!images.contains(p.material.skinID)) images.emplace(p.material.skinID,BundleTexture(source,archive,p.material.skinID,directory/"textures"));
        }
        std::ofstream notes(directory/"README.txt");
        notes << "Local PW Editor asset bundle. Keep textures/ beside the model. Do not redistribute original game assets.\n"
                 "OBJ: import/export in Blender with Y up, -Z forward (verify unchanged orientation), UVs, normals, triangulated faces and original PW material names. Keep model origin and scale. Import OBJ in PW Editor to replace visual geometry, then Import bundle textures to apply PNGs. Original collision, bones, placement and gameplay metadata are not modified. Embedded textures export but cannot yet be replaced.\n";
        for(const auto& [id,path]:images) if(path.empty()) notes<<"No source texture for ID "<<HexId(id)<<" (untextured or unavailable)\n";
        if(!notes) throw std::runtime_error("Could not write bundle notes");
        if(!obj)
        {
            std::ofstream out(destination,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
            if(!out) throw std::runtime_error("Could not write L3D");
            return destination;
        }
        std::ofstream out(destination), mtl(directory/(name+".mtl"));
        out.imbue(std::locale::classic()); mtl.imbue(std::locale::classic());
        out<<std::setprecision(9)<<"# PW Editor static geometry\nmtllib "<<name<<".mtl\n";
        size_t base=1;
        for(size_t s=0;s<source.GetSubmeshHeaders().size();++s)
        {
            if(source.GetSubmeshHeaders()[s].flags.isPhysics) continue;
            const auto vertices=source.GetVertexSpan(static_cast<uint32_t>(s));
            const auto indices=source.GetIndexSpan(static_cast<uint32_t>(s));
            const auto primitives=source.GetPrimitiveSpan(static_cast<uint32_t>(s));
            out<<"o submesh_"<<s<<'\n';
            for(const auto& v:vertices) out<<"v "<<v.position.x<<' '<<v.position.y<<' '<<v.position.z<<'\n';
            for(const auto& v:vertices) out<<"vt "<<v.texCoord.x<<' '<<1.0f-v.texCoord.y<<'\n';
            for(const auto& v:vertices) out<<"vn "<<v.normal.x<<' '<<v.normal.y<<' '<<v.normal.z<<'\n';
            size_t vi=0,ii=0; unsigned pIndex=0;
            for(const auto& p:primitives)
            {
                const auto material=MaterialName(static_cast<unsigned>(s),pIndex++,p.material.skinID);
                out<<"usemtl "<<material<<'\n';
                mtl<<"newmtl "<<material<<"\nKa 0.2 0.2 0.2\nKd 1 1 1\nKs 0 0 0\nd 1\nillum 1\n";
                const auto& image=images.at(p.material.skinID);
                if(!image.empty()) {
                    mtl<<"map_Kd textures/"<<image.filename().string()<<'\n';
                    const auto type=p.material.type;
                    if(type!=l3d::L3DMaterial::Type::Smooth && type!=l3d::L3DMaterial::Type::Textured)
                        mtl<<"map_d textures/"<<image.filename().string()<<'\n';
                }
                mtl<<'\n';
                const size_t count=size_t(p.numTriangles)*3;
                if(vi+p.numVertices>vertices.size()||ii+count>indices.size()) throw std::runtime_error("Model primitive exceeds source buffers");
                for(size_t j=0;j<count;j+=3)
                {
                    out<<"f";
                    for(unsigned k=0;k<3;++k)
                    {
                        if(indices[ii+j+k]>=p.numVertices) throw std::runtime_error("Invalid model index");
                        const auto v=base+vi+indices[ii+j+k]; out<<' '<<v<<'/'<<v<<'/'<<v;
                    }
                    out<<'\n';
                }
                vi+=p.numVertices; ii+=count;
            }
            base+=vertices.size();
        }
        out.flush(); mtl.flush();
        if(!out||!mtl) throw std::runtime_error("Could not write OBJ/MTL");
        return destination;
    }
    catch(...) { std::error_code ec; std::filesystem::remove_all(directory,ec); throw; }
}
std::filesystem::path ModelOverridePath(const graphics::L3DMesh& mesh)
{
    const auto root=Root();
    if(root.empty()||!mesh.GetPWPackIndex()||mesh.IsBoned()) return {};
    return root/"models"/(std::to_string(*mesh.GetPWPackIndex())+".obj");
}
namespace {
using Visibility = std::map<uint32_t,bool>;
std::filesystem::path VisibilityPath(const graphics::L3DMesh& mesh)
{
    auto path=ModelOverridePath(mesh);
    if(!path.empty()) path += ".visibility";
    return path;
}
Visibility ReadVisibility(const graphics::L3DMesh& mesh)
{
    Visibility result;
    const auto path=VisibilityPath(mesh);
    if(path.empty()||!std::filesystem::exists(path)) return result;
    if(std::filesystem::file_size(path)>8192) throw std::runtime_error("Model visibility file too large");
    std::ifstream in(path);
    uint32_t index; int value;
    while(in>>index>>value)
    {
        if(value!=0&&value!=1) throw std::runtime_error("Invalid model visibility value");
        result[index]=value!=0;
    }
    if(!in.eof()) throw std::runtime_error("Invalid model visibility file");
    return result;
}
void ApplyVisibility(graphics::L3DMesh& mesh,const Visibility& settings)
{
    for(const auto& sub:mesh.GetSubMeshes())
    {
        const auto it=settings.find(sub->SourceIndex());
        sub->SetPWWorldVisibility(sub->HasPWGeometry()&&it!=settings.end()?std::optional<bool>(it->second):std::nullopt);
    }
}
void SaveVisibility(graphics::L3DMesh& mesh,const Visibility& settings)
{
    const auto path=VisibilityPath(mesh);
    if(path.empty()) throw std::runtime_error("No model override path");
    std::filesystem::create_directories(path.parent_path());
    auto tmp=path;tmp+=".tmp";
    try {
        std::ofstream out(tmp);
        for(const auto& [index,value]:settings) out<<index<<' '<<int(value)<<'\n';
        out.close();
        if(!out) throw std::runtime_error("Could not save model visibility");
        std::filesystem::rename(tmp,path);
    } catch(...) {std::error_code ec;std::filesystem::remove(tmp,ec);throw;}
    ApplyVisibility(mesh,settings);
}
}
void SetModelPartVisibility(graphics::L3DMesh& mesh,uint32_t sourceIndex,bool visible)
{
    Visibility settings;
    bool found=false;
    for(const auto& sub:mesh.GetSubMeshes())
    {
        if(!sub->HasPWGeometry()||sub->IsPhysics()) continue;
        if(sub->SourceIndex()==sourceIndex){settings[sourceIndex]=visible;found=true;}
        else if(sub->PWWorldVisibility())settings[sub->SourceIndex()]=*sub->PWWorldVisibility();
    }
    if(!found) throw std::runtime_error("Selected part has no imported geometry");
    SaveVisibility(mesh,settings);
}
void SetCompleteModelVisibility(graphics::L3DMesh& mesh,bool complete)
{
    Visibility settings;
    if(complete) for(const auto& sub:mesh.GetSubMeshes())
        if(sub->HasPWGeometry()&&!sub->IsPhysics()) settings[sub->SourceIndex()]=true;
    SaveVisibility(mesh,settings);
}
std::string ImportModel(graphics::L3DMesh& mesh,const std::filesystem::path& obj,bool persist)
{
    const auto destination=ModelOverridePath(mesh);
    if(destination.empty()) throw std::runtime_error("Only original packed static models support OBJ import");
    if(!std::filesystem::is_regular_file(obj)||std::filesystem::file_size(obj)>64u*1024u*1024u) throw std::runtime_error("OBJ missing or exceeds 64 MiB");
    std::ifstream stream(obj);
    if(!stream) throw std::runtime_error("Could not open OBJ");
    auto groups=ReadOBJ(stream);
    // An OBJ is now the complete visual model; old LOD visibility sidecars are not applied.
    using Sub=graphics::L3DSubMesh;
    Sub* anchor=nullptr;
    std::map<std::string,Sub::Primitive> materials;
    std::set<std::string> expected;
    std::set<uint32_t> textureIds;
    auto equalMaterial=[](const Sub::Primitive& a,const Sub::Primitive& b){
        return a.skinID==b.skinID&&a.depthWrite==b.depthWrite&&a.alphaTest==b.alphaTest&&a.blend==b.blend&&a.modulateAlpha==b.modulateAlpha&&a.thresholdAlpha==b.thresholdAlpha&&a.alphaCutoutThreshold==b.alphaCutoutThreshold;
    };
    for(const auto& sub:mesh.GetSubMeshes())
    {
        if(sub->IsPhysics()||sub->GetFlags().hasBones) continue;
        if(!anchor) anchor=sub.get();
        unsigned p=0;
        for(const auto& primitive:sub->OriginalPrimitives())
        {
            const auto name=MaterialName(sub->SourceIndex(),p++,primitive.skinID);
            materials.emplace(name,primitive);expected.insert(name);textureIds.insert(primitive.skinID);
        }
    }
    if(!anchor||materials.empty()) throw std::runtime_error("No static visual material available");
    NormalizeMaterials(groups,expected);
    std::vector<Sub::PWPart> parts;
    size_t corners=0;
    for(auto& [name,vertices]:groups)
    {
        std::optional<Sub::Primitive> binding;
        if(auto it=materials.find(name);it!=materials.end()) binding=it->second;
        else
        {
            // Allow arbitrary grouping / renamed slots if the original material
            // is uniquely identifiable by its texture ID and rendering settings.
            std::optional<uint32_t> id;
            const auto mark=name.rfind("texture_");
            if(mark!=std::string::npos)
            {
                const auto token=name.substr(mark+8);
                try {size_t used=0;const auto value=std::stoull(token,&used,16);if(used==token.size()&&value<=0xffffffffu)id=static_cast<uint32_t>(value);}catch(const std::exception&){}
            }
            else if(textureIds.size()==1) id=*textureIds.begin();
            if(id) for(const auto& [original,p]:materials)
            {
                if(p.skinID!=*id) continue;
                if(!binding) binding=p;
                else if(!equalMaterial(*binding,p)) throw std::runtime_error("Ambiguous material '"+name+"'; retain one exported PW material name");
            }
        }
        if(!binding) throw std::runtime_error("Unmapped material '"+name+"'; use an exported PW material name or texture ID");
        corners+=vertices.size();
        // Merge compatible materials to reduce draw calls, without changing UVs.
        auto part=std::find_if(parts.begin(),parts.end(),[&](const auto& p){return equalMaterial(p.first,*binding);});
        if(part==parts.end()) parts.emplace_back(*binding,std::move(vertices));
        else part->second.insert(part->second.end(),vertices.begin(),vertices.end());
    }
    auto geometry=anchor->BuildPWComplete(parts);
    if(persist && std::filesystem::absolute(obj).lexically_normal()!=std::filesystem::absolute(destination).lexically_normal())
    {
        std::filesystem::create_directories(destination.parent_path());
        auto tmp=destination; tmp+=".tmp";
        try { std::filesystem::copy_file(obj,tmp,std::filesystem::copy_options::overwrite_existing); std::filesystem::rename(tmp,destination); }
        catch(...) { std::error_code ec; std::filesystem::remove(tmp,ec); throw; }
    }
    for(const auto& sub:mesh.GetSubMeshes()) sub->RestorePWGeometry();
    anchor->SetPWGeometry(std::move(geometry));
    anchor->SetPWWorldVisibility(true);
    mesh.SetPWCompleteModel(true);
    const auto status="Complete OBJ: "+std::to_string(corners/3)+" triangles, "+std::to_string(parts.size())+" material groups; "+(anchor->HasReducedLOD()?"automatic reduced LOD generated":"full detail retained (low-poly / protected geometry)");

    SPDLOG_LOGGER_INFO(spdlog::get("game"), "PW OBJ import {} from {}: {}",mesh.GetDebugName(),obj.string(),status);
    return status;
}
void RestoreModel(graphics::L3DMesh& mesh)
{
    const auto path=ModelOverridePath(mesh);
    if(path.empty()) throw std::runtime_error("No supported model override");
    if(std::filesystem::exists(path))
    {
        auto backup=path; backup+=".disabled";
        for(unsigned i=1;std::filesystem::exists(backup);++i) backup=path.string()+".disabled."+std::to_string(i);
        std::filesystem::rename(path,backup);
    }
    for(const auto& sub:mesh.GetSubMeshes()) sub->RestorePWGeometry();
    mesh.SetPWCompleteModel(false);
    const auto visibilityPath=VisibilityPath(mesh);
    if(std::filesystem::exists(visibilityPath)) {
        auto backup=visibilityPath; backup+=".disabled";
        for(unsigned i=1;std::filesystem::exists(backup);++i) backup=visibilityPath.string()+".disabled."+std::to_string(i);
        std::filesystem::rename(visibilityPath,backup);
    }
}
std::string ImportBundleTextures(const graphics::L3DMesh& mesh,const std::filesystem::path& obj)
{
    const auto folder=obj.parent_path()/"textures";
    if(!std::filesystem::is_directory(folder)) throw std::runtime_error("No textures folder next to selected model");
    auto& textures=Locator::resources::value().GetTextures();
    std::set<uint32_t> ids;
    for(const auto& sub:mesh.GetSubMeshes()) if(!sub->IsPhysics())
        for(const auto& p:sub->OriginalPrimitives()) if(!mesh.GetSkins().contains(p.skinID)&&textures.Contains(p.skinID)) ids.insert(p.skinID);
    unsigned applied=0,skipped=0,failed=0,changedAspect=0; std::string errors;
    pack::PackFile archive; ReadPack(archive);
    for(auto id:ids)
    {
        const auto file=folder/("texture_"+HexId(id)+".png");
        auto texture=textures.Handle(id);
        if(!texture->pwPackId||!std::filesystem::is_regular_file(file)) {++skipped;continue;}
        Image candidate;std::string error;
        if(!ReadPNG(file,candidate,error)) {++failed;errors+=" "+HexId(id)+": "+error;continue;}
        bool same=false;
        if(texture->pwReplacement)
        {
            Image previous;std::string unused;
            if(ReadPNG(PackedPath(id),previous,unused))
                same=candidate.width==previous.width&&candidate.height==previous.height&&candidate.rgba==previous.rgba;
        }
        else
        {
            const auto found=std::find_if(archive.GetTextures().begin(),archive.GetTextures().end(),[&](const auto& p){return p.second.header.id==id;});
            if(found!=archive.GetTextures().end())
            {
                const auto& t=found->second;const std::string cc(t.ddsHeader.format.fourCC.data(),4);
                if(candidate.width==t.ddsHeader.width&&candidate.height==t.ddsHeader.height)
                    same=candidate.rgba==DecodeBC(t.ddsData,candidate.width,candidate.height,cc=="DXT1"?1:cc=="DXT3"?2:cc=="DXT5"?3:0);
            }
        }
        bool materialChanged=false;
        for(const char* suffix:{"normal","roughness","metallic"})
        {
            const auto sidecar=folder/("texture_"+HexId(id)+"_"+suffix+".png");
            if(!std::filesystem::is_regular_file(sidecar)) continue;
            Image data;
            if(!ReadPNG(sidecar,data,error)){++failed;errors+=" "+HexId(id)+" "+suffix+": "+error;continue;}
            const auto destination=MaterialPath(id,suffix);
            if(destination.empty()) continue;
            std::filesystem::create_directories(destination.parent_path());
            if(std::filesystem::absolute(sidecar).lexically_normal()!=std::filesystem::absolute(destination).lexically_normal())
            {
                auto temp=destination;temp+=".tmp";
                std::filesystem::copy_file(sidecar,temp,std::filesystem::copy_options::overwrite_existing);
                std::filesystem::rename(temp,destination);
            }
            materialChanged=true;
        }
        if(same) {
            if(materialChanged){try{ReloadPackedMaterial(*texture);++applied;}catch(const std::exception& e){++failed;errors+=" "+HexId(id)+": "+e.what();}}
            else ++skipped;
            continue;
        }
        if(ApplyPacked(*texture,file,true,error))
        {
            ++applied;
            if (DifferentAspect(candidate.width,candidate.height,texture->resolution.x,texture->resolution.y)) ++changedAspect;
        }
        else {++failed;errors+=" "+HexId(id)+": "+error;}
    }
    return std::to_string(applied)+" applied, "+std::to_string(skipped)+" unchanged/missing, "+std::to_string(failed)+" failed."+errors+
        (changedAspect ? " Note: "+std::to_string(changedAspect)+" replacement(s) have a different aspect ratio; check UV alignment." : "");
}
void ReloadPackedMaterial(graphics::Texture2d& texture)
{
    if(!texture.pwPackId) throw std::runtime_error("Only packed object material overrides are supported");
    Image base;
    if(texture.pwReplacement)
    {
        std::string error;
        if(!ReadPNG(PackedPath(*texture.pwPackId),base,error)) throw std::runtime_error("Could not read active albedo: "+error);
    }
    else
    {
        pack::PackFile archive;ReadPack(archive);
        const auto& textures=archive.GetTextures();
        const auto found=std::find_if(textures.begin(),textures.end(),[&](const auto& p){return p.second.header.id==*texture.pwPackId;});
        if(found==textures.end()) throw std::runtime_error("Original material source not found");
        const auto& t=found->second; const std::string cc(t.ddsHeader.format.fourCC.data(),4);
        base={t.ddsHeader.width,t.ddsHeader.height,DecodeBC(t.ddsData,t.ddsHeader.width,t.ddsHeader.height,cc=="DXT1"?1:cc=="DXT3"?2:cc=="DXT5"?3:0)};
    }
    auto& active=texture.pwReplacement?*texture.pwReplacement:texture;
    if(!BuildPackedMaterial(active,base,*texture.pwPackId,true))
        throw std::runtime_error("Material allocation unavailable; previous map or procedural fallback retained");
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

// PW Editor local asset export. GPL-3.0-or-later.
#pragma once
#include <filesystem>
#include <cstdint>
#include <string>
#include <string_view>
namespace openblack::graphics { struct Texture2d; class L3DMesh; }
namespace pw
{
std::filesystem::path ExportRoot();
std::filesystem::path ExportTexture(const openblack::graphics::Texture2d& texture, bool original);
std::filesystem::path ExportTerrainLayer(unsigned layer,bool original);
std::filesystem::path ExportModel(const openblack::graphics::L3DMesh& mesh, bool obj);
std::string Category(std::string_view name);
std::filesystem::path ModelOverridePath(const openblack::graphics::L3DMesh& mesh);
std::string ImportModel(openblack::graphics::L3DMesh& mesh, const std::filesystem::path& obj, bool persist);
void SetModelPartVisibility(openblack::graphics::L3DMesh& mesh, uint32_t sourceIndex, bool visible);
void SetCompleteModelVisibility(openblack::graphics::L3DMesh& mesh, bool complete);
void RestoreModel(openblack::graphics::L3DMesh& mesh);
std::string ImportBundleTextures(const openblack::graphics::L3DMesh& mesh, const std::filesystem::path& obj);
void ReloadPackedMaterial(openblack::graphics::Texture2d& texture);
bool OpenLocal(const std::filesystem::path& path);
}

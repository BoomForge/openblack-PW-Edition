// PW Editor local asset export. GPL-3.0-or-later.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
namespace openblack::graphics { struct Texture2d; class L3DMesh; }
namespace pw
{
std::filesystem::path ExportRoot();
std::filesystem::path ExportTexture(const openblack::graphics::Texture2d& texture, bool original);
std::filesystem::path ExportModel(const openblack::graphics::L3DMesh& mesh, bool obj);
std::string Category(std::string_view name);
bool OpenLocal(const std::filesystem::path& path);
}

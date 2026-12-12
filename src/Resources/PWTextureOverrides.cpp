// PW Remastered extension for OpenBlack. GPL-3.0-or-later.
#include "PWTextureOverrides.h"

#include <array>
#include <fstream>
#include <memory>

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
}

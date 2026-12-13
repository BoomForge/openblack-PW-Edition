// PW Editor: bounded BC1/2/3 decoding for local PNG export. GPL-3.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>
#include <algorithm>

namespace pw
{
inline std::vector<uint8_t> DecodeBC(std::span<const uint8_t> data, unsigned w, unsigned h, unsigned kind)
{
    if (!w || !h || w > 4096 || h > 4096 || kind < 1 || kind > 3)
        throw std::runtime_error("Unsupported BC texture dimensions or format");
    const unsigned blockBytes = kind == 1 ? 8 : 16;
    const size_t columns = (w + 3) / 4, rows = (h + 3) / 4;
    if (data.size() < columns * rows * blockBytes) throw std::runtime_error("Truncated BC data");
    std::vector<uint8_t> out(size_t(w) * h * 4);
    auto le16 = [](const uint8_t* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); };
    auto rgb = [](unsigned v) {
        return std::array<unsigned, 4>{((v >> 11) & 31) * 255 / 31, ((v >> 5) & 63) * 255 / 63, (v & 31) * 255 / 31, 255};
    };
    for (size_t by = 0; by < rows; ++by)
    for (size_t bx = 0; bx < columns; ++bx)
    {
        const auto* block = data.data() + (by * columns + bx) * blockBytes;
        const auto* color = block + (kind == 1 ? 0 : 8);
        const auto a = le16(color), b = le16(color + 2);
        std::array<std::array<unsigned, 4>, 4> palette{rgb(a), rgb(b), {}, {}};
        for (unsigned c = 0; c < 3; ++c)
        {
            palette[2][c] = (kind == 1 && a <= b) ? (palette[0][c] + palette[1][c]) / 2 : (2 * palette[0][c] + palette[1][c]) / 3;
            palette[3][c] = (kind == 1 && a <= b) ? 0 : (palette[0][c] + 2 * palette[1][c]) / 3;
        }
        palette[2][3] = 255;
        palette[3][3] = (kind == 1 && a <= b) ? 0 : 255;
        std::array<unsigned, 8> alpha{};
        uint64_t alphaBits = 0;
        if (kind == 3)
        {
            alpha[0] = block[0]; alpha[1] = block[1];
            if (alpha[0] > alpha[1])
                for (unsigned i = 1; i <= 6; ++i) alpha[i + 1] = ((7 - i) * alpha[0] + i * alpha[1]) / 7;
            else
            {
                for (unsigned i = 1; i <= 4; ++i) alpha[i + 1] = ((5 - i) * alpha[0] + i * alpha[1]) / 5;
                alpha[6] = 0; alpha[7] = 255;
            }
            for (unsigned i = 0; i < 6; ++i) alphaBits |= uint64_t(block[2 + i]) << (8 * i);
        }
        for (unsigned i = 0; i < 16; ++i)
        {
            const auto x = bx * 4 + i % 4, y = by * 4 + i / 4;
            if (x >= w || y >= h) continue;
            const auto index = (color[4 + i / 4] >> (2 * (i % 4))) & 3;
            auto* dst = out.data() + (y * w + x) * 4;
            for (unsigned c = 0; c < 4; ++c) dst[c] = static_cast<uint8_t>(palette[index][c]);
            if (kind == 2) dst[3] = static_cast<uint8_t>(((block[i / 2] >> (4 * (i % 2))) & 15) * 17);
            if (kind == 3) dst[3] = static_cast<uint8_t>(alpha[(alphaBits >> (3 * i)) & 7]);
        }
    }
    return out;
}
}

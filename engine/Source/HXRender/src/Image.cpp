#include "HXRender/Image.h"

#include "HXCore/FileSystem.h"

#include <cstdint>
#include <cstring>

namespace hx {
namespace {

uint32_t ReadU32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t ReadU16(const unsigned char* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

} // namespace

bool LoadBmpFromMemory(const unsigned char* data, size_t size, TexturePixels& out) {
    out = {};
    if (!data || size < 54 || data[0] != 'B' || data[1] != 'M') return false;

    const uint32_t pixelOffset = ReadU32(data + 10);
    const uint32_t dibSize = ReadU32(data + 14);
    if (dibSize < 40 || size < 14 + dibSize) return false;

    const int32_t width = static_cast<int32_t>(ReadU32(data + 18));
    const int32_t signedHeight = static_cast<int32_t>(ReadU32(data + 22));
    const uint16_t planes = ReadU16(data + 26);
    const uint16_t bitCount = ReadU16(data + 28);
    const uint32_t compression = ReadU32(data + 30);
    if (width <= 0 || signedHeight == 0 || planes != 1) return false;
    if (compression != 0 || (bitCount != 24 && bitCount != 32)) return false;

    const bool topDown = signedHeight < 0;
    const uint32_t height = static_cast<uint32_t>(topDown ? -signedHeight : signedHeight);
    const uint32_t bytesPerPixel = bitCount / 8;
    const uint32_t rowStride = ((static_cast<uint32_t>(width) * bitCount + 31u) / 32u) * 4u;
    if (pixelOffset > size || static_cast<uint64_t>(pixelOffset) + static_cast<uint64_t>(rowStride) * height > size) {
        return false;
    }

    out.Width = static_cast<uint32_t>(width);
    out.Height = height;
    out.RGBA.resize(static_cast<size_t>(width) * height * 4);
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t sourceY = topDown ? y : (height - 1 - y);
        const unsigned char* source = data + pixelOffset + static_cast<size_t>(sourceY) * rowStride;
        uint8_t* destination = out.RGBA.data() + static_cast<size_t>(y) * width * 4;
        for (int32_t x = 0; x < width; ++x) {
            const uint8_t b = source[x * bytesPerPixel + 0];
            const uint8_t g = source[x * bytesPerPixel + 1];
            const uint8_t r = source[x * bytesPerPixel + 2];
            const uint8_t a = bytesPerPixel == 4 ? source[x * bytesPerPixel + 3] : 255;
            destination[x * 4 + 0] = r;
            destination[x * 4 + 1] = g;
            destination[x * 4 + 2] = b;
            destination[x * 4 + 3] = a == 0 ? 255 : a;
        }
    }
    return true;
}

bool LoadBmpFile(const std::string& path, TexturePixels& out) {
    const std::vector<uint8_t> data = FileSystem::ReadBinary(path);
    return LoadBmpFromMemory(data.data(), data.size(), out);
}

} // namespace hx

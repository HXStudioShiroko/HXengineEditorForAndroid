#pragma once

#include "HXRHI/Texture2D.h"

#include <string>

namespace hx {

// BMP decoder used by imported images and video frame sequences. The editor
// converts PNG/JPG/etc. to BMP with ffmpeg so the runtime needs no image codecs.
bool LoadBmpFromMemory(const unsigned char* data, size_t size, TexturePixels& out);
bool LoadBmpFile(const std::string& path, TexturePixels& out);

} // namespace hx

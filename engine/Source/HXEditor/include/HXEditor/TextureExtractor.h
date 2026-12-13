#pragma once

#include <string>

namespace hx {

// Extracts the first diffuse texture from an Assimp scene (embedded GLB/GLTF
// texture or external file) and writes it as a runtime BMP. Returns false when
// the model has no texture; hard conversion errors are reported in error.
bool ExtractAssimpTexture(const std::string& source, const std::string& destinationBmp,
                          const std::string& ffmpeg, std::string& error);

} // namespace hx

#pragma once

#include <string>

namespace hx {

enum class ModelUnit {
    Meter = 0,
    Centimeter = 1,
    Inch = 2,
    Millimeter = 3,
};

struct ModelImportOptions {
    ModelUnit Unit = ModelUnit::Meter;
    bool ApplyScale = true;
    float Scale = 1.0f;
    bool MergeMeshes = true;
};

float ModelUnitScale(ModelUnit unit);

// Converts FBX/glTF/glb/DAE into the runtime .hxskel frame format using the
// bundled Assimp DLL. Animation is baked at import time, so Windows/Android
// runtime playback never needs Assimp or platform codecs.
bool BakeAssimpModel(const std::string& source, const std::string& destination, float fps,
                     const ModelImportOptions& options, std::string& error);

} // namespace hx

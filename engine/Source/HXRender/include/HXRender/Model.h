#pragma once

#include "HXCore/Math.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hx {

struct ModelVertex {
    Vec3 Position;
    Vec3 Normal;
    Vec2 UV;
};

struct ModelData {
    std::vector<ModelVertex> Vertices;
    std::vector<uint32_t> Indices;
    Vec3 Min{0.0f};
    Vec3 Max{0.0f};
    bool HasUV = false;
};

// Minimal Wavefront OBJ loader: v / vt / vn / f, polygons triangulated. Material
// files and textures are intentionally separate assets so the editor can assign
// a texture to a model independently.
bool LoadObj(const std::string& path, ModelData& out, std::string& error);

} // namespace hx

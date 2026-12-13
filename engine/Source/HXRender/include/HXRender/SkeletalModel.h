#pragma once

#include "HXRender/Mesh.h"

#include <string>
#include <vector>

namespace hx {

struct SkeletalSubmesh {
    uint32_t FirstIndex = 0;
    uint32_t IndexCount = 0;
};

struct SkeletalData {
    float Fps = 15.0f;
    std::vector<uint32_t> Indices;
    std::vector<SkeletalSubmesh> Submeshes;
    std::vector<std::vector<Vertex>> Frames;
    bool IsValid() const { return !Indices.empty() && !Frames.empty(); }
};

// Baked skeletal animation: the editor uses Assimp once at import time and
// writes per-frame vertex data. Runtime/Android only needs this file and does
// not depend on Assimp or bone math.
bool LoadSkeletal(const std::string& path, SkeletalData& out);

} // namespace hx

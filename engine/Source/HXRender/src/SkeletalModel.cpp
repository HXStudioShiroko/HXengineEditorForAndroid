#include "HXRender/SkeletalModel.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <cstring>

namespace hx {
namespace {

bool ReadValue(const std::vector<uint8_t>& data, size_t& offset, void* out, size_t size) {
    if (offset + size > data.size()) return false;
    std::memcpy(out, data.data() + offset, size);
    offset += size;
    return true;
}

} // namespace

bool LoadSkeletal(const std::string& path, SkeletalData& out) {
    out = {};
    const std::vector<uint8_t> data = FileSystem::ReadBinary(path);
    if (data.size() < 32) return false;
    size_t offset = 0;
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t frameCount = 0;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    float fps = 15.0f;
    if (!ReadValue(data, offset, &magic, sizeof(magic)) || magic != 0x4858534B) return false;
    if (!ReadValue(data, offset, &version, sizeof(version)) || (version != 1 && version != 2)) return false;
    if (!ReadValue(data, offset, &frameCount, sizeof(frameCount))) return false;
    if (!ReadValue(data, offset, &fps, sizeof(fps))) return false;
    if (!ReadValue(data, offset, &vertexCount, sizeof(vertexCount))) return false;
    if (!ReadValue(data, offset, &indexCount, sizeof(indexCount))) return false;
    uint32_t submeshCount = 0;
    if (version >= 2 && !ReadValue(data, offset, &submeshCount, sizeof(submeshCount))) return false;
    if (frameCount == 0 || vertexCount == 0 || indexCount == 0 || frameCount > 100000) return false;
    if (submeshCount > 65536) return false;

    out.Fps = fps > 0.0f ? fps : 15.0f;
    out.Indices.resize(indexCount);
    if (!ReadValue(data, offset, out.Indices.data(), indexCount * sizeof(uint32_t))) return false;
    if (version >= 2) {
        out.Submeshes.resize(submeshCount);
        if (submeshCount > 0 &&
            !ReadValue(data, offset, out.Submeshes.data(), submeshCount * sizeof(SkeletalSubmesh))) {
            return false;
        }
    }
    if (out.Submeshes.empty()) out.Submeshes.push_back(SkeletalSubmesh{0, indexCount});
    out.Frames.resize(frameCount);
    for (uint32_t frame = 0; frame < frameCount; ++frame) {
        out.Frames[frame].resize(vertexCount);
        if (!ReadValue(data, offset, out.Frames[frame].data(), vertexCount * sizeof(Vertex))) return false;
    }
    HX_LOG_INFO("骨骼动画已加载：%s（%u 帧 @ %.1f FPS，%u 子网格）", path.c_str(), frameCount, out.Fps,
                static_cast<unsigned>(out.Submeshes.size()));
    return true;
}

} // namespace hx

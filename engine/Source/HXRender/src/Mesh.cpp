#include "HXRender/Mesh.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/Log.h"

#include <array>
#include <cstring>
#include <vector>

namespace hx {
namespace {

const Vertex kCubeVertices[24] = {
    // +Z
    {{-1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    {{1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
    {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
    {{-1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    // -Z
    {{1.0f, -1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
    {{-1.0f, -1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
    {{-1.0f, 1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
    {{1.0f, 1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
    // -X
    {{-1.0f, -1.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{-1.0f, -1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{-1.0f, 1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    {{-1.0f, 1.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    // +X
    {{1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{1.0f, -1.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{1.0f, 1.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    {{1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    // +Y
    {{-1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
    {{1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
    {{1.0f, 1.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
    {{-1.0f, 1.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
    // -Y
    {{-1.0f, -1.0f, -1.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
    {{1.0f, -1.0f, -1.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
    {{1.0f, -1.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
    {{-1.0f, -1.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
};

const uint32_t kCubeIndices[36] = {
    0,  1,  2, 2,  3,  0,  4,  5,  6, 6,  7,  4,  8,  9,  10, 10, 11, 8,
    12, 13, 14, 14, 15, 12, 16, 17, 18, 18, 19, 16, 20, 21, 22, 22, 23, 20};

} // namespace

bool Mesh::CreateCube(VulkanContext& context) {
    m_vertexBuffer.Destroy(context);
    m_indexBuffer.Destroy(context);

    if (!m_vertexBuffer.CreateHostVisible(context, kCubeVertices, sizeof(kCubeVertices),
                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        return false;
    }
    if (!m_indexBuffer.CreateHostVisible(context, kCubeIndices, sizeof(kCubeIndices),
                                         VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {
        return false;
    }
    m_vertexCount = 24;
    m_indexCount = 36;
    m_indexed = true;
    return true;
}

bool Mesh::CreateGrid(VulkanContext& context, int halfLines, float spacing) {
    m_vertexBuffer.Destroy(context);
    m_indexBuffer.Destroy(context);

    halfLines = halfLines < 1 ? 1 : halfLines;
    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<size_t>((halfLines * 2 + 1) * 4));
    const float extent = halfLines * spacing;

    for (int i = -halfLines; i <= halfLines; ++i) {
        const float position = i * spacing;
        const float intensity = (i == 0) ? 1.0f : 0.65f;
        vertices.push_back({{position, 0.0f, -extent}, {0.0f, 1.0f, 0.0f}});
        vertices.push_back({{position, 0.0f, extent}, {0.0f, 1.0f, 0.0f}});
        vertices.push_back({{-extent, 0.0f, position}, {0.0f, 1.0f, 0.0f}});
        vertices.push_back({{extent, 0.0f, position}, {0.0f, 1.0f, 0.0f}});
        (void)intensity;
    }

    if (!m_vertexBuffer.CreateHostVisible(context, vertices.data(), vertices.size() * sizeof(Vertex),
                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        return false;
    }
    m_vertexCount = static_cast<uint32_t>(vertices.size());
    m_indexCount = 0;
    m_indexed = false;
    return true;
}

bool Mesh::CreateFromVertices(VulkanContext& context, const std::vector<Vertex>& vertices,
                              const std::vector<uint32_t>& indices) {
    Destroy(context);
    if (vertices.empty() || indices.empty()) return false;
    if (!m_vertexBuffer.CreateHostVisible(context, vertices.data(), vertices.size() * sizeof(Vertex),
                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        return false;
    }
    if (!m_indexBuffer.CreateHostVisible(context, indices.data(), indices.size() * sizeof(uint32_t),
                                         VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {
        return false;
    }
    m_vertexCount = static_cast<uint32_t>(vertices.size());
    m_indexCount = static_cast<uint32_t>(indices.size());
    m_indexed = true;
    return true;
}

bool Mesh::UpdateVertices(VulkanContext& context, const std::vector<Vertex>& vertices) {
    if (!m_vertexBuffer.IsValid() || vertices.size() * sizeof(Vertex) > m_vertexBuffer.Size()) return false;
    void* data = m_vertexBuffer.Map(context);
    if (!data) return false;
    std::memcpy(data, vertices.data(), vertices.size() * sizeof(Vertex));
    m_vertexBuffer.Unmap(context);
    return true;
}

void Mesh::Destroy(VulkanContext& context) {
    m_vertexBuffer.Destroy(context);
    m_indexBuffer.Destroy(context);
    m_vertexCount = 0;
    m_indexCount = 0;
    m_indexed = false;
}

} // namespace hx

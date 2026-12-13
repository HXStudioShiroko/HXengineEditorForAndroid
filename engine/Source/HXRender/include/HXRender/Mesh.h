#pragma once

#include "HXCore/Math.h"
#include "HXRHI/Buffer.h"

#include <cstdint>
#include <vector>

namespace hx {

class VulkanContext;

struct Vertex {
    Vec3 Position;
    Vec3 Normal;
    Vec2 UV;
};

class Mesh {
public:
    Mesh() = default;
    ~Mesh() = default;

    bool CreateCube(VulkanContext& context);
    bool CreateGrid(VulkanContext& context, int halfLines = 10, float spacing = 1.0f);
    bool CreateFromVertices(VulkanContext& context, const std::vector<Vertex>& vertices,
                            const std::vector<uint32_t>& indices);
    bool UpdateVertices(VulkanContext& context, const std::vector<Vertex>& vertices);
    void Destroy(VulkanContext& context);

    VkBuffer VertexBuffer() const { return m_vertexBuffer.Handle(); }
    VkBuffer IndexBuffer() const { return m_indexBuffer.Handle(); }
    uint32_t VertexCount() const { return m_vertexCount; }
    uint32_t IndexCount() const { return m_indexCount; }
    bool IsIndexed() const { return m_indexed; }

private:
    Buffer m_vertexBuffer;
    Buffer m_indexBuffer;
    uint32_t m_vertexCount = 0;
    uint32_t m_indexCount = 0;
    bool m_indexed = false;
};

} // namespace hx

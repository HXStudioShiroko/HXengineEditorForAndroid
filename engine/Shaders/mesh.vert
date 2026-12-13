#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;

layout(push_constant) uniform PushConstants {
    mat4 model;
    vec4 color;
} push;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vWorldPosition;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec2 vUV;

void main() {
    vec4 world = push.model * vec4(inPosition, 1.0);
    gl_Position = frame.viewProjection * world;
    vNormal = mat3(push.model) * inNormal;
    vWorldPosition = world.xyz;
    vColor = push.color;
    vUV = inUV;
}

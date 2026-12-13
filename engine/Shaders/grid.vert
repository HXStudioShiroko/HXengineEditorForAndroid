#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;

layout(push_constant) uniform PushConstants {
    mat4 model;
    vec4 color;
} push;

layout(location = 0) in vec3 inPosition;

layout(location = 0) out vec3 vWorldPosition;
layout(location = 1) out vec4 vColor;

void main() {
    vec4 world = push.model * vec4(inPosition, 1.0);
    gl_Position = frame.viewProjection * world;
    vWorldPosition = world.xyz;
    vColor = push.color;
}

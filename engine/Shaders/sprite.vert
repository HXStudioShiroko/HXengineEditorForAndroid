#version 450

layout(push_constant) uniform PushConstants {
    mat4 projection;
    vec4 rect;
    vec4 color;
} push;

layout(location = 0) in vec2 inPosition;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

void main() {
    vec2 pixel = push.rect.xy + (inPosition + 0.5) * push.rect.zw;
    gl_Position = push.projection * vec4(pixel, 0.0, 1.0);
    vColor = push.color;
    vUV = vec2(inPosition.x + 0.5, 1.0 - (inPosition.y + 0.5));
}

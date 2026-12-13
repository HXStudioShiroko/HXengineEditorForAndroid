#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;

layout(location = 0) in vec3 vWorldPosition;
layout(location = 1) in vec4 vColor;

layout(location = 0) out vec4 outColor;

void main() {
    float distanceToCamera = length(frame.cameraPosition.xyz - vWorldPosition);
    float fade = clamp((42.0 - distanceToCamera) / 30.0, 0.0, 1.0);
    outColor = vec4(vColor.rgb, vColor.a * fade);
}

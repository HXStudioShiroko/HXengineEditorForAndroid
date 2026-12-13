#version 450

layout(set = 0, binding = 0) uniform sampler2D atlasPage;

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(location = 0) out vec4 outColor;

void main() {
    vec4 texel = texture(atlasPage, vUV);
    vec4 color = texel * vColor;
    // The atlas pages are premultiplied on upload (or already PMA); keep the
    // vertex tint premultiplied so linear filtering does not produce dark edges.
    color.rgb *= color.a;
    outColor = color;
}

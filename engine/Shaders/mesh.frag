#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 normal = normalize(vNormal);
    vec3 light = normalize(-frame.lightDirection.xyz);
    float direct = max(dot(normal, light), 0.0);

    float ambient = 0.22 + 0.16 * max(normal.y, 0.0);
    vec4 texel = texture(albedo, vUV);
    vec3 base = vColor.rgb * texel.rgb;
    vec3 color = base * (ambient + 0.78 * direct);

    vec3 viewDirection = normalize(frame.cameraPosition.xyz - vWorldPosition);
    float rim = pow(1.0 - max(dot(normal, viewDirection), 0.0), 3.0) * 0.12;
    color += rim * base;

    outColor = vec4(color, vColor.a * texel.a);
}

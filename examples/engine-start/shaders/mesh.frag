#version 460
#extension GL_GOOGLE_include_directive : require
#include "camera.glsl"

layout(set = 0, binding = 0) uniform sampler2D base_color;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main() { color = texture(base_color, uv) * draw.tint; }

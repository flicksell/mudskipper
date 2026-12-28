#version 460
#extension GL_GOOGLE_include_directive : require
#include "camera.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec2 out_uv;

void main() {
  out_uv = uv;
  gl_Position = draw.view_projection * vec4(position, 1.0);
}

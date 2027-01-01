#version 450
#extension GL_GOOGLE_include_directive : require
#include "camera.glsl"

layout(location = 0) in vec3 position;

void main() { gl_Position = camera.view * vec4(position, 1.0); }

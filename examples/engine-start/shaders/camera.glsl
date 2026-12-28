// What the shaders share with DrawConstants in src/gpu.hpp.
layout(push_constant) uniform Draw {
  mat4 view_projection;
  vec4 tint;
} draw;

#include "render/shaders.hpp"

#include <cstdint>

#include "shaders/ball.vert.h"  // written by the shader compiler during the build

std::size_t render::words_of_ball() { return ball_vert[0] == 0x07230203u ? sizeof ball_vert / sizeof *ball_vert : 0; }

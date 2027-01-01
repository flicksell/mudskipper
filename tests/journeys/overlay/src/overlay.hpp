#pragma once

#include <rocks/world.hpp>

namespace rocks {

/// Draws what the developers want to see over the game. 0 when the game has no overlay.
int draw_overlay(const World& world);

}  // namespace rocks

// Nothing refers to this file by name. It registers itself at start-up, so it only
// takes effect if the library is linked whole.
#include "game/world.hpp"

namespace {
struct Registrar {
  Registrar() { game::register_system("physics"); }
} registrar;
} // namespace

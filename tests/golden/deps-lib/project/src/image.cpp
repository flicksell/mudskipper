#include "viewer/image.hpp"

#include "standin_ZLIB__ZLIB.h"

namespace viewer {

int decoders() { return standin_PNG__PNG() + standin_ZLIB__ZLIB(); }

} // namespace viewer

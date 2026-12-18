#include "geo/geo.hpp"

#include "standin_absl__base.h"
#include "standin_absl__strings.h"

namespace geo {

int layers() { return standin_absl__strings() + standin_absl__base(); }

} // namespace geo

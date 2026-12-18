#pragma once
#include "standin_fmt__fmt.h"

namespace grid {

inline int cells(int w, int h) { return w * h * standin_fmt__fmt(); }

} // namespace grid

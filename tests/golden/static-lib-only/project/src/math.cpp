#include "mathlib/math.hpp"

#include "detail/helpers.hpp"

namespace mathlib {
int square(int x) { return detail::times(x, x); }
int cube(int x) { return detail::times(square(x), x); }
} // namespace mathlib

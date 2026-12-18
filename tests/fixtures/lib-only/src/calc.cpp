#include "calc/calc.hpp"
#include "internal.hpp"

namespace calc {

int multiply(int a, int b) { return a * b * detail::scale(); }

} // namespace calc

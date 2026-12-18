#include "calc/calc.hpp"
#include "internal.hpp"

int main() {
  if (calc::multiply(6, 7) != 42) return 1;
  if (calc::detail::scale() != 1) return 2;
  return 0;
}

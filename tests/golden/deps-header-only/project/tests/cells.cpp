#include "grid/grid.hpp"
#include "standin_doctest__doctest.h"

int main() {
  if (grid::cells(2, 3) != 6) return 1;
  if (standin_doctest__doctest() != 1) return 2;
  return 0;
}

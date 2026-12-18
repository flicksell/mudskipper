#include "standin_Catch2__Catch2.h"
#include "units/units.hpp"

int main() {
  if (units::km_to_m(2.0) != 2000.0) return 1;
  if (standin_Catch2__Catch2() != 1) return 2;
  return 0;
}

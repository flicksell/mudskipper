#include "vec/vec.hpp"

int main() {
  vec::Vec a{{1, 2, 3}};
  vec::Vec b{{4, 5, 6}};
  return vec::dot(a, b) == 32 ? 0 : 1;
}

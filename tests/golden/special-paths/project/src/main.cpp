#include <cstdio>

#include "odd/odd.hpp"

int main() {
  std::printf("%s / %d\n", ODD_TEXT, odd::one() + odd::two() + odd::three() + odd::four());
  return 0;
}

#include <cstring>

#include "odd/odd.hpp"

int main() {
  if (std::strcmp(ODD_TEXT, "say \"hi\"; pay $5 (or so) \\ done ${HOME}") != 0) return 1;
  if (odd::one() + odd::two() + odd::three() + odd::four() != 10) return 2;
  if (ODD_SCRIPT_RAN != 1) return 3;
  return 0;
}

#include <cstdio>

int main() {
  std::fprintf(stderr, "EXPECTED_TEST_FAILURE_MARKER\n");
  return 1;
}

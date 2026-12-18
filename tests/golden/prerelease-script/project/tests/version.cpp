#include <cstring>

int main() {
  if (std::strcmp(BETA_FULL_VERSION, "2.0.0-rc.1") != 0) return 1;
  if (std::strcmp(BETA_PROJECT_VERSION, "2.0.0") != 0) return 2;
  if (std::strcmp(BETA_LIB, "") != 0) return 3;
  if (BETA_TARGET_COUNT != 2) return 4;
  return 0;
}

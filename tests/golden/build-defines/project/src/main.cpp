#include <cstdio>

#ifndef APP_FLAG
#error "APP_FLAG comes from [build] defines"
#endif

int main() {
  std::printf("%s in mode %d\n", APP_NAME, APP_MODE);
  return 0;
}

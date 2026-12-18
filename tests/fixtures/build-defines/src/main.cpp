#include <cstdio>

#ifndef MUD_ANSWER
#define MUD_ANSWER 0
#endif

int main() {
#ifdef MUD_FEATURE_ON
  const int feature = 1;
#else
  const int feature = 0;
#endif
  std::printf("feature=%d answer=%d\n", feature, MUD_ANSWER);
  return 0;
}

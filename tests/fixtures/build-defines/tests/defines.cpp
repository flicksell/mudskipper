#ifndef MUD_ANSWER
#define MUD_ANSWER 0
#endif

int main() {
#ifndef MUD_FEATURE_ON
  return 1;
#else
  if (MUD_ANSWER != 42) return 2;
  return 0;
#endif
}

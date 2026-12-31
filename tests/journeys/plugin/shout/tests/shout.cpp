#include <cassert>
#include <cstring>

#include <effect/effect.h>

int main() {
  char out[8];
  effect_apply("quietly", out, 7);
  assert(std::strcmp(out, "QUIETLY") == 0);
  assert(std::strcmp(effect_name(), "shout") == 0);
}

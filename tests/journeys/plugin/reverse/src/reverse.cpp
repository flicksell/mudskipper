#include <effect/effect.h>

#include <cstring>

const char* effect_name(void) { return "reverse"; }

void effect_apply(const char* text, char* out, size_t size) {
  const size_t length = std::strlen(text) < size ? std::strlen(text) : size;
  for (size_t i = 0; i < length; ++i) out[i] = text[length - 1 - i];
  out[length] = '\0';
}

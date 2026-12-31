#include <effect/effect.h>

#include <cctype>

const char* effect_name(void) { return "shout"; }

void effect_apply(const char* text, char* out, size_t size) {
  size_t i = 0;
  for (; text[i] != '\0' && i < size; ++i) out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
  out[i] = '\0';
}

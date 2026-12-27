#include "tc_flavour.hpp"
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int tc_flavour() { return TC_FLAVOUR; }
const char* tc_processor() {
#if defined(__EMSCRIPTEN__)
  return "wasm32";
#elif defined(__aarch64__) || defined(_M_ARM64)
  return "arm64";
#else
  return "x86_64";
#endif
}

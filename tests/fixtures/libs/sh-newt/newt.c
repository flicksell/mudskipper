#include "newt.h"
#ifndef NEWT_FLAVOUR
#define NEWT_FLAVOUR 0
#endif
#ifdef NEWT_OTTER
#include <otter.h>
int newt_answer(void) { return otter_answer() + 200; }
#else
int newt_answer(void) { return 200; }
#endif
int newt_flavour(void) { return NEWT_FLAVOUR; }
int newt_measured(void) { return NEWT_MEASURED; }
const char* newt_processor(void) {
#if defined(__aarch64__)
  return "arm64";
#elif defined(__x86_64__)
  return "x86_64";
#else
  return "other";
#endif
}

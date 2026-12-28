#include "eel.h"
#ifndef EEL_FLAVOUR
#define EEL_FLAVOUR 0
#endif
#ifdef EEL_OTTER
#include <otter.h>
int eel_answer(void) { return otter_answer() + 300; }
#else
int eel_answer(void) { return 300; }
#endif
int eel_flavour(void) { return EEL_FLAVOUR; }

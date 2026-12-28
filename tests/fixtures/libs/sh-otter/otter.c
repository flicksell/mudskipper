#include "otter.h"
int otter_calls = 0;
int otter_answer(void) {
  ++otter_calls;
  return 42;
}

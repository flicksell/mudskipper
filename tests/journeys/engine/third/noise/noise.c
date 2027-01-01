#include "noise.h"

int noise(int seed) { return (int)((unsigned)seed * 1103515245u + 12345u) & 255; }

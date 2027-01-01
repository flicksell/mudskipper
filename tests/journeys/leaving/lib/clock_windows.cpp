#include <windows.h>

#include <almanac/sky.hpp>

bool sky::clock_runs() { return timeGetTime() != 0; }

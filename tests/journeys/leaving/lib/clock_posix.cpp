#include <almanac/sky.hpp>

#include <ctime>

bool sky::clock_runs() {
  timespec now{};
  return clock_gettime(CLOCK_MONOTONIC, &now) == 0;
}

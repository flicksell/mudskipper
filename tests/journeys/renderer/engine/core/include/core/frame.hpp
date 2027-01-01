#pragma once

#include <string>

namespace core {

// A frame of work, seen by the profiler where there is one.
void frame(int number);

// What watches: "the profiler" or "nobody".
std::string watched_by();

}  // namespace core

#include "core/frame.hpp"

#if __has_include(<tracy/Tracy.hpp>)
#include <tracy/Tracy.hpp>
#else
#define ZoneScoped
#define FrameMark
#endif

namespace core {

void frame(int number) {
  ZoneScoped;
  volatile int work = number;
  (void)work;
  FrameMark;
}

std::string watched_by() {
#ifdef TRACY_ENABLE
  return "the profiler";
#else
  return "nobody";
#endif
}

}  // namespace core

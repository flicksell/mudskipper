#include <rocks/world.hpp>

#include <cstdio>

#include "overlay.hpp"
#include "profiling.hpp"

int main() {
  rocks::World world(5);
  int drawn = 0;
  for (int frame = 0; frame < 60; ++frame) {
    world.step(1.0F / 60);
    drawn = rocks::draw_overlay(world);
    FrameMark;
  }
  std::printf("60 frames, %zu rocks, the first at %.1f\n", world.rocks().size(), world.rocks()[0].x);
  std::puts(drawn > 0 ? "with the overlay" : "without an overlay");
#ifdef TRACY_ENABLE
  std::puts("with the profiler");
#else
  std::puts("without a profiler");
#endif
#ifdef ROCKS_WORKSHOP
  std::puts("the workshop edition");
#endif
}

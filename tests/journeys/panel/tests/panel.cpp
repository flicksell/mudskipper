#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <mixer/panel.hpp>

TEST_CASE("the panel draws something") {
  mixer::Offscreen screen;
  mixer::State state;
  screen.frame(state);
  CHECK(screen.frame(state) > 200);
}

TEST_CASE("a click on Reset resets") {
  mixer::Offscreen screen;
  mixer::State state;
  screen.frame(state);
  // The button is below the title bar, at the window's padding.
  for (const bool down : {false, true, false}) {
    screen.mouse(40, 36, down);
    screen.frame(state);
    screen.frame(state);
  }
  CHECK(state.resets == 1);
  CHECK(state.volume[3] == doctest::Approx(0.5F));
}

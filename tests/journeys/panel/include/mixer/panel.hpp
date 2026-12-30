#pragma once

#include <array>

#include <imgui.h>

namespace mixer {

struct State {
  std::array<float, 4> volume{0.8F, 0.6F, 0.4F, 0.2F};
  bool muted = false;
  int resets = 0;
};

// Lays the panel out in the current frame.
void panel(State& state);

// A frame of the panel with nothing shown: no window and no graphics card.
class Offscreen {
 public:
  Offscreen();
  ~Offscreen();
  Offscreen(const Offscreen&) = delete;
  Offscreen& operator=(const Offscreen&) = delete;

  void mouse(float x, float y, bool down);
  int frame(State& state);  // how many vertices it has
};

}  // namespace mixer

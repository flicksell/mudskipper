#pragma once

#include "gpu.hpp"
#include "window.hpp"

// The tools drawn over the game with Dear ImGui.
class Overlay {
 public:
  // Without a `gpu` the overlay is laid out but cannot be drawn.
  Overlay(Window& window, const Gpu* gpu);
  ~Overlay();
  Overlay(const Overlay&) = delete;
  Overlay& operator=(const Overlay&) = delete;

  // Lays out one frame and gives the number of vertices to draw.
  int frame(int entities);

 private:
  bool on_gpu_ = false;
};

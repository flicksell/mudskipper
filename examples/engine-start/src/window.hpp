#pragma once

#include <bitset>

#include <SDL3/SDL.h>

// The window and what is pressed in it.
class Window {
 public:
  // `headless` uses SDL's `dummy` driver: a window in memory, on a machine without a screen.
  Window(const char* title, int width, int height, bool headless);
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  // Handles what happened since the last call. False once the window should close.
  bool poll();
  bool pressed(SDL_Scancode key) const { return keys_[key]; }
  SDL_Window* handle() const { return window_; }

 private:
  SDL_Window* window_ = nullptr;
  std::bitset<SDL_SCANCODE_COUNT> keys_;
};

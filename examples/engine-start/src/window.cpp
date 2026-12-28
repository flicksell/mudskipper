#include "window.hpp"

#include <stdexcept>
#include <string>

Window::Window(const char* title, int width, int height, bool headless) {
  if (headless) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
  window_ = SDL_CreateWindow(title, width, height, headless ? 0 : SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
  if (window_ == nullptr) {
    const std::string why = SDL_GetError();
    SDL_Quit();
    throw std::runtime_error("SDL_CreateWindow: " + why);
  }
}

Window::~Window() {
  SDL_DestroyWindow(window_);
  SDL_Quit();
}

bool Window::poll() {
  bool open = true;
  for (SDL_Event event; SDL_PollEvent(&event);) {
    if (event.type == SDL_EVENT_QUIT) open = false;
    if (event.type == SDL_EVENT_KEY_DOWN) keys_.set(event.key.scancode);
    if (event.type == SDL_EVENT_KEY_UP) keys_.reset(event.key.scancode);
  }
  return open;
}

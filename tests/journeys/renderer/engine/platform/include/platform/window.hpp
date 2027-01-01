#pragma once

struct GLFWwindow;

namespace platform {

// A window for Vulkan to draw into; `hidden` needs no screen.
class Window {
 public:
  Window(int width, int height, const char* title, bool hidden);
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;
  int width() const;

 private:
  GLFWwindow* window_ = nullptr;
};

}  // namespace platform

#include "platform/window.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <stdexcept>

namespace platform {

Window::Window(int width, int height, const char* title, bool hidden) {
  if (hidden) glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
  if (glfwInit() != GLFW_TRUE) throw std::runtime_error("GLFW does not start");
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
  if (window_ == nullptr) throw std::runtime_error("no window");
}

Window::~Window() {
  if (window_ != nullptr) glfwDestroyWindow(window_);
  glfwTerminate();
}

int Window::width() const {
  int width = 0;
  glfwGetWindowSize(window_, &width, nullptr);
  return width;
}

}  // namespace platform

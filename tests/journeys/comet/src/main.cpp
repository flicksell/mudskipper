#include <GLFW/glfw3.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#if __has_include(<spdlog/spdlog.h>)
#include <spdlog/spdlog.h>
#define NOTE(text) spdlog::info(text)
#else
#define NOTE(text) (void)0
#endif

#include "level.hpp"

// A window of the system's, or none where there is no screen.
static bool window_opens() {
  if (std::getenv("COMET_BLIND") || !glfwInit()) return false;
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  GLFWwindow* window = glfwCreateWindow(320, 200, "Comet", nullptr, nullptr);
  if (window) glfwDestroyWindow(window);
  glfwTerminate();
  return window != nullptr;
}

int main(int, char** argv) {
  const auto folder = std::filesystem::path(argv[0]).parent_path();
  const Level level = read_level(folder / "assets" / "level1.txt");
  NOTE("the level is read");
  // Opened first: on a Mac GLFW goes to the folder of the application's resources.
  std::ofstream score("score.txt");
  const bool window = window_opens();
#if __has_include(<spdlog/spdlog.h>)
  const char* build = "with a log";
#else
  const char* build = "without a log";
#endif
  // With windows, a program has no terminal on Windows: what it did is in a file.
  for (std::ostream* out : {static_cast<std::ostream*>(&score), &std::cout}) {
    *out << level.name << ": " << level.comets << " comets, " << build << '\n'
         << (window ? "a window" : "no screen") << '\n';
  }
  return level.name.empty() ? 4 : 0;
}

// A program with windows shows nothing in a terminal on Windows, so what it has to say goes into a file.
#include <core/frame.hpp>
#include <platform/window.hpp>
#include <render/gpu.hpp>
#include <render/shaders.hpp>

#include <filesystem>
#include <fstream>
#include <string>

int main(int count, char** arguments) {
  const auto folder = std::filesystem::path(arguments[0]).parent_path();
  std::ifstream in(folder / "assets" / "scene.txt");
  std::string scene = "nothing";
  std::getline(in, scene);
  const platform::Window window(640, 480, "Forge", true);
  const render::Gpu gpu("forge");
  for (int number = 0; number < 10; ++number) core::frame(number);
  std::ofstream out(count > 1 ? arguments[1] : "report.txt");
  out << "window: " << window.width() << " wide\n"
      << "Vulkan: " << gpu.describe() << "\n"
      << "memory: " << (render::place(100) >= 100 ? "placed" : "lost") << "\n"
      << "shader: " << (render::words_of_ball() > 20 ? "compiled" : "empty") << "\n"
      << "scene: " << scene << "\n"
      << "watched by " << core::watched_by() << "\n";
  return out ? 0 : 1;
}

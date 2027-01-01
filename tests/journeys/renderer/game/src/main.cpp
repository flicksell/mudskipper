#include <core/frame.hpp>
#include <render/gpu.hpp>

#include <iostream>

int main() {
  const render::Gpu gpu("game");
  core::frame(0);
  std::cout << "Vulkan: " << gpu.describe() << ", watched by " << core::watched_by() << "\n";
}

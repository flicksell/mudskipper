#include <core/log.hpp>
#include <render/image.hpp>

#include <iostream>

int main() {
  core::log("starts");
  std::cout << render::describe(render::draw(16, 16, {0, 1, 0})) << "\n";
}

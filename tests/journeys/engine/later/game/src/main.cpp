#include <core/log.hpp>
#include <render/image.hpp>

#include <iostream>

extern const char* const level;  // written by packer during the build

int main() {
  core::log("starts");
  std::cout << "in " << level << "\n" << render::describe(render::draw(16, 16, {0, 1, 0})) << "\n";
}

#pragma once

#include <core/vec.hpp>

#include <string>
#include <vector>

namespace render {

struct Image {
  int width = 0;
  int height = 0;
  std::vector<core::Vec3> pixels;
};

// A ball, lit from where `light` points to.
Image draw(int width, int height, const core::Vec3& light);

std::string describe(const Image& image);

}  // namespace render

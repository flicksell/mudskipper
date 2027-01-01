#include "render/image.hpp"

#include <core/log.hpp>

#include <algorithm>
#include <cmath>

#include "names.h"

namespace render {

Image draw(int width, int height, const core::Vec3& light) {
  Image image{width, height, std::vector<core::Vec3>(static_cast<std::size_t>(width) * height)};
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const float u = 2.0f * (x + 0.5f) / width - 1, v = 2.0f * (y + 0.5f) / height - 1;
      const float rest = 1 - u * u - v * v;
      if (rest < 0) continue;
      const float shade = std::max(0.0f, core::dot({u, v, std::sqrt(rest)}, light));
      image.pixels[static_cast<std::size_t>(y) * width + x] = {shade, shade, shade};
    }
  }
  return image;
}

std::string describe(const Image& image) {
  const auto lit = std::count_if(image.pixels.begin(), image.pixels.end(), [](const core::Vec3& p) { return p.x > 0; });
  std::string text = std::string(OWN_NAME) + " drew " + std::to_string(image.width) + "x" +
                     std::to_string(image.height) + ", " + std::to_string(lit) + " lit";
#ifdef RENDER_SHADOWS
  text += ", with shadows";
#endif
  return text;
}

}  // namespace render

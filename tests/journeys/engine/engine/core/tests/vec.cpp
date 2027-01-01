#include <core/vec.hpp>

int main() {
  const core::Vec3 sum = core::Vec3{1, 2, 3} + core::Vec3{1, 1, 1};
  return core::dot(sum, {1, 1, 1}) == 9.0f ? 0 : 1;
}

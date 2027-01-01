#pragma once

#include <core/vec.hpp>

#include <cmath>

// What the tests of several members share.
inline bool near(const core::Vec3& a, const core::Vec3& b) {
  return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z) < 0.001f;
}

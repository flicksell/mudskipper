#include "core/vec.hpp"

namespace {
int count = 0;  // as in log.cpp: the two cannot be compiled as one file
}

namespace core {

Vec3 operator+(const Vec3& a, const Vec3& b) {
  ++count;
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}

float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}  // namespace core

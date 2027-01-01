#pragma once

namespace core {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

Vec3 operator+(const Vec3& a, const Vec3& b);
float dot(const Vec3& a, const Vec3& b);

}  // namespace core

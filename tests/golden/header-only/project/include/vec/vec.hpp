#pragma once

#ifndef VEC_CHECKED
#error "VEC_CHECKED comes from [build] defines"
#endif

namespace vec {

inline constexpr int dim = VEC_DIM;

struct Vec {
  int v[dim];
};

inline int dot(const Vec& a, const Vec& b) {
  int sum = 0;
  for (int i = 0; i < dim; ++i) {
    sum += a.v[i] * b.v[i];
  }
  return sum;
}

} // namespace vec

#pragma once

#include <vector>

namespace geometry {

struct Point {
  double x = 0;
  double y = 0;
};

// The area inside a line that goes round and ends where it began.
double area(const std::vector<Point>& outline);
double around(const std::vector<Point>& outline);

}  // namespace geometry

#pragma once

#include <string>

namespace shapes {

struct Circle {
  double radius;
};

struct Rectangle {
  double width;
  double height;
};

double area(const Circle& circle);
double area(const Rectangle& rectangle);

std::string describe(const Circle& circle);
std::string describe(const Rectangle& rectangle);

}  // namespace shapes

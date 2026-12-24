#include "shapes/shapes.hpp"

#include <numbers>

#include <fmt/format.h>

namespace shapes {

double area(const Circle& circle) { return std::numbers::pi * circle.radius * circle.radius; }
double area(const Rectangle& rectangle) { return rectangle.width * rectangle.height; }

std::string describe(const Circle& circle) {
  return fmt::format("circle of radius {}: area {:.2f}", circle.radius, area(circle));
}

std::string describe(const Rectangle& rectangle) {
  return fmt::format("rectangle {} x {}: area {:.2f}", rectangle.width, rectangle.height, area(rectangle));
}

}  // namespace shapes

#include <iostream>

#include <shapes/shapes.hpp>

int main() {
  std::cout << shapes::describe(shapes::Circle{1.5}) << '\n';
  std::cout << shapes::describe(shapes::Rectangle{3, 4.5}) << '\n';
}

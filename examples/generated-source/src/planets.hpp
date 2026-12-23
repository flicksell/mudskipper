#pragma once

#include <span>
#include <string_view>

struct Planet {
  std::string_view name;
  int radius_km;
  int moons;
};

// Defined in planets.cpp, which the build writes from data/planets.csv.
extern const std::span<const Planet> planets;

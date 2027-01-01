#include <almanac/sky.hpp>

#include <cmath>

#ifndef SKY_BUILDING
#error "SKY_BUILDING is missing"
#endif

double sky::year(double million_kilometres) { return std::pow(million_kilometres / 150, 1.5); }

#pragma once

#include <string>

#include <measure/version.h>

namespace measure {
struct Length {
  double metres = 0;
};
Length feet(double value);
std::string text(Length length);
}

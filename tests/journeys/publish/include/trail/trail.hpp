#pragma once

#include <string>
#include <vector>

namespace trail {

struct Step {
  double east, north;
};

double length(const std::vector<Step>& steps);
std::string describe(const std::vector<Step>& steps);

}  // namespace trail

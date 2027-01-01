#include <trail/trail.hpp>

#include <cmath>
#include <sstream>

namespace trail {

double length(const std::vector<Step>& steps) {
  double sum = 0;
  for (const Step& step : steps) sum += std::hypot(step.east, step.north);
  return sum;
}

std::string describe(const std::vector<Step>& steps) {
  std::ostringstream out;
  out << steps.size() << " steps, " << length(steps) << " km";
  return out.str();
}

}  // namespace trail

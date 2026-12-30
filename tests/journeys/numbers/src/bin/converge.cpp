// How the two solvers agree as the rod is cut finer.
#include <iostream>

#include <heat/rod.hpp>

int main() {
  for (int cells = 4; cells <= 256; cells *= 4) {
    const double apart = (heat::steady(cells, 0, 1, 10) - heat::steady_dense(cells, 0, 1, 10)).norm();
    std::cout << cells << " cells: " << (apart < 1e-9 ? "agree" : "differ") << "\n";
  }
}

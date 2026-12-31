#include <cstdlib>
#include <iomanip>
#include <iostream>

#include <heat/rod.hpp>

int main(int argc, char** argv) {
  const int cells = argc > 1 ? std::atoi(argv[1]) : 10;
  const Eigen::VectorXd rod = heat::steady(cells, 20, 80, 400);
  Eigen::Index hottest = 0;
  const double most = rod.maxCoeff(&hottest);
  std::cout << std::fixed << std::setprecision(2);
  for (Eigen::Index i = 0; i < rod.size(); ++i) {
    std::cout << std::setw(6) << double(i + 1) / cells << std::setw(9) << rod(i) << "\n";
  }
  std::cout << "hottest at " << double(hottest + 1) / cells << ": " << most << "\n";
}

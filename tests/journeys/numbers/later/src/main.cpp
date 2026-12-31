#include <cstdlib>
#include <string>

#include <fmt/format.h>

#include <heat/rod.hpp>

int main(int argc, char** argv) {
  const int cells = argc > 1 ? std::atoi(argv[1]) : 10;
  const Eigen::VectorXd rod = heat::steady(cells, 20, 80, 400);
  for (Eigen::Index i = 0; i < rod.size(); ++i) {
    fmt::print("{:6.2f} {:8.2f} {}\n", double(i + 1) / cells, rod(i), std::string(std::size_t(rod(i) / 4), '*'));
  }
}

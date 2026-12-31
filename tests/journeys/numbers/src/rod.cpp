#include <heat/rod.hpp>

#include <stdexcept>
#include <vector>

namespace heat {

static Eigen::VectorXd right_side(int cells, double left, double right, double source) {
  if (cells < 2) throw std::invalid_argument("a rod has two cells or more");
  const double step = 1.0 / cells;
  Eigen::VectorXd b = Eigen::VectorXd::Constant(cells - 1, source * step * step);
  b(0) += left;
  b(cells - 2) += right;
  return b;
}

Eigen::VectorXd steady(int cells, double left, double right, double source) {
  const Eigen::VectorXd b = right_side(cells, left, right, source);
  std::vector<Eigen::Triplet<double>> entries;
  for (int i = 0; i < cells - 1; ++i) {
    entries.emplace_back(i, i, 2.0);
    if (i > 0) entries.emplace_back(i, i - 1, -1.0);
    if (i < cells - 2) entries.emplace_back(i, i + 1, -1.0);
  }
  Eigen::SparseMatrix<double> a(cells - 1, cells - 1);
  a.setFromTriplets(entries.begin(), entries.end());
  const Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(a);
  if (solver.info() != Eigen::Success) throw std::runtime_error("the system cannot be solved");
  return solver.solve(b);
}

Eigen::VectorXd steady_dense(int cells, double left, double right, double source) {
  const Eigen::VectorXd b = right_side(cells, left, right, source);
  Eigen::MatrixXd a = Eigen::MatrixXd::Zero(cells - 1, cells - 1);
  a.diagonal().setConstant(2);
  a.diagonal(1).setConstant(-1);
  a.diagonal(-1).setConstant(-1);
  return a.ldlt().solve(b);
}

}  // namespace heat

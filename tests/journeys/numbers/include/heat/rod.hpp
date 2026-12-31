#pragma once

#include <Eigen/Dense>
#include <Eigen/Sparse>

namespace heat {

// The steady temperature along a rod whose ends are kept at `left` and `right`, with a source of
// heat of strength `source` everywhere: -u'' = source, in `cells` equal steps.
Eigen::VectorXd steady(int cells, double left, double right, double source);

// The same system, solved with a dense matrix, to compare with.
Eigen::VectorXd steady_dense(int cells, double left, double right, double source);

}  // namespace heat

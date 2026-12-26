#include <cmath>
#include <vector>
#include <nlopt.hpp>

int main() {
    nlopt::opt opt(nlopt::LN_COBYLA, 1);
    opt.set_min_objective([](unsigned, const double *x, double *, void *) { return (x[0] - 2) * (x[0] - 2); }, nullptr);
    opt.set_xtol_rel(1e-6);
    std::vector<double> x{0.0};
    double least = 1;
    opt.optimize(x, least);
    return std::abs(x[0] - 2) < 1e-3 ? 0 : 1;
}

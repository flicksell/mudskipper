#include <armadillo>

int main() {
    arma::mat A = {{1.0, 2.0}, {3.0, 4.0}};
    arma::mat B = arma::inv(A);
    return B.n_rows == 2 && B.n_cols == 2 ? 0 : 1;
}

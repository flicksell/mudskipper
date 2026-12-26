#include <cblas.h>

int main() {
    double a[2] = {1.0, 2.0};
    double b[2] = {3.0, 4.0};
    return cblas_ddot(2, a, 1, b, 1) == 11.0 ? 0 : 1;
}

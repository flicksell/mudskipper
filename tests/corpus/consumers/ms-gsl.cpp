#include <gsl/gsl>

int main() {
    int a[3] = {1, 2, 3};
    gsl::span<int> s(a);
    return s.size() == 3 ? 0 : 1;
}

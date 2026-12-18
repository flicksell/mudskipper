#include <pybind11/pybind11.h>

int main() {
    pybind11::arg a("x");
    return a.name != nullptr && PYBIND11_VERSION_MAJOR >= 3 ? 0 : 1;
}

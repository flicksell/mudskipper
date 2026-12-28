#include <pybind11/embed.h>

int main() {
    pybind11::scoped_interpreter python;
    return pybind11::eval("6 * 7").cast<int>() == 42 ? 0 : 1;
}

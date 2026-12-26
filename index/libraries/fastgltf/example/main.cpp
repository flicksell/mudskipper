#include <fastgltf/core.hpp>

int main() {
    fastgltf::Parser parser;
    return fastgltf::getErrorName(fastgltf::Error::None) == "None" ? 0 : 1;
}

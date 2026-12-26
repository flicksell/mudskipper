#include <cxxopts.hpp>

int main() {
    cxxopts::Options options("corpus");
    options.add_options()("n", "a number", cxxopts::value<int>()->default_value("1"));
    const char* argv[] = {"corpus"};
    auto result = options.parse(1, argv);
    return result["n"].as<int>() == 1 ? 0 : 1;
}

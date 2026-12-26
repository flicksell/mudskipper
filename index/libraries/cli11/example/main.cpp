#include <CLI/CLI.hpp>

int main() {
    CLI::App app{"corpus"};
    int n = 0;
    app.add_option("-n", n);
    app.parse(std::vector<std::string>{"5", "-n"});
    return n == 5 ? 0 : 1;
}

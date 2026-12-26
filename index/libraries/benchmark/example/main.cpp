#include <benchmark/benchmark.h>

int main() {
    int argc = 1;
    char arg0[] = "corpus";
    char* argv[] = {arg0, nullptr};
    benchmark::Initialize(&argc, argv);
    benchmark::Shutdown();
    return 0;
}

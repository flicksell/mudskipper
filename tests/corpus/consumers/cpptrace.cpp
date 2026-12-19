#include <cpptrace/cpptrace.hpp>

int main() {
    auto trace = cpptrace::generate_trace();
    return trace.frames.empty() ? 1 : 0;
}

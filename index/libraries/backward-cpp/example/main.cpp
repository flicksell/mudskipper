#include <backward.hpp>

int main() {
    backward::StackTrace trace;
    trace.load_here(8);
    return trace.size() > 0 ? 0 : 1;
}

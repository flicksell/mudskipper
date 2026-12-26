#include <cstdint>
#include <backtrace.h>

int main() {
    backtrace_state *state = backtrace_create_state(nullptr, 0, nullptr, nullptr);
    int frames = 0;
    backtrace_simple(state, 0, [](void *data, uintptr_t) { ++*static_cast<int *>(data); return 0; }, nullptr, &frames);
    return frames > 0 ? 0 : 1;
}

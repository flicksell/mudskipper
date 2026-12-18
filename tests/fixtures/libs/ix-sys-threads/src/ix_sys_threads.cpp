#include "ix_sys_threads.hpp"
#include <thread>

int ix_sys_threads_value() {
    int out = 0;
    std::thread worker([&out]() { out = 4401; });
    worker.join();
    return out;
}

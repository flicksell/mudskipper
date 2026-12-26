#include <BS_thread_pool.hpp>

int main() {
    BS::thread_pool pool(2);
    return pool.submit_task([] { return 42; }).get() == 42 ? 0 : 1;
}

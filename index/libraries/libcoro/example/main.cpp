#include <coro/coro.hpp>

int main() {
    auto answer = []() -> coro::task<int> { co_return 42; };
    return coro::sync_wait(answer()) == 42 ? 0 : 1;
}

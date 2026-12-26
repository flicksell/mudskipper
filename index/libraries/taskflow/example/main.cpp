#include <atomic>
#include <taskflow/taskflow.hpp>

int main() {
    tf::Executor executor(2);
    tf::Taskflow flow;
    std::atomic<int> sum{0};
    auto [a, b] = flow.emplace([&] { sum += 1; }, [&] { sum += 2; });
    a.precede(b);
    executor.run(flow).wait();
    return sum == 3 ? 0 : 1;
}

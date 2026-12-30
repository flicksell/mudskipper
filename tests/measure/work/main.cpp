#include <chrono>
#include <cstdint>
#include <cstdio>
std::uint64_t containers(int rounds);
int main() {
  const auto start = std::chrono::steady_clock::now();
  const auto sum = containers(20);
  std::printf("unchecked %.1f ms (%llu)\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), (unsigned long long)sum);
}

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
std::uint64_t containers(int rounds) {
  std::uint64_t sum = 0;
  std::uint32_t seed = 1;
  for (int round = 0; round < rounds; ++round) {
    std::vector<std::uint32_t> numbers;
    for (int i = 0; i < 20000; ++i) { seed = seed * 1664525u + 1013904223u; numbers.push_back(seed); }
    std::sort(numbers.begin(), numbers.end());
    std::unordered_map<std::uint32_t, std::string> names;
    std::map<std::uint32_t, std::uint32_t> ordered;
    for (std::size_t i = 0; i < numbers.size(); i += 4) { names[numbers[i]] = std::to_string(i); ordered[numbers[i] >> 8] += 1; }
    for (const auto& [key, name] : names) sum += name.size() + key % 7;
    for (const auto& [key, count] : ordered) sum += key % 5 + count;
    for (std::size_t i = 1; i < numbers.size(); ++i) sum += numbers[i] - numbers[i - 1];
  }
  return sum;
}

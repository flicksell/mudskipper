#include <algorithm>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <words/words.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  if (argc < 2) {
    std::cerr << "usage: words <file> [<file to pack the counts into>]\n";
    return 2;
  }
  try {
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot read ") + argv[1]);
    const auto counts = words::count(std::string{std::istreambuf_iterator<char>(in), {}});
    std::vector<std::pair<std::string, int>> sorted(counts.begin(), counts.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    nlohmann::ordered_json all;
    for (const auto& [word, times] : sorted) all[word] = times;
    const std::string report = all.dump(2) + "\n";
    std::cout << report;
    if (argc > 2) std::ofstream(argv[2], std::ios::binary) << words::pack(report);
  } catch (const std::exception& error) {
    std::cerr << "words: " << error.what() << "\n";
    return 1;
  }
}

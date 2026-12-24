// Counts the words of a file, or of standard input, and prints the most frequent ones.
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>
#include <fmt/format.h>
#include <nlohmann/json.hpp>

using Count = std::pair<std::string, int>;

std::vector<Count> count_words(std::istream& in) {
  std::map<std::string, int> counts;
  std::string word;
  char c = 0;
  while (in.get(c)) {
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '\'') {
      word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    } else if (!word.empty()) {
      ++counts[word];
      word.clear();
    }
  }
  if (!word.empty()) ++counts[word];

  std::vector<Count> sorted(counts.begin(), counts.end());
  std::ranges::stable_sort(sorted, std::greater{}, &Count::second);
  return sorted;
}

int main(int argc, char** argv) {
  CLI::App app{"Print the most frequent words of a text", "word-count"};
  std::string file;
  std::size_t top = 5;
  bool as_json = false;
  app.add_option("file", file, "Text to read (default: standard input)")->check(CLI::ExistingFile);
  app.add_option("-n,--top", top, "How many words to print")->capture_default_str();
  app.add_flag("--json", as_json, "Print JSON instead of a table");
  CLI11_PARSE(app, argc, argv);

  std::ifstream opened(file);
  std::vector<Count> words = count_words(file.empty() ? std::cin : opened);
  if (words.size() > top) words.resize(top);

  if (as_json) {
    nlohmann::ordered_json out = nlohmann::ordered_json::array();
    for (const auto& [word, count] : words) out.push_back({{"word", word}, {"count", count}});
    fmt::print("{}\n", out.dump(2));
    return 0;
  }
  for (const auto& [word, count] : words) fmt::print("{:<12} {:>4}  {:*<{}}\n", word, count, "", count);
  return 0;
}

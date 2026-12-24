// The name a mistyped one was meant to be, for the "did you mean" of an error's help.
#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mud {

// The number of single-character edits (insert, delete, replace) between two names.
inline std::size_t edit_distance(std::string_view a, std::string_view b) {
  std::vector<std::size_t> row(b.size() + 1);
  for (std::size_t j = 0; j <= b.size(); ++j) {
    row[j] = j;
  }
  for (std::size_t i = 1; i <= a.size(); ++i) {
    std::size_t diagonal = row[0];
    row[0] = i;
    for (std::size_t j = 1; j <= b.size(); ++j) {
      const std::size_t above = row[j];
      row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
      diagonal = above;
    }
  }
  return row[b.size()];
}

// The first of `known` nearest to `name`, when it is within two edits of it, else empty.
template <class Names> std::string_view closest(std::string_view name, const Names& known) {
  std::string_view best;
  std::size_t best_distance = 3;
  for (const std::string_view candidate : known) {
    if (const std::size_t distance = edit_distance(name, candidate); distance < best_distance) {
      best = candidate;
      best_distance = distance;
    }
  }
  return best;
}

// "did you mean `build`? If not, " when one of `known` is close to `name`; else empty. Of a short
// name less may differ, as `x` is no typo of `-v`.
template <class Names> std::string did_you_mean(std::string_view name, const Names& known) {
  const std::string_view near = closest(name, known);
  return near.empty() || 2 * edit_distance(name, near) > name.size()
             ? std::string()
             : "did you mean `" + std::string(near) + "`? If not, ";
}

} // namespace mud

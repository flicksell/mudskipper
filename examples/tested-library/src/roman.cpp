#include "roman/roman.hpp"

#include <array>
#include <utility>

namespace roman {
namespace {

constexpr std::array<std::pair<int, std::string_view>, 13> kNumerals{{
    {1000, "M"}, {900, "CM"}, {500, "D"}, {400, "CD"}, {100, "C"}, {90, "XC"}, {50, "L"},
    {40, "XL"}, {10, "X"}, {9, "IX"}, {5, "V"}, {4, "IV"}, {1, "I"},
}};

}  // namespace

std::optional<std::string> to_roman(int value) {
  if (value < 1 || value > 3999) return std::nullopt;
  std::string text;
  for (const auto& [worth, numeral] : kNumerals) {
    for (; value >= worth; value -= worth) text += numeral;
  }
  return text;
}

std::optional<int> from_roman(std::string_view text) {
  int value = 0;
  std::string_view rest = text;
  for (const auto& [worth, numeral] : kNumerals) {
    for (; rest.starts_with(numeral); rest.remove_prefix(numeral.size())) value += worth;
  }
  if (!rest.empty() || to_roman(value) != text) return std::nullopt;
  return value;
}

}  // namespace roman

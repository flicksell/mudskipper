#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace roman {

// The Roman numeral of `value`, or nothing outside 1 to 3999.
std::optional<std::string> to_roman(int value);

// The value of a Roman numeral in its usual form, or nothing: `IIII` is not one.
std::optional<int> from_roman(std::string_view text);

}  // namespace roman

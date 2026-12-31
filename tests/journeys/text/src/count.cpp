#include <words/words.hpp>

#include <cstdlib>
#include <memory>
#include <stdexcept>

#include <re2/re2.h>
#include <utf8proc.h>

namespace words {

std::string fold(std::string_view text) {
  utf8proc_uint8_t* folded = nullptr;
  const auto options = static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD);
  const utf8proc_ssize_t length =
      utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(text.data()), static_cast<utf8proc_ssize_t>(text.size()),
                   &folded, options);
  if (length < 0) throw std::runtime_error(utf8proc_errmsg(length));
  const std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> owner(folded, std::free);
  return {reinterpret_cast<const char*>(folded), static_cast<std::size_t>(length)};
}

std::map<std::string, int> count(std::string_view text) {
  static const RE2 word(R"((\pL+))");
  const std::string folded = fold(text);
  std::map<std::string, int> counts;
  absl::string_view rest(folded);
  for (std::string found; RE2::FindAndConsume(&rest, word, &found);) ++counts[found];
  return counts;
}

}  // namespace words

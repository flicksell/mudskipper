#include "util/credentials.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

namespace mud {
namespace {

constexpr std::string_view separator = "://";

bool scheme_character(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '+' || c == '-' || c == '.';
}

// The scheme that ends where `text` does, in lower case: `see git+ssh` gives `git+ssh`.
std::string scheme_at_end(std::string_view text) {
  std::size_t start = text.size();
  while (start > 0 && scheme_character(text[start - 1])) {
    --start;
  }
  std::string scheme(text.substr(start));
  std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return scheme;
}

} // namespace

std::string without_credentials(std::string_view text) {
  std::string out;
  while (true) {
    const std::size_t at = text.find(separator);
    if (at == std::string_view::npos) {
      return out.append(text);
    }
    const std::size_t start = at + separator.size();
    const std::string scheme = scheme_at_end(text.substr(0, at));
    out.append(text.substr(0, start));
    text.remove_prefix(start);
    // The host and what is before it end at the path, or where the URL does in a message.
    const std::string_view authority =
        text.substr(0, text.find_first_of("/\\?# \t\r\n\"'`<>"));
    const std::size_t end = authority.rfind('@');
    if (end == std::string_view::npos) {
      continue;
    }
    if (scheme == "ssh" || scheme.ends_with("+ssh")) {
      out.append(authority.substr(0, std::min(authority.find(':'), end))).append("@");
    }
    text.remove_prefix(end + 1);
  }
}

bool has_credentials(std::string_view url) { return without_credentials(url) != url; }

} // namespace mud

#include "spec/spec.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>

#include "util/hash.hpp"

namespace mud {
namespace {

constexpr std::string_view git_prefix = "git+";
constexpr std::string_view url_prefix = "url+";
constexpr std::string_view sha256_prefix = "sha256=";
constexpr std::size_t commit_length = 40;
constexpr std::size_t sha256_length = 64;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_lower_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) {
           return is_digit(c) || (c >= 'a' && c <= 'f');
         });
}

std::string ascii_lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

// Every key of `from` set in `onto`, replacing the value of a key that is already there.
template <class Table> void lay_over(Table& onto, const Table& from) {
  for (const auto& [key, value] : from) {
    onto.insert_or_assign(key, value);
  }
}

// The numbers of a version, as their digits. Empty when `text` is not a version.
std::vector<std::string_view> version_numbers(std::string_view text) {
  std::vector<std::string_view> numbers;
  std::size_t begin = 0;
  for (;;) {
    const std::size_t end = std::min(text.find('.', begin), text.size());
    const std::string_view number = text.substr(begin, end - begin);
    if (number.empty() || !std::all_of(number.begin(), number.end(), is_digit) ||
        numbers.size() == 4) {
      return {};
    }
    numbers.push_back(number);
    if (end == text.size()) {
      return numbers;
    }
    begin = end + 1;
  }
}

// Compares two runs of digits as numbers of any size: once leading zeros are gone, the longer
// one is the higher, and two of the same length compare as text.
int compare_numbers(std::string_view a, std::string_view b) {
  a.remove_prefix(std::min(a.find_first_not_of('0'), a.size()));
  b.remove_prefix(std::min(b.find_first_not_of('0'), b.size()));
  if (a.size() != b.size()) {
    return a.size() < b.size() ? -1 : 1;
  }
  const int order = a.compare(b);
  return (order > 0) - (order < 0);
}

} // namespace

std::string to_source_string(const Pin& pin) {
  if (pin.kind == Pin::Kind::url) {
    return source_identity(pin);
  }
  std::string text(git_prefix);
  text.append(pin.url);
  if (!pin.ref_kind.empty()) {
    text.append("?").append(pin.ref_kind).append("=").append(pin.ref);
  }
  return text.append("#").append(pin.commit);
}

Result<Pin> parse_source_string(std::string_view text) {
  // Takes its own copy of `text`: the message shows the string whole.
  const auto invalid = [text](std::string_view why) {
    return fail(std::string("invalid source \"").append(text).append("\": ").append(why), {},
                exit_usage);
  };

  Pin pin;
  if (text.starts_with(git_prefix)) {
    pin.kind = Pin::Kind::git;
  } else if (text.starts_with(url_prefix)) {
    pin.kind = Pin::Kind::url;
  } else {
    return invalid("it must start with \"git+\" or \"url+\"");
  }
  text.remove_prefix(git_prefix.size()); // both prefixes have the same length

  // What was pinned follows the last '#': neither a commit nor a hash can hold one, while a
  // URL and a tag can.
  const std::size_t hash = text.rfind('#');
  if (hash == std::string_view::npos) {
    return invalid("it has no \"#\" followed by what it is pinned to");
  }
  std::string_view asked = text.substr(0, hash);
  const std::string_view pinned = text.substr(hash + 1);

  if (pin.kind == Pin::Kind::url) {
    if (!pinned.starts_with(sha256_prefix) ||
        !is_lower_hex(pinned.substr(sha256_prefix.size()), sha256_length)) {
      return invalid("\"#sha256=\" and 64 lower-case hexadecimal characters must end it");
    }
    pin.sha256 = pinned.substr(sha256_prefix.size());
  } else {
    if (!is_lower_hex(pinned, commit_length)) {
      return invalid("\"#\" and a full commit, 40 lower-case hexadecimal characters, must end it");
    }
    pin.commit = pinned;

    // A git ref cannot hold '?', so the last '?' starts the ref when a ref kind follows it.
    // Otherwise it belongs to the URL.
    const std::size_t question = asked.rfind('?');
    if (question != std::string_view::npos) {
      const std::string_view ref = asked.substr(question + 1);
      for (const std::string_view kind : {"tag", "branch", "rev"}) {
        if (ref.starts_with(kind) && ref.substr(kind.size()).starts_with("=")) {
          pin.ref_kind = kind;
          pin.ref = ref.substr(kind.size() + 1);
          asked = asked.substr(0, question);
          break;
        }
      }
      if (!pin.ref_kind.empty() && pin.ref.empty()) {
        return invalid("its " + pin.ref_kind + " is empty");
      }
      if (pin.ref_kind == "rev" && ascii_lower(pin.ref) != pin.commit) {
        return invalid("its rev is not the commit it is pinned to");
      }
    }
  }

  if (asked.empty()) {
    return invalid("it has no URL");
  }
  pin.url = asked;
  return pin;
}

std::string source_identity(const Pin& pin) {
  if (pin.kind == Pin::Kind::url) {
    return std::string(url_prefix).append(pin.url).append("#").append(sha256_prefix).append(
        pin.sha256);
  }
  return std::string(git_prefix).append(pin.url).append("#").append(pin.commit);
}

std::string source_id(const Pin& pin) { return sha256_hex(source_identity(pin)).substr(0, 16); }

Settings merge_settings(const Settings& base, const Settings& over) {
  Settings merged = base;
  lay_over(merged.options, over.options);
  lay_over(merged.aliases, over.aliases);
  lay_over(merged.find_variables, over.find_variables);
  lay_over(merged.vendor, over.vendor);
  if (!over.targets.empty()) {
    merged.targets = over.targets;
  }
  if (!over.subdir.empty()) {
    merged.subdir = over.subdir;
  }
  if (!over.find.empty()) {
    merged.find = over.find;
  }
  if (!over.module_only.empty()) {
    merged.module_only = over.module_only;
  }
  if (over.cpp) {
    merged.cpp = over.cpp;
  }
  return merged;
}

bool is_package_name(std::string_view name) {
  const auto lower_or_digit = [](char c) { return (c >= 'a' && c <= 'z') || is_digit(c); };
  return !name.empty() && lower_or_digit(name.front()) &&
         std::all_of(name.begin(), name.end(), [&](char c) {
           return lower_or_digit(c) || c == '_' || c == '.' || c == '+' || c == '-';
         });
}

bool is_version(std::string_view text) { return !version_numbers(text).empty(); }

int compare_versions(std::string_view a, std::string_view b) {
  const std::vector<std::string_view> left = version_numbers(a);
  const std::vector<std::string_view> right = version_numbers(b);
  for (std::size_t index = 0; index < std::max(left.size(), right.size()); ++index) {
    const int order = compare_numbers(index < left.size() ? left[index] : "0",
                                      index < right.size() ? right[index] : "0");
    if (order != 0) {
      return order;
    }
  }
  return 0;
}

} // namespace mud

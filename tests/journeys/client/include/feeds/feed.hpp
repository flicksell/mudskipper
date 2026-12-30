#pragma once

#include <string>
#include <vector>

namespace feeds {

struct Entry {
  std::string title;
  std::string date;
};

struct Feed {
  std::string title;
  std::vector<Entry> entries;
};

// Reads an RSS or an Atom feed. Throws std::runtime_error when it is neither.
Feed parse(const std::string& xml);

// The body of an HTTP answer. `authorities`: a file with certificates to trust, or "" for those of
// the system. Throws std::runtime_error with what went wrong.
std::string fetch(const std::string& url, const std::string& authorities = "");

}  // namespace feeds

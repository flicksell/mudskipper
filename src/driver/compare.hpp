// What differs between a project's build from its CMake files and its build from mud.pure.toml.
// Reads nothing. Rules: docs/contracts/pure.md, "`mud compare`".
#pragma once
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "driver/description.hpp"

namespace mud {

// What the comparison has to be told about libraries, which the two descriptions only name.
struct CompareHelp {
  // Libraries of the CMake build that mud.pure.toml takes from [dependencies], by their targets.
  std::set<std::string> replaced = {};
  // The package that a library file of a link belongs to, or empty.
  std::function<std::string(const std::string& linked)> package = {};
};

struct Comparison {
  std::vector<std::string> differences; // a line each
  std::size_t programs = 0; // in the CMake build
  std::size_t sources = 0;
  std::size_t tests = 0;
};

Comparison compare_builds(const BuildDescription& cmake, const BuildDescription& pure,
                          const CompareHelp& help = {});

// The name of a program, as both builds are compared by it: in lower case, less mud's `test_`.
std::string program_key(const BuildTarget& target);
// A name as mud.toml takes it: lower case, other characters than letters, digits, `_` and `-`
// replaced by `-`.
std::string key_name(std::string_view name);
// The name of a linked library as the linker takes it: `z` of libz.so.1, -lz and z.lib. "-framework X"
// as it is.
std::string linked_name(const std::string& linked);

} // namespace mud

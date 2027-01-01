// Files that mud fills in: `src/version.h.in` is the template of `version.h`.
// Rules: docs/contracts/manifest.md, "Files to fill in".
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "manifest/manifest.hpp"
#include "util/result.hpp"

namespace mud {

struct Template {
  std::string file;                     // "src/version.h.in", relative to the package
  std::vector<std::string> names = {};  // the NAME of each @NAME@, sorted
  bool braces = false;                  // ${NAME} is filled in too
  std::string unfillable = {};          // "#cmakedefine", which asks for a check of build.cmake's

  std::string output() const { return file.substr(0, file.size() - 3); }
  bool has_commit() const;
};

// The name whose value is the commit, known only when the project is built.
inline constexpr std::string_view commit_name = "GIT_COMMIT";

// Whether the file can be a template: a header or a source file with `.in` after its name.
bool is_template_name(std::string_view file);

// What `text`, of `file`, asks for. With neither a name nor something unfillable it is no template.
Template read_template(std::string file, std::string_view text, const Manifest& manifest);
inline bool is_template(const Template& one) {
  return !one.names.empty() || !one.unfillable.empty();
}

// An error for what mud cannot fill in.
Result<void> check_template(const Template& one, const Manifest& manifest);

// The values of the names of `one` that CMake does not have by itself: not those of CMake's own
// variables, of `[cmake] options` and of the commit.
std::map<std::string, std::string> template_values(const Template& one, const Manifest& manifest);

} // namespace mud

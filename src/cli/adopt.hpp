// Internal to cli: the adoption commands, `mud init` in a CMake project and `mud status`.
// Rules: docs/contracts/cli.md and docs/adopting.md.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "manifest/manifest.hpp"
#include "manifest/workspace.hpp"
#include "util/result.hpp"

namespace mud::adopt {

// One line of the tables of `mud init` and `mud status`.
struct Row {
  std::string name;   // the CMake package, pkg-config module, declaration or project
  std::string source; // where it comes from
  std::string next;   // what moving it to mud takes, or empty
};

struct Adoption {
  std::string manifest; // the mud.toml to write
  std::vector<Row> rows;
};

// `text` as a TOML string.
std::string toml_string(std::string_view text);

// Runs mud init's observing configure in `folder`, with the project's own `options`, and extends `manifest` (a wrapped manifest,
// ending in its [cmake] table) with what reproduces today's build. Prints the `Observing`
// status line and, when the configure fails, CMake's output before the error.
Result<Adoption> observe_project(const std::filesystem::path& folder, const std::string& name,
                                 std::string manifest,
                                 const std::map<std::string, OptionValue>& options = {});

// `manifest` (a wrapped one, ending in its [cmake] table) for the first `mud add` in a project
// built open: what [dependencies] does not name is still the machine's.
std::string open_manifest(const std::filesystem::path& folder, std::string manifest);

// The table of `rows` on stdout, when there are any.
void print_rows(const std::vector<Row>& rows);

// `mud status` for the project at `project_root`; for `workspace`, when it is one, of the
// dependencies of `members`, or of every member when that is empty.
Result<int> status(const std::filesystem::path& project_root, const Workspace* workspace = nullptr,
                   const std::vector<std::string>& members = {});

} // namespace mud::adopt

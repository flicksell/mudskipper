// The manifest plus the layout conventions, resolved into a concrete list of targets.
// Rules: docs/contracts/manifest.md, "Layout conventions" and "Target model".
#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "manifest/manifest.hpp"
#include "manifest/workspace.hpp"
#include "model/templates.hpp"
#include "util/result.hpp"

namespace mud {

enum class TargetKind { library, executable, test };

struct Target {
  TargetKind kind = TargetKind::executable;
  std::string name;       // plain name: "game", "parse"
  std::string cmake_name; // "game", "bin_game", "test_parse"
  LibType lib_type = LibType::static_lib; // libraries only
  std::string main; // the file that defines main(), one of `sources`; empty for a library

  // All paths are relative to the project root, use '/', and are sorted.
  std::vector<std::string> sources;
  std::vector<std::string> public_includes;
  std::vector<std::string> private_includes;
  // src/, and of a test tests/: for `#include "x.h"` only, where the compiler can tell it from <x.h>.
  std::vector<std::string> quote_includes;
  std::vector<std::string> public_defines;  // of a library
  std::vector<std::string> private_defines; // of an executable or a test, besides [build]'s
  // System libraries besides [build]'s (util/links.hpp): a library's users link them too.
  std::vector<std::string> links;

  // Of a test: the words after its program, and the folder it runs in; empty: the package's.
  std::vector<std::string> args = {};
  std::string folder = {};
  // Whether all of a static library goes into the program, or what the linker sees a use of.
  bool links_whole = true;

  // Of an executable: files and folders of the package that are put beside it, each by its own name.
  std::vector<std::string> files = {};
  // A program with windows, and where it starts on Windows: in the function of the C runtime that
  // calls the main() it has. Empty: it has a WinMain, which the linker finds by itself.
  bool gui = false;
  std::string windows_entry = {};
};

// `#include <x.h>` in a file of the package, or a like line, for a header in its own src/ or tests/.
struct OwnInclude {
  std::string file;
  std::size_t line = 0;
  std::string name;   // "util/log.h"
  std::string header; // "src/util/log.h"
};

// A test that is a command: `script` in [[test]].
struct ScriptTest {
  std::string name;
  std::vector<std::string> command; // the first with a `/` is a file of the package
  std::string folder;
};

struct Package {
  Manifest manifest;
  std::optional<Target> library;
  std::vector<Target> executables; // sorted by name
  std::vector<Target> tests;       // sorted by name
  std::vector<ScriptTest> script_tests = {}; // sorted by name
  // Sorted by file. The targets name what is filled in (`src/version.cpp`) as if it were there.
  std::vector<Template> templates = {};
  // With one of these, `quote_includes` are for <x.h> too, as they were in mud 0.1.1, and the files in
  // `hiding` may then be taken for headers of the system (model/own_includes.hpp).
  std::vector<OwnInclude> angled = {};
  std::vector<std::string> hiding = {};
  std::optional<std::string> script; // the escape-hatch script, when the file exists
};

// Whether a library cannot have the name, because every CMake build has a target of that name.
bool is_reserved_library_name(std::string_view name);

// Pure: `files` is every file in the project as returned by list_files(project_root).
// Nothing is read from disk, so this is testable with plain lists. The targets hold the sources of
// `system`, which must be the one that `manifest` was read for. `templates`: those of `files`, of
// which the package gets the ones that it uses.
Result<Package> resolve_package(const Manifest& manifest, const std::vector<std::string>& files,
                                std::string_view system = target_system(),
                                const std::vector<Template>& templates = {});

// The words of a test's command in pieces: text, and the program that `{bin.<name>}` names.
struct CommandPiece {
  std::string text;
  bool is_program = false;
};
std::vector<CommandPiece> command_pieces(std::string_view word);

// What of the package comes from the text of its files, not from their names and mud.toml: for the
// hash that tells whether the build has to be written again.
std::string read_from_files(const Package& package);

// For macOS and Windows: an error for two sources of one target whose names differ only in case.
// CMake takes them for one file there and compiles one of them, without a word, also in a folder
// that tells them apart.
Result<void> check_source_case(const Package& package);

// Reads the manifest at the project root, lists its files, and resolves. Without a manifest
// but with a CMakeLists.txt at the project root: the package of wrapped mode without a manifest
// (docs/contracts/wrapped.md), named after the folder, with no version, targets or script.
Result<Package> load_package(const std::filesystem::path& project_root);

// The package that mud.pure.toml and build.pure.cmake describe (docs/contracts/pure.md): as if they
// were the project's mud.toml and build.cmake, and there were no CMakeLists.txt.
Result<Package> load_pure_package(const std::filesystem::path& project_root);

// The package in `folder`, whose mud.toml is `manifest`, when another project uses it: resolved
// from the files its own project builds it from, those of other members below it left out.
Result<Package> load_used_package(const std::filesystem::path& folder, const Manifest& manifest);

// The error of `user` for having `name`, a member whose package is `used`, among its dependencies when
// that one has no library.
Result<void> check_has_library(const std::string& user, const std::string& name, const Package& used);

// The packages of the members of `workspace`, in the order of its `members`: each resolved from
// the files in its folder, less those in the folders of other members below it. Then checked
// together with check_members.
Result<std::vector<Package>> load_members(const Workspace& workspace);

// The rules that hold between members (docs/contracts/workspace.md): no two targets, or files the
// build makes from them, with one name, and a library in every member that another one uses. Pure.
Result<void> check_members(const Workspace& workspace, const std::vector<Package>& packages);

// True in wrapped mode: the project's own CMakeLists.txt is the root (docs/contracts/wrapped.md).
inline bool is_wrapped(const Package& package) { return package.manifest.root.has_value(); }

} // namespace mud

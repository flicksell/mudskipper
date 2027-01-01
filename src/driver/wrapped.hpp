// Internal to driver: what wrapped mode reads besides the manifest. The project's top-level
// CMakeLists.txt, CMake's File API reply and CTest's list of tests.
// Rules: docs/contracts/wrapped.md.
#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "deps/deps.hpp"
#include "index/index.hpp"
#include "intercept/intercept.hpp"
#include "util/result.hpp"

namespace mud::wrapped {

// One forbidden command or variable assignment before the first top-level project() call.
struct BeforeProject {
  enum class Kind {
    toolchain,
    compiler,
    hook_variable,
    search_restriction,
    find_command,
    fetch_content,
  };
  Kind kind = Kind::toolchain;
  std::string name;
  std::size_t line = 0;
  bool is_unset = false;
  std::string package = {}; // find_package: the package it names
  bool required = false;    // find_package: REQUIRED is among its arguments
  std::vector<std::string> programs = {}; // find_program: the names it looks for
};

// What `mud` needs to know of a top-level CMakeLists.txt before configuring it.
struct Scan {
  bool has_project = false;
  // VERSION of the first cmake_minimum_required outside any block: its lower bound.
  std::optional<std::string> min_version;
  // CMAKE_TOOLCHAIN_FILE, CMAKE_C_COMPILER or CMAKE_CXX_COMPILER, each time one is set before
  // project() has run and outside any if, foreach or while block, in order.
  std::vector<std::string> set_before_project;
  // First argument of the first project() call, if any.
  std::optional<std::string> project_name;
  // Every forbidden command or variable change before project() has certainly run, in order:
  // before a project() call outside any block, or the end of an if block whose every branch,
  // with an else, calls it; and in a branch, before that branch's own project() call.
  std::vector<BeforeProject> before_project;
};
Scan scan(std::string_view cmakelists);

// The line of the first FetchContent_Declare call in `cmake_text` whose name is `name`,
// compared without regard to case, outside comments; nothing when there is none.
std::optional<std::size_t> declaration_line(std::string_view cmake_text, std::string_view name);

// The sources the FetchContent_Declare calls in `cmake_text` name, outside comments: the values
// after GIT_REPOSITORY and URL, as written.
std::vector<std::string> declared_sources(std::string_view cmake_text);

// Whether `cmake_text` sets CMAKE_TOOLCHAIN_FILE to the vcpkg.cmake of a vcpkg of the project's own,
// and never to the one VCPKG_ROOT names.
bool brings_own_vcpkg(std::string_view cmake_text);

// The FetchContent_Declare calls in `cmake_text`, outside comments, as written: the name, the
// URL after GIT_REPOSITORY or URL, GIT_TAG, and URL_HASH (URL_MD5 as `MD5=<hash>`). Variables
// are not expanded. Calls without a URL are left out.
std::vector<Declaration> written_declarations(std::string_view cmake_text);

// An error of a configure that says a target was changed as only a target the project builds
// itself can be: a PRIVATE or PUBLIC setting, or install(TARGETS), on an imported target. Or
// that there is no such target. A project does the first to the targets of a library it declared
// with FetchContent, which the store answers with imported ones, and the second when the library
// builds that target only with the project's settings (wrapped.md, "Built with the project").
struct ImportedTargetChange {
  // As CMake printed it: relative to the top-level source folder, or absolute. Empty when it was
  // no error to CMake (`linked_by_name`).
  std::string file;
  std::size_t line = 0;
  std::string target;    // the target the message names; empty when only the call does
  bool absent = false;   // no target has that name
};
// Every such error in a configure's output, in order.
std::vector<ImportedTargetChange> imported_target_changes(std::string_view output);

// The first argument of the command that starts at `line` of `cmake_text`, when it is a plain
// word with no variable in it; else empty.
std::string first_argument(std::string_view cmake_text, std::size_t line);

// The package, of `declared` (each with the names of its `aliases`), whose FetchContent answer
// from the store in `requests` made `target`: one of the imported targets it created, a short
// name `x` of one of them (`ns::x`), or one of its aliases. Nothing when none did.
std::optional<std::string> declared_owner(
    std::string_view target, const std::vector<Request>& requests,
    const std::map<std::string, std::vector<std::string>>& declared);

// Whether `cmake_text` makes a target of that name, spelled out in it: the first argument of
// add_library or add_executable (an alias too).
bool makes_target(std::string_view cmake_text, std::string_view target);

// True when the dotted version `a` is newer than `b`. Missing parts count as 0; anything
// after the numbers ("-rc1") is ignored.
bool newer(std::string_view a, std::string_view b);

// Fails when the project's cmake_minimum_required asks for a newer CMake than `cmake_version`.
Result<void> check_cmake_version(const Scan& scan, std::string_view file,
                                 std::string_view cmake_version);

// The checks of wrapped.md, "Checks before configuring". `file` is the root's path relative to
// the project root, for messages; `tools` the tool allowlist, whose packages find_package may
// look up before project().
Result<void> check(std::string_view cmakelists, std::string_view file,
                   std::string_view cmake_version, const std::vector<std::string>& tools);

// The find_package lookups before project() that the checks let through and mud answers "not
// found" (wrapped.md, "Checks before configuring"): optional ones of a name that is not a tool.
// In order, each name once.
std::vector<BeforeProject> not_found_before_project(const Scan& scan,
                                                    const std::vector<std::string>& tools);

// The File API query of wrapped.md, in a build directory.
std::filesystem::path query_file(const std::filesystem::path& build_dir);

// Whether the build directory holds a codemodel reply for that query.
bool has_reply(const std::filesystem::path& build_dir);
// The file with that reply; empty when there is none. The file of each target is beside it.
std::filesystem::path codemodel_file(const std::filesystem::path& build_dir);

struct Executable {
  std::string name;            // the target name
  std::filesystem::path file;  // absolute
};
// Every EXECUTABLE target of the latest reply, sorted by name.
Result<std::vector<Executable>> executables(const std::filesystem::path& build_dir);

// A project() of the latest reply other than the top-level one, in a folder inside the source
// tree: vendored code the project builds as its own (docs/adopting.md, "Vendored code").
struct Subproject {
  std::string name;
  std::string folder; // relative to the top-level source folder, with '/'
  std::size_t targets = 0;
};
// Those projects, sorted by folder.
Result<std::vector<Subproject>> subprojects(const std::filesystem::path& build_dir);

struct Test {
  std::string name;
  std::string command; // the program, as CTest lists it; empty when it has none
};
// The tests of `ctest --show-only=json-v1`, in its order.
Result<std::vector<Test>> parse_tests(std::string_view ctest_json);

// Explains a failed configure of a wrapped project from the hook's request log, when a required
// lookup caused it. Returns nothing when no required lookup failed, so the caller can show
// CMake's own output. `os` and `os_release` choose the install hints. `left_out`: the dependencies
// the build does not have by their Limits.
std::optional<Error> diagnose_configure_failure(std::string_view project_name,
                                                const std::vector<Request>& requests,
                                                const NameMap& map, Os os,
                                                std::string_view os_release = {},
                                                const std::map<std::string, Limits>& left_out = {});

} // namespace mud::wrapped

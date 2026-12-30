// Internal to deps: what the output of a failed configure, build or install says about the cause.
// Pure functions. Rules: docs/contracts/cli.md, "Dependency errors".
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mud::deps {

// Whether `output` says that a program of the build in `build_ninja`, the text of its build.ninja,
// could not be started because it is for another system. CMake gives a command that names such a
// program its bare name when the toolchain file names no emulator, and the shell then finds none.
bool foreign_program(std::string_view output, std::string_view build_ninja);

// The first program, by its bare name, that `output` says is not there: the shell did not find it,
// or Ninja knows no way to make it, which a command of `build_ninja` starts. Empty when none.
std::string absent_program(std::string_view output, std::string_view build_ninja);

// Whether `output`, what the failed step printed, points at a submodule that was not fetched, and
// at which of `folders`, the folders of those in the source (relative, with `/`). `roots` are the
// folders the source was read from, absolute. Read are the messages of the failure: CMake's
// errors, and what follows a command that Ninja calls failed; without either, every line. The
// commands themselves are no message: they name include folders the failure may have nothing to
// do with. A message points at a submodule when
//
// - it names the folder or a path in it, absolute or relative;
// - it says that a header is missing, and the command that failed searches the folder for headers.
//   Not for a header without an extension, which is the standard library's;
// - it speaks of submodules itself. The result is then empty: which one is not known.
std::optional<std::string> unfetched_submodule(std::string_view output,
                                               const std::vector<std::string>& folders,
                                               const std::vector<std::string>& roots);

// The pkg-config modules that a configure stopped for, by CMake's own list of them.
std::vector<std::string> missing_modules(std::string_view output);

} // namespace mud::deps

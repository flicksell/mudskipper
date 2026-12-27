// Internal to deps: what the output of a failed configure, build or install says about the cause.
// Pure functions. Rules: docs/contracts/cli.md, "Dependency errors".
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mud::deps {

// Whether `output` says that a disk is full, as the C library, Windows or its linker put it.
bool disk_full(std::string_view output);

// Whether `output` says that the system could not start a program because it is for another one.
bool foreign_program(std::string_view output);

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

} // namespace mud::deps

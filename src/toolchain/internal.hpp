// Parts of the toolchain module that its own source files share and its unit tests reach
// directly. No other module includes this.
#pragma once
#include <string>
#include <string_view>

#include "toolchain/toolchain.hpp"

namespace mud::internal {

// The platform this binary was built for.
Os host_os();
Arch host_arch();

// One downloadable tool.
struct ToolArchive {
  std::string tool;       // "cmake"
  std::string version;    // "4.5.1"
  std::string url;        // ends in the archive's file name
  std::string sha256;     // lower-case hexadecimal
  std::string executable; // inside the unpacked archive, with '/' separators
};

// The pinned archives for a platform.
ToolArchive cmake_archive(Os os, Arch arch);
ToolArchive ninja_archive(Os os, Arch arch);

// ensure_tools() with the archives passed in. ensure_tools() itself passes the pinned ones for
// the host; tests pass file:// archives they built.
Result<Tools> ensure_tools_from(const ToolArchive& cmake, const ToolArchive& ninja);

// Reads `id`, `version`, `frontend` and `stdlib` out of what
// `<compiler> -x c++ -dM -E -include cstddef -` prints. The paths are left empty.
Result<Compiler> parse_compiler_macros(std::string_view macros);

// The command that installs a compiler. `os_release` is the text of /etc/os-release and is
// looked at only for Linux.
std::string install_help(Os os, std::string_view os_release);

} // namespace mud::internal

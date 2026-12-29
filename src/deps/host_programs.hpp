// Internal to deps: which programs a build for another system starts on this machine, as its
// build.ninja has them, and how it is given ones that run here. Pure functions. Rules:
// docs/contracts/toolchain.md, "Programs that run on this machine".
#pragma once
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace mud::deps {

// A program that a build makes itself.
struct OwnProgram {
  std::string target; // of its CMake
  std::string file;   // relative to the build folder, with '/'
  bool operator==(const OwnProgram&) const = default;
};
// Those of `build_ninja`, the text of a build.ninja.
std::vector<OwnProgram> own_programs(std::string_view build_ninja);

// The targets of `programs`, those of the build in `build_dir`, that `commands` start or hand on:
// lines of `ninja -t commands`. By the bare name, which is what CMake writes for a target in a
// build for another system, or by its file. One that is only copied is not among them, nor one that
// `emulator`, the program of CMAKE_CROSSCOMPILING_EMULATOR, starts: CMake writes that before a
// target's name, and not before its file.
std::set<std::string> own_programs_used(std::string_view commands,
                                        const std::vector<OwnProgram>& programs,
                                        std::string_view build_dir, std::string_view emulator = {});

// The files below `prefix`, relative to it and with '/', that `commands` name in the same way and
// that are in a folder for programs (`bin`, `sbin`, `libexec`, `tools`).
std::set<std::string> programs_used_of(std::string_view commands, std::string_view prefix);

// `build_ninja` with the file `made` gives for a target in place of the target's own, wherever a
// custom command starts it or hands it on, but for `emulator` as above. That file becomes an input
// of the command, which then runs again when the program changed: CMake makes a program one only
// when it is started by its file.
std::string with_programs(std::string_view build_ninja, const std::vector<OwnProgram>& programs,
                          std::string_view build_dir,
                          const std::map<std::string, std::string>& made,
                          std::string_view emulator = {});

} // namespace mud::deps

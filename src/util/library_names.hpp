// What a library file is called to a linker: the one place that reads such names.
#pragma once
#include <filesystem>
#include <optional>
#include <string>

namespace mud {

// The library that `file` is one of, as `-l` names it, in the letters of the file: `z` for libz.so.1,
// libz.a, libz.1.dylib, libz.dll.a and z.lib. The numbers before .dylib and .tbd are a version, those
// before .a and .lib are part of the name: `lua5.4` for liblua5.4.a. Nothing for a file that is no
// library.
std::optional<std::string> library_name(const std::filesystem::path& file);

// What a linker has to be told to take `file` itself: `z` for libz.so, `z.1` for libz.1.dylib, `libz`
// for libz.lib. Nothing for one it does not look for, such as libz.so.1.
std::optional<std::string> link_name(const std::filesystem::path& file);

// `name` less the numbers at its end, `lua5` for `lua5.4`: to compare a library's name with one from
// a .dylib, whose file does not say where the version starts.
std::string without_version(std::string name);

} // namespace mud

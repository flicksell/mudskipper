// Trimming a dependency (interception.md, "Trimming"): after a configure pass, the BOOL options
// the library declared for its own tests, examples, benchmarks, docs, fuzzers and command-line
// tools, for a shared build beside the static one, and for its developers' builds (-Werror, ccache,
// CPack) are read from its CMakeCache.txt, and the dependency is configured again with them off.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace mud::deps {

// The value that switches the option `name` off, or nothing when the rule leaves it alone:
// "OFF" for `FOO_BUILD_TESTS`, "ON" for `FOO_DISABLE_TESTS` and for `FOO_BUILD_STATIC`, which the
// functions below switch only beside a `FOO_BUILD_SHARED`. `help` is its helpstring. With `shared`,
// for a library that is asked for as a shared one, the two linkages change places: "ON" for
// `FOO_BUILD_SHARED`, "OFF" for `FOO_BUILD_STATIC`. The functions below take that from
// BUILD_SHARED_LIBS in `given`.
std::optional<std::string> trim_value(std::string_view name, std::string_view help,
                                      bool shared = false);

// What the rule switches in the text of a CMakeCache.txt: name -> value, for each BOOL entry
// that has a helpstring, is not advanced, is not in `given` (the options on the command line),
// and is not already at the value the rule gives.
std::map<std::string, std::string> trim_options(std::string_view cache_text,
                                                const std::map<std::string, std::string>& given);

// What trim_options would answer for the library in `source`, read from the option() calls of its
// top-level CMakeLists.txt and of the files that includes, without a configure: a first guess, to
// be checked against the cache of the configure it is given to. An option whose default is no
// constant is taken for one that is on, as `${<NAME>_MASTER_PROJECT}` is.
std::map<std::string, std::string> trim_guess(const std::filesystem::path& source,
                                              const std::map<std::string, std::string>& given);

// Those of `guessed` that the CMakeCache.txt says the library declared, for its users to set.
std::map<std::string, std::string> trim_declared(std::string_view cache_text,
                                                 const std::map<std::string, std::string>& guessed);

} // namespace mud::deps

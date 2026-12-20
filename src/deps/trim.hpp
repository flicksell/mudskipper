// Trimming a dependency (interception.md, "Trimming"): after a configure pass, the BOOL options
// the library declared for its own tests, examples, benchmarks, docs, fuzzers and command-line
// tools are read from its CMakeCache.txt, and the dependency is configured again with them off.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace mud::deps {

// The value that switches the option `name` off, or nothing when the rule leaves it alone:
// "OFF" for `FOO_BUILD_TESTS`, "ON" for `FOO_DISABLE_TESTS`. `help` is its helpstring.
std::optional<std::string> trim_value(std::string_view name, std::string_view help);

// What the rule switches in the text of a CMakeCache.txt: name -> value, for each BOOL entry
// that has a helpstring, is not advanced, is not in `given` (the options on the command line),
// and is not already at the value the rule gives.
std::map<std::string, std::string> trim_options(std::string_view cache_text,
                                                const std::map<std::string, std::string>& given);

} // namespace mud::deps

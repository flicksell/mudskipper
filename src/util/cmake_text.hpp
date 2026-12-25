// Writing text into generated CMake and pkg-config files. Every value that comes from a manifest,
// an index entry, a path or an installed file goes through one of these, so that the tool reads
// back exactly that text. Rules: docs/contracts/generated-cmake.md, "Rules for the generated text".
// `$<` cannot be written at all, since CMake expands it even where the `$` is escaped: whoever
// reads the value refuses it.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace mud {

// `text` for the inside of a quoted argument that is one value (include(), set()).
std::string cmake_escaped(std::string_view text);
// The same, for one element of a list (sources, include folders, properties): `;` does not split it.
std::string cmake_escaped_item(std::string_view text);
// The same, for a list element inside a generator expression (`$<BUILD_INTERFACE:...>`), which a
// `>` would end.
std::string cmake_escaped_in_expression(std::string_view text);
// The same, for a path in install(): CMake writes it bare into cmake_install.cmake, and so reads
// it twice.
std::string cmake_escaped_for_install(std::string_view text);

// The first two with their quotes.
std::string cmake_quoted(std::string_view text);
std::string cmake_quoted_item(std::string_view text);

// Whether CMake drops the definition (NAME or NAME=VALUE) as one: it holds a `#`. It is then given
// as a compile option.
bool cmake_drops_definition(std::string_view define);
// A definition for the inside of a quoted argument, as one element of a list of definitions, or of
// compile options (`-D...`) when CMake would drop it. It reaches cl as it does other compilers.
std::string cmake_escaped_definition(std::string_view define);

// The commands that give `target` the definitions `defines` with `scope`
// (PRIVATE, PUBLIC, INTERFACE), each on a line that begins with `indent`; empty without any.
std::string cmake_definitions(std::string_view target, std::string_view scope,
                              const std::vector<std::string>& defines,
                              std::string_view indent = {});

// One word of a `.pc` file's Cflags or Libs.
std::string pc_word(std::string_view word);

} // namespace mud
